#!/usr/bin/env python3
"""
Zero-dependency Mach-O 64-bit / Universal Binary LC_LOAD_DYLIB injector & inspector.
Designed for macOS / Linux / Windows Python 3.8+ without requiring insert_dylib or optool.
"""

import argparse
import os
import stat
import struct
import sys

MH_MAGIC_64 = 0xFEEDFACF
FAT_MAGIC = 0xCAFEBABE
FAT_CIGAM = 0xBEBAFECA
FAT_MAGIC_64 = 0xCAFEBABF
FAT_CIGAM_64 = 0xBFBABECA

CPU_TYPE_ARM64 = 0x0100000C

LC_REQ_DYLD = 0x80000000
LC_LOAD_DYLIB = 0x0C
LC_ID_DYLIB = 0x0D
LC_LOAD_WEAK_DYLIB = 0x18 | LC_REQ_DYLD
LC_SEGMENT_64 = 0x19
LC_RPATH = 0x1C | LC_REQ_DYLD
LC_CODE_SIGNATURE = 0x1D
LC_REEXPORT_DYLIB = 0x1F | LC_REQ_DYLD
LC_ENCRYPTION_INFO_64 = 0x2C
LC_LOAD_UPWARD_DYLIB = 0x23 | LC_REQ_DYLD

S_ZEROFILL = 0x01
S_GB_ZEROFILL = 0x0C
S_THREAD_LOCAL_ZEROFILL = 0x12
SECTION_TYPE_MASK = 0xFF

DYLIB_CMD_NAMES = {
    LC_LOAD_DYLIB: "LC_LOAD_DYLIB",
    LC_LOAD_WEAK_DYLIB: "LC_LOAD_WEAK_DYLIB",
    LC_REEXPORT_DYLIB: "LC_REEXPORT_DYLIB",
    LC_LOAD_UPWARD_DYLIB: "LC_LOAD_UPWARD_DYLIB",
}


def align8(n: int) -> int:
    return (n + 7) & ~7


def parse_slices(buf: bytes):
    """Return list of (slice_offset, slice_size, desc) for Thin or Fat binaries."""
    if len(buf) < 32:
        raise ValueError("File too small to be a Mach-O binary")
    magic_be = struct.unpack_from(">I", buf, 0)[0]
    magic_le = struct.unpack_from("<I", buf, 0)[0]

    if magic_le == MH_MAGIC_64:
        return [(0, len(buf), "thin-64")]

    if magic_be == FAT_MAGIC:
        nfat = struct.unpack_from(">I", buf, 4)[0]
        slices = []
        pos = 8
        for i in range(nfat):
            cputype, cpusubtype, offset, size, _align = struct.unpack_from(">IIIII", buf, pos)
            pos += 20
            slices.append((offset, size, f"fat32[{i}] cpu=0x{cputype:x}"))
        return slices

    if magic_be == FAT_MAGIC_64:
        nfat = struct.unpack_from(">I", buf, 4)[0]
        slices = []
        pos = 8
        for i in range(nfat):
            cputype, cpusubtype, offset, size, _align, _res = struct.unpack_from(">IIQQII", buf, pos)
            pos += 32
            slices.append((offset, size, f"fat64[{i}] cpu=0x{cputype:x}"))
        return slices

    raise ValueError(f"Unsupported Mach-O magic: 0x{magic_le:08x} (only 64-bit LE Mach-O / Fat supported)")


