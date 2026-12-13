#!/bin/sh
# 演示脚本: 编译 arbiter -> 编译 filter -> 在临时目录跑 2 个样例
set -e

ROOT=$(cd "$(dirname "$0")/.." && pwd)
WORK=/tmp/arbiter_demo
rm -rf "$WORK"
mkdir -p "$WORK"
cd "$WORK"

echo "== 准备样例数据 =="
mkdir -p "$ROOT/examples/prob/evaldata"
printf '1 2\n'   > "$ROOT/examples/prob/evaldata/a+b1.in"
printf '3\n'     > "$ROOT/examples/prob/evaldata/a+b1.ans"
printf '100 250\n' > "$ROOT/examples/prob/evaldata/a+b2.in"
printf '350\n'   > "$ROOT/examples/prob/evaldata/a+b2.ans"

echo "== 运行评测 =="
"$ROOT/arbiter" \
    --home "$ROOT/examples/prob" \
    --task "a+b" \
    --src  "$ROOT/examples/a+b.cpp" \
    --samples 2 --tl 1.0 --ml 256 --plug fulltext_e

echo
echo "== 工作目录内容 =="
ls -l
