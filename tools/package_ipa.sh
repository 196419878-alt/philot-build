#!/usr/bin/env bash
set -euo pipefail

# Inject libPhilotMod.dylib into a decrypted Phigros .ipa, enable iOS file sharing, sign, and repack .ipa.

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
INJECTOR="$SCRIPT_DIR/macho_inject.py"

INPUT_IPA=""
DYLIB_PATH="$ROOT_DIR/dist/libPhilotMod.dylib"
OUTPUT_IPA=""
BUNDLE_ID=""
DISPLAY_NAME=""
INJECT_TARGET="main"
SIGN_ID="-"
PROVISION_PROFILE=""
STRIP_PLUGINS=0
UNSIGNED=0
ENABLE_FILE_SHARING=1

usage() {
  cat <<'EOF'
用法:
  package_ipa.sh <原版Phigros.ipa> [选项]

选项:
  --dylib <路径>           指定 libPhilotMod.dylib 路径 (默认 dist/libPhilotMod.dylib)
  --output <路径>          指定输出 IPA 路径 (默认 dist/<原名>-Philot-v<版本>.ipa)
  --bundle-id <包名>       修改 CFBundleIdentifier (默认保持原包名以支持巨魔与原版 TapTap 登录)
  --display-name <名称>    修改桌面显示名称
  --inject-target <目标>   注入目标: main (主可执行文件, 默认) 或 unity (UnityFramework)
  --sign <签名身份>        codesign 签名身份 (默认 "-" 即 ad-hoc 签名，适用于巨魔/二次自签)
  --profile <描述文件>     可选 .mobileprovision 文件 (配合苹果开发者证书 --sign 使用)
  --strip-plugins          移除 PlugIns 与 Watch 扩展 (个人免费 Apple ID 重签常用)
  --unsigned               移除全部签名后打包未签名 IPA
  --no-file-sharing        不修改 UIFileSharingEnabled / LSSupportsOpeningDocumentsInPlace
  -h, --help               显示此帮助
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --dylib) DYLIB_PATH="$2"; shift 2 ;;
    --output) OUTPUT_IPA="$2"; shift 2 ;;
    --bundle-id) BUNDLE_ID="$2"; shift 2 ;;
    --display-name) DISPLAY_NAME="$2"; shift 2 ;;
    --inject-target) INJECT_TARGET="$2"; shift 2 ;;
    --sign) SIGN_ID="$2"; shift 2 ;;
    --profile) PROVISION_PROFILE="$2"; shift 2 ;;
    --strip-plugins) STRIP_PLUGINS=1; shift ;;
    --unsigned) UNSIGNED=1; shift ;;
    --no-file-sharing) ENABLE_FILE_SHARING=0; shift ;;
    -h|--help) usage; exit 0 ;;
    -*) echo "[ERROR] 未知参数: $1" >&2; usage; exit 1 ;;
    *)
      if [[ -z "$INPUT_IPA" ]]; then
        INPUT_IPA="$1"
      else
        echo "[ERROR] 多余的位置参数: $1" >&2
        exit 1
      fi
      shift
      ;;
  esac
done

if [[ -z "$INPUT_IPA" || ! -f "$INPUT_IPA" ]]; then
  echo "[ERROR] 请提供有效的原版 Phigros .ipa 文件路径。" >&2
  usage
  exit 1
fi

if [[ ! -f "$DYLIB_PATH" ]]; then
  echo "[ERROR] 未找到动态库: $DYLIB_PATH" >&2
  echo "请先运行 tools/build_ios_dylib.sh 编译 libPhilotMod.dylib。" >&2
  exit 1
fi

if [[ -n "$PROVISION_PROFILE" && ! -f "$PROVISION_PROFILE" ]]; then
  echo "[ERROR] 未找到描述文件: $PROVISION_PROFILE" >&2
  exit 1
fi