def inspect_slice(buf: bytes, slice_off: int, slice_size: int):
    magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags, reserved = struct.unpack_from(
        "<IIIIIIII", buf, slice_off
    )
    if magic != MH_MAGIC_64:
        return {
            "is_64": False,
            "magic": magic,
            "cputype": cputype,
        }

    cmds_start = slice_off + 32
    cmds_end = cmds_start + sizeofcmds
    if cmds_end > slice_off + slice_size:
        raise ValueError("Corrupt Mach-O: load commands exceed slice bounds")

    dylibs = []
    rpaths = []
    has_codesig = False
    cryptid = 0
    min_sect_offset = slice_size

    pos = cmds_start
    for idx in range(ncmds):
        if pos + 8 > cmds_end:
            raise ValueError(f"Corrupt Mach-O: load command {idx} truncated")
        cmd, cmdsize = struct.unpack_from("<II", buf, pos)
        if cmdsize < 8 or pos + cmdsize > cmds_end:
            raise ValueError(f"Corrupt Mach-O: load command {idx} invalid cmdsize={cmdsize}")

        if cmd in DYLIB_CMD_NAMES:
            name_off = struct.unpack_from("<I", buf, pos + 8)[0]
            raw = buf[pos + name_off : pos + cmdsize]
            path = raw.split(b"\x00", 1)[0].decode("utf-8", errors="replace")
            dylibs.append((DYLIB_CMD_NAMES[cmd], path))
        elif cmd == LC_RPATH:
            name_off = struct.unpack_from("<I", buf, pos + 8)[0]
            raw = buf[pos + name_off : pos + cmdsize]
            path = raw.split(b"\x00", 1)[0].decode("utf-8", errors="replace")
            rpaths.append(path)
        elif cmd == LC_CODE_SIGNATURE:
            has_codesig = True
        elif cmd == LC_ENCRYPTION_INFO_64:
            _cryptoff, _cryptsize, cid = struct.unpack_from("<III", buf, pos + 8)
            cryptid = cid
        elif cmd == LC_SEGMENT_64:
            segname, vmaddr, vmsize, fileoff, filesize, maxprot, initprot, nsects, sflags = struct.unpack_from(
                "<16sQQQQIIII", buf, pos + 8
            )
            spos = pos + 72
            for _ in range(nsects):
                (
                    sectname,
                    s_segname,
                    addr,
                    size,
                    offset,
                    align,
                    reloff,
                    nreloc,
                    sec_flags,
                    r1,
                    r2,
                    r3,
                ) = struct.unpack_from("<16s16sQQIIIIIIII", buf, spos)
                spos += 80
                sec_type = sec_flags & SECTION_TYPE_MASK
                if sec_type not in (S_ZEROFILL, S_GB_ZEROFILL, S_THREAD_LOCAL_ZEROFILL) and offset > 0:
                    if offset < min_sect_offset:
                        min_sect_offset = offset

        pos += cmdsize

    free_header_bytes = max(0, min_sect_offset - (32 + sizeofcmds))
    return {
        "is_64": True,
        "cputype": cputype,
        "cpusubtype": cpusubtype,
        "filetype": filetype,
        "ncmds": ncmds,
        "sizeofcmds": sizeofcmds,
        "flags": flags,
        "reserved": reserved,
        "dylibs": dylibs,
        "rpaths": rpaths,
        "has_codesig": has_codesig,
        "cryptid": cryptid,
        "min_sect_offset": min_sect_offset,
        "free_header_bytes": free_header_bytes,
    }


def build_dylib_command(dylib_path: str, weak: bool = False) -> bytes:
    path_bytes = dylib_path.encode("utf-8") + b"\x00"
    cmdsize = align8(24 + len(path_bytes))
    cmd = LC_LOAD_WEAK_DYLIB if weak else LC_LOAD_DYLIB
    header = struct.pack(
        "<IIIIII",
        cmd,
        cmdsize,
        24,          # name.offset
        2,           # timestamp
        0x00010000,  # current_version 1.0.0
        0x00010000,  # compatibility_version 1.0.0
    )
    return header + path_bytes + b"\x00" * (cmdsize - 24 - len(path_bytes))


def build_rpath_command(rpath: str) -> bytes:
    path_bytes = rpath.encode("utf-8") + b"\x00"
    cmdsize = align8(12 + len(path_bytes))
    header = struct.pack("<III", LC_RPATH, cmdsize, 12)
    return header + path_bytes + b"\x00" * (cmdsize - 12 - len(path_bytes))


def cmd_inspect(args):
    with open(args.binary, "rb") as f:
        buf = f.read()
    slices = parse_slices(buf)
    any_encrypted = False
    for off, sz, desc in slices:
        info = inspect_slice(buf, off, sz)
        if not info["is_64"]:
            print(f"[{desc}] non-64-bit slice (magic=0x{info['magic']:08x}), skipped")
            continue
        arch = "arm64" if info["cputype"] == CPU_TYPE_ARM64 else f"cpu_0x{info['cputype']:x}"
        print(
            f"[{desc}] arch={arch} ncmds={info['ncmds']} sizeofcmds={info['sizeofcmds']} "
            f"free_pad={info['free_header_bytes']}B cryptid={info['cryptid']} codesig={info['has_codesig']}"
        )
        if info["cryptid"] != 0:
            any_encrypted = True
        for rp in info["rpaths"]:
            print(f"  LC_RPATH: {rp}")
        for kind, path in info["dylibs"]:
            print(f"  {kind}: {path}")
    if args.fail_on_encrypted and any_encrypted:
        return 2
    return 0


