#!/bin/bash
# 构建修复组件并运行自测
set -e
cd "$(dirname "$0")"
CC=${CC:-gcc}

echo "== 1/3 编译加固库 =="
$CC -shared -fPIC -O2 -Wall -Wextra -o libarbiter_harden.so arbiter_harden.c -ldl
echo "   libarbiter_harden.so"

echo "== 2/3 编译安全判分器 =="
$CC -O2 -Wall -Wextra -o safe_filter safe_filter.c -lm
echo "   safe_filter"

echo "== 3/3 编译测试并运行 =="
$CC -O2 -Wall -Wextra -o tests/test_harden tests/test_harden.c
LD_PRELOAD=./libarbiter_harden.so tests/test_harden
echo
FILTER=./safe_filter bash tests/test_filter.sh