PM_VERSION="$(sed -n 's/^#define PM_VERSION "\([^"]*\)".*/\1/p' "$ROOT_DIR/native/mod.h" | head -n 1)"
PM_VERSION="${PM_VERSION:-0.1.16}"

if [[ -z "$OUTPUT_IPA" ]]; then
  BASE_NAME="$(basename "$INPUT_IPA" .ipa)"
  mkdir -p "$ROOT_DIR/dist"
  OUTPUT_IPA="$ROOT_DIR/dist/${BASE_NAME}-Philot-v${PM_VERSION}.ipa"
else
  mkdir -p "$(dirname "$OUTPUT_IPA")"
fi

WORK_TMP="$(mktemp -d /tmp/philot_ipa_pack.XXXXXX)"
trap 'rm -rf "$WORK_TMP"' EXIT

echo "============================================================"
echo " PhilotMod IPA 注入与打包"
echo " 输入 IPA:   $INPUT_IPA"
echo " 注入 Dylib: $DYLIB_PATH"
echo " 输出 IPA:   $OUTPUT_IPA"
echo "============================================================"

echo "[1/6] 解压原版 IPA..."
unzip -q "$INPUT_IPA" -d "$WORK_TMP/unpacked"

APP_DIR="$(find "$WORK_TMP/unpacked/Payload" -maxdepth 1 -type d -name '*.app' | head -n 1)"
if [[ -z "$APP_DIR" || ! -d "$APP_DIR" ]]; then
  echo "[ERROR] 输入的 IPA 中未找到 Payload/*.app 目录。" >&2
  exit 1
fi

PLIST="$APP_DIR/Info.plist"
if [[ ! -f "$PLIST" ]]; then
  echo "[ERROR] 未找到 $PLIST" >&2
  exit 1
fi

echo "[2/6] 读取并更新 Info.plist..."
EXEC_NAME="$(python3 - "$PLIST" "$ENABLE_FILE_SHARING" "$BUNDLE_ID" "$DISPLAY_NAME" <<'PY'
import plistlib, sys
plist_path, enable_fs, new_bid, new_name = sys.argv[1], sys.argv[2] == "1", sys.argv[3], sys.argv[4]
with open(plist_path, "rb") as f:
    data = plistlib.load(f)
exec_name = data.get("CFBundleExecutable", "")
orig_bid = data.get("CFBundleIdentifier", "")
orig_ver = data.get("CFBundleShortVersionString", "")
if enable_fs:
    data["UIFileSharingEnabled"] = True
    data["LSSupportsOpeningDocumentsInPlace"] = True
if new_bid:
    data["CFBundleIdentifier"] = new_bid
if new_name:
    data["CFBundleDisplayName"] = new_name
with open(plist_path, "wb") as f:
    plistlib.dump(data, f, fmt=plistlib.FMT_BINARY)
print(f"APP_INFO: bid={data.get('CFBundleIdentifier','')} (orig={orig_bid}) ver={orig_ver}", file=sys.stderr)
print(exec_name)
PY
)"

if [[ -z "$EXEC_NAME" ]]; then
  echo "[ERROR] 无法从 Info.plist 解析 CFBundleExecutable。" >&2
  exit 1
fi

MAIN_BIN="$APP_DIR/$EXEC_NAME"
if [[ ! -f "$MAIN_BIN" ]]; then
  echo "[ERROR] 主可执行文件不存在: $MAIN_BIN" >&2
  exit 1
fi

if [[ "$INJECT_TARGET" == "unity" ]]; then
  TARGET_BIN="$APP_DIR/Frameworks/UnityFramework.framework/UnityFramework"
  if [[ ! -f "$TARGET_BIN" ]]; then
    echo "[ERROR] 指定注入 UnityFramework 但未找到: $TARGET_BIN" >&2
    exit 1
  fi
else
  TARGET_BIN="$MAIN_BIN"
fi

if (( STRIP_PLUGINS == 1 )); then
  echo "  -> 移除 PlugIns / Watch 扩展..."
  rm -rf "$APP_DIR/PlugIns" "$APP_DIR/Watch" "$APP_DIR/com.apple.WatchPlaceholder"
fi

echo "[3/6] 检查二进制脱壳状态与结构..."
if ! python3 "$INJECTOR" inspect "$TARGET_BIN" --fail-on-encrypted >/dev/null 2>&1; then
  echo "[WARN] 检测到目标二进制 cryptid != 0（可能尚未脱壳）！" >&2
  echo "       如果是 App Store 直接抓取的加密 IPA，注入后在真机重签会闪退；请优先使用脱壳后的 Phigros IPA。" >&2
fi

echo "[4/6] 写入 libPhilotMod.dylib 并注入 LC_LOAD_DYLIB..."
mkdir -p "$APP_DIR/Frameworks"
cp -f "$DYLIB_PATH" "$APP_DIR/Frameworks/libPhilotMod.dylib"
chmod 0755 "$APP_DIR/Frameworks/libPhilotMod.dylib"
chmod 0755 "$TARGET_BIN"

LOAD_PATH="@executable_path/Frameworks/libPhilotMod.dylib"

# Remove existing signature cleanly on macOS before patching Mach-O load commands
if command -v codesign >/dev/null 2>&1; then
  codesign --remove-signature "$TARGET_BIN" 2>/dev/null || true
fi

python3 "$INJECTOR" inject "$TARGET_BIN" "$LOAD_PATH"
python3 "$INJECTOR" verify "$TARGET_BIN" "$LOAD_PATH"

if command -v otool >/dev/null 2>&1; then
  echo "  -> otool 校验结果:"
  otool -L "$TARGET_BIN" | grep -E "PhilotMod|UnityFramework" || true
fi

echo "[5/6] 签名处理..."
rm -rf "$APP_DIR/_CodeSignature"

if (( UNSIGNED == 1 )); then
  echo "  -> 已选择 --unsigned：跳过签名（保留未签名结构）"
  rm -f "$APP_DIR/embedded.mobileprovision"
elif [[ -n "$PROVISION_PROFILE" && "$SIGN_ID" != "-" ]]; then
  echo "  -> 使用开发者证书签名: $SIGN_ID"
  cp -f "$PROVISION_PROFILE" "$APP_DIR/embedded.mobileprovision"
  ENT_PLIST="$WORK_TMP/entitlements.plist"
  security cms -D -i "$PROVISION_PROFILE" > "$WORK_TMP/profile.plist"
  python3 - "$WORK_TMP/profile.plist" "$ENT_PLIST" <<'PY'
import plistlib, sys
with open(sys.argv[1], "rb") as f:
    p = plistlib.load(f)
ent = p.get("Entitlements", {})
with open(sys.argv[2], "wb") as f:
    plistlib.dump(ent, f)
PY
  # Sign nested dylibs & frameworks first
  if [[ -d "$APP_DIR/Frameworks" ]]; then
    find "$APP_DIR/Frameworks" -maxdepth 1 \( -name '*.dylib' -o -name '*.framework' \) | while IFS= read -r item; do
      codesign --force --sign "$SIGN_ID" --timestamp=none "$item"
    done
  fi
  if [[ -d "$APP_DIR/PlugIns" ]]; then
    find "$APP_DIR/PlugIns" -maxdepth 1 -name '*.appex' | while IFS= read -r appex; do
      codesign --force --sign "$SIGN_ID" --timestamp=none --entitlements "$ENT_PLIST" "$appex"
    done
  fi
  codesign --force --sign "$SIGN_ID" --timestamp=none --entitlements "$ENT_PLIST" "$APP_DIR"
  codesign --verify --deep --strict "$APP_DIR"
  echo "  -> 证书签名校验通过"
else
  echo "  -> 使用 ad-hoc 签名 (适配 TrollStore 巨魔直装 / Sideloadly / 轻松签 / AltStore 重签)"
  rm -f "$APP_DIR/embedded.mobileprovision"
  codesign --force --sign - "$APP_DIR/Frameworks/libPhilotMod.dylib" >/dev/null 2>&1
  if [[ -d "$APP_DIR/Frameworks" ]]; then
    find "$APP_DIR/Frameworks" -maxdepth 1 -name '*.framework' | while IFS= read -r fw; do
      codesign --force --sign - "$fw" >/dev/null 2>&1 || true
    done
  fi
  codesign --force --sign - "$APP_DIR" >/dev/null 2>&1
fi

echo "[6/6] 重新压缩打包 .ipa..."
# Clean macOS finder junk before zipping
find "$WORK_TMP/unpacked/Payload" -name '.DS_Store' -delete 2>/dev/null || true
rm -f "$OUTPUT_IPA"
ABS_OUT="$(cd "$(dirname "$OUTPUT_IPA")" && pwd)/$(basename "$OUTPUT_IPA")"
(
  cd "$WORK_TMP/unpacked"
  zip -qry "$ABS_OUT" Payload
)

echo "============================================================"
echo " [SUCCESS] IPA 打包完成！"
echo " 输出文件: $ABS_OUT"
ls -lh "$ABS_OUT"
echo "------------------------------------------------------------"
echo " 安装方式:"
echo "  1) TrollStore (巨魔商店): 直接发送到 iPhone/iPad 用巨魔安装即可"
echo "  2) 非越狱自签: 导入 Sideloadly / AltStore / SideStore / 轻松签 / 爱思助手签名安装"
echo "  3) 开启文件共享: 已写入 UIFileSharingEnabled=YES，在「文件」App 可见 Phigros 目录"
echo "============================================================"