def cmd_inject(args):
    with open(args.binary, "rb") as f:
        data = bytearray(f.read())

    slices = parse_slices(data)
    target_basename = os.path.basename(args.dylib_path)
    modified_any = False

    for off, sz, desc in slices:
        info = inspect_slice(data, off, sz)
        if not info["is_64"]:
            print(f"[{desc}] skipping non-64-bit slice")
            continue

        if info["cryptid"] != 0:
            print(
                f"WARNING [{desc}]: LC_ENCRYPTION_INFO_64 cryptid={info['cryptid']} "
                "(binary appears FairPlay-encrypted / not decrypted!)",
                file=sys.stderr,
            )

        existing_paths = [p for _, p in info["dylibs"]]
        already = args.dylib_path in existing_paths or any(
            os.path.basename(p) == target_basename for p in existing_paths
        )

        to_append = bytearray()
        added_cmds = 0

        if not already:
            to_append += build_dylib_command(args.dylib_path, weak=args.weak)
            added_cmds += 1
        else:
            print(f"[{desc}] dylib already present ({target_basename}), skipping duplicate LC_LOAD_DYLIB")

        if args.rpath and args.rpath not in info["rpaths"]:
            to_append += build_rpath_command(args.rpath)
            added_cmds += 1

        if added_cmds == 0:
            continue

        if len(to_append) > info["free_header_bytes"]:
            raise RuntimeError(
                f"[{desc}] Not enough header padding: need {len(to_append)} bytes, "
                f"available {info['free_header_bytes']} bytes (min section offset = 0x{info['min_sect_offset']:x})"
            )

        write_pos = off + 32 + info["sizeofcmds"]
        existing_pad = data[write_pos : write_pos + len(to_append)]
        if any(b != 0 for b in existing_pad) and not args.force:
            raise RuntimeError(
                f"[{desc}] Non-zero bytes found in Mach-O header padding at 0x{write_pos:x}. "
                "Re-run with --force only if you are sure this padding is unused."
            )

        data[write_pos : write_pos + len(to_append)] = to_append
        new_ncmds = info["ncmds"] + added_cmds
        new_sizeofcmds = info["sizeofcmds"] + len(to_append)
        struct.pack_into("<II", data, off + 16, new_ncmds, new_sizeofcmds)
        modified_any = True
        print(
            f"[{desc}] injected {added_cmds} command(s) (+{len(to_append)}B) -> "
            f"ncmds={new_ncmds}, sizeofcmds={new_sizeofcmds}, remaining_pad={info['free_header_bytes'] - len(to_append)}B"
        )

    if modified_any:
        st_mode = os.stat(args.binary).st_mode
        tmp_path = args.binary + ".philot_tmp"
        with open(tmp_path, "wb") as f:
            f.write(data)
        os.chmod(tmp_path, stat.S_IMODE(st_mode))
        os.replace(tmp_path, args.binary)
    return 0


def cmd_verify(args):
    with open(args.binary, "rb") as f:
        buf = f.read()
    slices = parse_slices(buf)
    checked = 0
    for off, sz, desc in slices:
        info = inspect_slice(buf, off, sz)
        if not info["is_64"]:
            continue
        checked += 1
        paths = [p for _, p in info["dylibs"]]
        if args.dylib_path not in paths:
            print(f"FAIL [{desc}]: {args.dylib_path} not found in load commands", file=sys.stderr)
            return 1
        print(f"OK [{desc}]: verified {args.dylib_path}")
    if checked == 0:
        print("FAIL: no 64-bit Mach-O slice found", file=sys.stderr)
        return 1
    return 0


def main():
    parser = argparse.ArgumentParser(description="Mach-O 64-bit LC_LOAD_DYLIB injector")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_ins = sub.add_parser("inspect", help="Inspect Mach-O headers and load commands")
    p_ins.add_argument("binary", help="Path to Mach-O executable or dylib")
    p_ins.add_argument("--fail-on-encrypted", action="store_true", help="Exit 2 if cryptid != 0")
    p_ins.set_defaults(func=cmd_inspect)

    p_inj = sub.add_parser("inject", help="Inject LC_LOAD_DYLIB into Mach-O binary")
    p_inj.add_argument("binary", help="Path to target Mach-O executable")
    p_inj.add_argument("dylib_path", help="Load path (e.g. @executable_path/Frameworks/libPhilotMod.dylib)")
    p_inj.add_argument("--weak", action="store_true", help="Use LC_LOAD_WEAK_DYLIB instead of LC_LOAD_DYLIB")
    p_inj.add_argument("--rpath", default="", help="Also ensure this LC_RPATH exists")
    p_inj.add_argument("--force", action="store_true", help="Overwrite non-zero header padding")
    p_inj.set_defaults(func=cmd_inject)

    p_ver = sub.add_parser("verify", help="Verify LC_LOAD_DYLIB exists in all 64-bit slices")
    p_ver.add_argument("binary", help="Path to target Mach-O executable")
    p_ver.add_argument("dylib_path", help="Expected dylib load path")
    p_ver.set_defaults(func=cmd_verify)

    args = parser.parse_args()
    try:
        sys.exit(args.func(args))
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
