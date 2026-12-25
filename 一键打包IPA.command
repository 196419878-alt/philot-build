#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

echo "============================================================"
echo "        Philot iOS 一键编译 & IPA 打包工具 (macOS)"
echo "============================================================"
echo ""

AUTO_IPA="$(find "./input" -maxdepth 1 -type f -name '*.ipa' | sort | head -n 1 || true)"

if [[ -n "$AUTO_IPA" ]]; then
  echo "检测到 input/ 目录中已有原版 IPA："
  echo "  $AUTO_IPA"
  echo ""
  bash "./mac_build_ipa.sh" "$AUTO_IPA"
else
  echo "未在 input/ 目录检测到原版 Phigros.ipa。"
  echo "你可以："
  echo "  1) 直接将【脱壳原版 Phigros.ipa】拖入本终端窗口，然后按回车 -> 自动编译并打包成品 .ipa"
  echo "  2) 直接按回车 -> 仅编译输出 dist/libPhilotMod.dylib 与 dist/PhilotMod.framework"
  echo ""
  printf "请拖入 Phigros.ipa (或直接回车): "
  IFS= read -r RAW_PATH || true

  # Clean Finder drag-and-drop quotes and backslash-escaped spaces
  CLEAN_PATH="$(python3 - "$RAW_PATH" <<'PY'
import shlex, sys
s = sys.argv[1].strip()
if not s:
    print("")
else:
    try:
        parts = shlex.split(s)
        print(parts[0] if parts else s)
    except Exception:
        print(s.strip("'\""))
PY
)"

  if [[ -n "$CLEAN_PATH" ]]; then
    bash "./mac_build_ipa.sh" "$CLEAN_PATH"
  else
    bash "./mac_build_ipa.sh" --dylib-only
  fi
fi

echo ""
echo "正在打开输出目录 dist/ ..."
open "./dist" 2>/dev/null || true
echo ""
read -n 1 -s -r -p "按任意键关闭窗口..."
echo ""
