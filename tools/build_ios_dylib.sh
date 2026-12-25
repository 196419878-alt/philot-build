#!/usr/bin/env bash
set -euo pipefail

# Build Philot native enhancement as an iOS arm64 dylib + .framework on macOS.
# Output:
#   dist/libPhilotMod.dylib
#   dist/PhilotMod.framework

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
NATIVE_DIR="$ROOT_DIR/native"
OUT_DIR="${1:-$ROOT_DIR/dist}"

if [[ "$(uname -s)" != "Darwin" ]]; then
  echo "[ERROR] 此脚本需要在 macOS (Xcode iPhoneOS SDK) 环境下运行。" >&2
  exit 1
fi

SDK_PATH="$(xcrun --sdk iphoneos --show-sdk-path 2>/dev/null || true)"
if [[ -z "$SDK_PATH" || ! -d "$SDK_PATH" ]]; then
  echo "[ERROR] 未找到 iPhoneOS SDK。" >&2
  echo "请确认已安装完整版 Xcode 并执行：" >&2
  echo "  sudo xcode-select -s /Applications/Xcode.app/Contents/Developer" >&2
  exit 1
fi

CLANGPP="$(xcrun --sdk iphoneos --find clang++)"
STRIP_BIN="$(xcrun --sdk iphoneos --find strip)"
INSTALL_NAME_TOOL="$(xcrun --sdk iphoneos --find install_name_tool)"

