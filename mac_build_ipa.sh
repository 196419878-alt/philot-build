#!/usr/bin/env bash
set -euo pipefail

# One-command macOS builder for Philot iOS (.dylib + .framework + injected .ipa).
#
# Examples:
#   ./mac_build_ipa.sh                            # Auto-detect input/*.ipa or build dylib only
#   ./mac_build_ipa.sh /path/to/Phigros.ipa       # Compile dylib & package Phigros-Philot.ipa
#   ./mac_build_ipa.sh --dylib-only               # Build dist/libPhilotMod.dylib & PhilotMod.framework only
#   ./mac_build_ipa.sh --skip-build Phigros.ipa   # Reuse existing dist/libPhilotMod.dylib to pack IPA

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
DYLIB_ONLY=0
SKIP_BUILD=0
PASS_ARGS=()
INPUT_IPA=""

while [[ $# -gt 0 ]]; do
  case "$1" in
    --dylib-only)
      DYLIB_ONLY=1
      shift
      ;;
    --skip-build)
      SKIP_BUILD=1
      shift
      ;;
    -h|--help)
      cat <<'EOF'
Philot iOS macOS 一键打包工具

用法:
  ./mac_build_ipa.sh [原版Phigros.ipa] [选项]

模式选项:
  --dylib-only             仅编译 dist/libPhilotMod.dylib 和 dist/PhilotMod.framework
  --skip-build             跳过 C++ 编译，直接使用已有 dist/libPhilotMod.dylib 打包 IPA

IPA 打包选项 (透传给 tools/package_ipa.sh):
  --output <路径>          输出 IPA 路径
  --bundle-id <包名>       修改 Bundle ID
  --display-name <名称>    修改桌面名称
  --inject-target <目标>   main (默认) 或 unity
  --sign <签名身份>        苹果开发者证书名称 (默认 ad-hoc "-")
  --profile <描述文件>     .mobileprovision 路径
  --strip-plugins          移除 PlugIns / Watch 扩展
  --unsigned               输出未签名 IPA
  --no-file-sharing        不启用 iOS 文件共享

如果不传 IPA 路径，脚本会自动查找 input/ 目录中的第一个 .ipa 文件。
EOF
      exit 0
      ;;
    --dylib|--output|--bundle-id|--display-name|--inject-target|--sign|--profile)
      PASS_ARGS+=("$1" "$2")
      shift 2
      ;;
    --strip-plugins|--unsigned|--no-file-sharing)
      PASS_ARGS+=("$1")
      shift
      ;;
    *)
      if [[ -z "$INPUT_IPA" && -f "$1" ]]; then
        INPUT_IPA="$1"
      else
        PASS_ARGS+=("$1")
      fi
      shift
      ;;
  esac
done

if (( SKIP_BUILD == 0 )); then
  bash "$SCRIPT_DIR/tools/build_ios_dylib.sh" "$SCRIPT_DIR/dist"
fi

if (( DYLIB_ONLY == 1 )); then
  echo ""
  echo "[完成] 仅编译模式结束。你可以将以下文件直接拖入 Sideloadly / 轻松签 / TrollFools 注入 Phigros:"
  echo "  $SCRIPT_DIR/dist/libPhilotMod.dylib"
  echo "  $SCRIPT_DIR/dist/PhilotMod.framework"
  exit 0
fi

if [[ -z "$INPUT_IPA" ]]; then
  AUTO_IPA="$(find "$SCRIPT_DIR/input" -maxdepth 1 -type f -name '*.ipa' | sort | head -n 1 || true)"
  if [[ -n "$AUTO_IPA" ]]; then
    INPUT_IPA="$AUTO_IPA"
    echo "[自动发现] 使用 input 目录下的 IPA: $INPUT_IPA"
  fi
fi

if [[ -z "$INPUT_IPA" ]]; then
  echo ""
  echo "============================================================"
  echo " 已编译完成 libPhilotMod.dylib 与 PhilotMod.framework！"
  echo " (未提供原版 Phigros.ipa，因此跳过 IPA 重打包步骤)"
  echo ""
  echo " 下一步生成成品 .ipa 只需二选一："
  echo "  方式 A: 把脱壳原版 Phigros.ipa 放入 input/ 文件夹，再运行 ./mac_build_ipa.sh"
  echo "  方式 B: 直接执行 ./mac_build_ipa.sh --skip-build /路径/Phigros.ipa"
  echo "  方式 C: 直接把 dist/libPhilotMod.dylib 拖进 Sideloadly / 轻松签 注入原版 IPA"
  echo "============================================================"
  exit 0
fi

bash "$SCRIPT_DIR/tools/package_ipa.sh" "$INPUT_IPA" ${PASS_ARGS[@]+"${PASS_ARGS[@]}"}
