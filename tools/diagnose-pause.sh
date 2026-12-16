#!/bin/sh
# diagnose-pause.sh — 定位「倒计时为什么暂停」
#
# 用法：
#   sh tools/diagnose-pause.sh   # 在仓库根目录执行
#
# 它会先编译一个诊断程序（复用插件自己的检测代码），然后每秒打印一次
# 所有可能的暂停来源。运行后请离开键盘，等到你观察到「应该暂停但没暂停」
# 或「不该暂停却暂停了」的时刻，按 Ctrl+C 结束，把输出提供给开发者。

set -e

SRC_DIR="$(cd "$(dirname "$0")/.." && pwd)/chronoguard"
BIN="/tmp/diag-pause"

if [ ! -d "$SRC_DIR" ]; then
  echo "找不到源码目录: $SRC_DIR" >&2
  exit 1
fi

echo "正在编译诊断程序..."
cc -o "$BIN" "$(dirname "$0")/diag-pause.c" \
   "$SRC_DIR/panel-plugin/chronoguard-focus.c" \
   "$SRC_DIR/panel-plugin/chronoguard-idle.c" \
   "$SRC_DIR/panel-plugin/chronoguard-audio.c" \
   -I"$SRC_DIR/panel-plugin" \
   $(pkg-config --cflags --libs glib-2.0 gio-2.0 libxfce4util-1.0 x11 xscrnsaver libpulse) \
   -DHAVE_LIBX11=1 -DHAVE_LIBPULSE=1 -pthread

echo "编译完成，开始监视（10 分钟，Ctrl+C 提前结束）"
echo "------------------------------------------------------------"
exec "$BIN"