PM_VERSION="$(sed -n 's/^#define PM_VERSION "\([^"]*\)".*/\1/p' "$NATIVE_DIR/mod.h" | head -n 1)"
PM_VERSION="${PM_VERSION:-0.1.16}"
MIN_IOS="${MIN_IOS:-12.0}"

# Use a pure-ASCII temp directory + symlink for fonts so .incbin never fails on spaces or CJK paths.
WORK_TMP="$(mktemp -d /tmp/philot_ios_build.XXXXXX)"
trap 'rm -rf "$WORK_TMP"' EXIT

OBJ_DIR="$WORK_TMP/obj"
INC_DIR="$WORK_TMP/inc"
mkdir -p "$OBJ_DIR" "$INC_DIR" "$OUT_DIR"
ln -s "$NATIVE_DIR/fonts" "$WORK_TMP/fonts"

cat > "$INC_DIR/pm_assets.h" <<EOF
#pragma once
#define PM_FONTS_DIR "$WORK_TMP/fonts"
EOF

JOBS="$(sysctl -n hw.ncpu 2>/dev/null || echo 4)"

COMMON_FLAGS=(
  -arch arm64
  -isysroot "$SDK_PATH"
  "-miphoneos-version-min=$MIN_IOS"
  -O2
  -fPIC
  -fno-exceptions
  -fno-rtti
  -fno-stack-protector
  -fno-threadsafe-statics
  -fvisibility=hidden
  -D_FORTIFY_SOURCE=0
  -Wall
  -Wno-unused-function
  -Wno-deprecated-declarations
)

CPP_FLAGS=(
  "${COMMON_FLAGS[@]}"
  -x c++
  -std=c++17
  "-I$INC_DIR"
  "-I$NATIVE_DIR"
  "-idirafter$NATIVE_DIR/third_party/libc"
)

OBJCPP_FLAGS=(
  "${COMMON_FLAGS[@]}"
  -x objective-c++
  -std=c++17
  -fobjc-arc
  "-I$NATIVE_DIR"
)

echo "============================================================"
echo " PhilotMod iOS arm64 编译"
echo " 版本:     v$PM_VERSION"
echo " SDK:      $SDK_PATH"
echo " 最低 iOS: $MIN_IOS"
echo " 并行线程: $JOBS"
echo "============================================================"

CPP_FILES=()
while IFS= read -r f; do
  CPP_FILES+=("$f")
done < <(find "$NATIVE_DIR" -maxdepth 1 -type f -name '*.cpp' | sort)

MM_FILES=()
while IFS= read -r f; do
  MM_FILES+=("$f")
done < <(find "$NATIVE_DIR" -maxdepth 1 -type f -name '*.mm' | sort)

TOTAL=$(( ${#CPP_FILES[@]} + ${#MM_FILES[@]} ))
echo "[1/4] 正在编译 $TOTAL 个源文件 (${#CPP_FILES[@]} C++ + ${#MM_FILES[@]} ObjC++)..."

FAIL_FLAG="$WORK_TMP/failed"
ACTIVE=0

compile_one() {
  local kind="$1"
  local src="$2"
  local base
  base="$(basename "$src")"
  local obj="$OBJ_DIR/${base}.o"
  if [[ "$kind" == "cpp" ]]; then
    if ! "$CLANGPP" "${CPP_FLAGS[@]}" -c "$src" -o "$obj"; then
      touch "$FAIL_FLAG"
      return 1
    fi
  else
    if ! "$CLANGPP" "${OBJCPP_FLAGS[@]}" -c "$src" -o "$obj"; then
      touch "$FAIL_FLAG"
      return 1
    fi
  fi
}

for src in "${CPP_FILES[@]}"; do
  compile_one cpp "$src" &
  ACTIVE=$((ACTIVE + 1))
  if (( ACTIVE >= JOBS )); then
    wait
    ACTIVE=0
  fi
done

for src in "${MM_FILES[@]}"; do
  compile_one mm "$src" &
  ACTIVE=$((ACTIVE + 1))
  if (( ACTIVE >= JOBS )); then
    wait
    ACTIVE=0
  fi
done

wait

if [[ -f "$FAIL_FLAG" ]]; then
  echo "[ERROR] 编译失败，请检查上方编译器输出。" >&2
  exit 1
fi

OUT_DYLIB="$OUT_DIR/libPhilotMod.dylib"
echo "[2/4] 正在链接 Mach-O arm64 动态库..."
"$CLANGPP" \
  -arch arm64 \
  -isysroot "$SDK_PATH" \
  "-miphoneos-version-min=$MIN_IOS" \
  -dynamiclib \
  -install_name "@rpath/libPhilotMod.dylib" \
  -Wl,-dead_strip \
  -Wl,-compatibility_version,1.0.0 \
  "-Wl,-current_version,$PM_VERSION" \
  "$OBJ_DIR"/*.o \
  -lz \
  -framework Foundation \
  -framework UIKit \
  -framework Security \
  -o "$OUT_DYLIB"

"$STRIP_BIN" -x "$OUT_DYLIB"
codesign --force --sign - "$OUT_DYLIB" >/dev/null 2>&1

echo "[3/4] 正在封装 PhilotMod.framework..."
FW_DIR="$OUT_DIR/PhilotMod.framework"
rm -rf "$FW_DIR"
mkdir -p "$FW_DIR"
cp "$OUT_DYLIB" "$FW_DIR/PhilotMod"
"$INSTALL_NAME_TOOL" -id "@rpath/PhilotMod.framework/PhilotMod" "$FW_DIR/PhilotMod"

cat > "$FW_DIR/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleDevelopmentRegion</key>
  <string>zh_CN</string>
  <key>CFBundleExecutable</key>
  <string>PhilotMod</string>
  <key>CFBundleIdentifier</key>
  <string>com.philot.mod</string>
  <key>CFBundleInfoDictionaryVersion</key>
  <string>6.0</string>
  <key>CFBundleName</key>
  <string>PhilotMod</string>
  <key>CFBundlePackageType</key>
  <string>FMWK</string>
  <key>CFBundleShortVersionString</key>
  <string>$PM_VERSION</string>
  <key>CFBundleVersion</key>
  <string>$PM_VERSION</string>
  <key>MinimumOSVersion</key>
  <string>$MIN_IOS</string>
</dict>
</plist>
EOF

codesign --force --sign - "$FW_DIR/PhilotMod" >/dev/null 2>&1
codesign --force --sign - "$FW_DIR" >/dev/null 2>&1

echo "[4/4] 产物校验:"
ls -lh "$OUT_DYLIB"
file "$OUT_DYLIB"
echo "--- 动态库依赖 (otool -L) ---"
otool -L "$OUT_DYLIB"
echo "--- 导出符号校验 ---"
nm -gU "$OUT_DYLIB" | grep -E "Philot_Claim|Philot_Owner" || true
echo "[OK] 编译完成:"
echo "  Dylib:     $OUT_DYLIB"
echo "  Framework: $FW_DIR"
