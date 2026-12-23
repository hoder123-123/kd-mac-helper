#!/bin/bash
# 在 Mac 上编译 Mac 版助手（需要 Xcode 命令行工具：xcode-select --install）
set -e
cd "$(dirname "$0")"

# 优先编通用二进制（Apple Silicon + Intel），失败就退回本机架构
if clang -O2 -arch arm64 -arch x86_64 -o kudong_token_mac helper_mac.c 2>/dev/null; then
  echo "已生成通用二进制 kudong_token_mac（arm64 + x86_64）"
else
  clang -O2 -o kudong_token_mac helper_mac.c
  echo "已生成本机架构二进制 kudong_token_mac"
fi

chmod +x kudong_token_mac 酷动助手.command
echo "完成。把 kudong_token_mac 和 酷动助手.command 一起发给顾客。"
