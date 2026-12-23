#!/bin/bash
# 酷动助手.command — macOS 启动脚本
# 作用：给同目录的 kudong_token_mac_* 补上调试授权并 sudo 运行，取到 token 后复制到剪贴板

set -u
cd "$(dirname "$0")" || exit 1

ARCH="$(uname -m)"
if [ "$ARCH" = "arm64" ]; then
  BIN="./kudong_token_mac_arm64"
else
  BIN="./kudong_token_mac_x86_64"
fi

if [ ! -f "$BIN" ]; then
  osascript -e "display alert \"酷动助手\" message \"同目录下没找到 $BIN。\n请确认解压完整（需要 kudong_token_mac_arm64 和 kudong_token_mac_x86_64 两个文件都在）。\" as critical"
  exit 1
fi

chmod +x "$BIN" 2>/dev/null
xattr -d com.apple.quarantine "$BIN" 2>/dev/null

# 微信是 Hardened Runtime，即使是 root 也需要给工具带调试授权才能 task_for_pid
ENT="$(mktemp -t kd_ent)"
cat > "$ENT" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>com.apple.security.cs.debugger</key>
  <true/>
</dict>
</plist>
PLIST

SIGNLOG="$(codesign --force --sign - --entitlements "$ENT" "$BIN" 2>&1)"
rm -f "$ENT"

ERRLOG="$(mktemp -t kd_err)"
OUT="$(sudo "$BIN" 2>"$ERRLOG")"
RC=$?
MSG="$(cat "$ERRLOG" 2>/dev/null)"
rm -f "$ERRLOG"

if [ "$RC" = "0" ] && [ -n "$OUT" ]; then
  printf '%s' "$OUT" | pbcopy
  osascript -e "display alert \"酷动助手 · 提取成功\" message \"绑定码已复制到剪贴板：\n\n$OUT\n\n直接去微信粘贴发给客服即可。\" buttons {\"好\"} default button 1" >/dev/null
  exit 0
fi

case "$RC" in
  2) HINT="未找到微信进程。请先登录电脑微信，并打开「酷动校园」小程序、停在首页。" ;;
  3) HINT="内存里没找到 token。请在小程序里退出重进一次再试。" ;;
  *) HINT="运行出错，详情看下面的信息。" ;;
esac
SAFE="$(printf '%s' "$MSG" | tr -d '"' | tr '\n' ' ' | cut -c1-400)"
osascript -e "display alert \"酷动助手\" message \"$HINT\n\n详情: $SAFE\" as warning" >/dev/null
exit "$RC"
