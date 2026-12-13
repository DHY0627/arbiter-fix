#!/usr/bin/env bash
# build_fixed.sh —— 编译"源码级修复版"中不依赖 Qt 的部分，并跑判分器安全测试
#
# 覆盖：
#   - src/secutil.cpp   安全工具层
#   - src/core.cpp      评测核心（execvp / rlimit / 降权 / 私有 score 文件）
#   - tools/filter.cpp  安全判分器
#
# 完整 Qt GUI 需要 Qt5 开发环境（NOI Linux）：
#   mkdir build && cd build && cmake .. && make -j4
set -u

cd "$(dirname "$0")" || exit 1
CXX="${CXX:-g++}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

fail=0
step() { printf '\n\033[1;36m== %s ==\033[0m\n' "$1"; }

step "编译纯 POSIX 核心"
if ! "$CXX" -std=c++17 -Wall -Wextra -D_GNU_SOURCE -c src/secutil.cpp -o "$TMP/secutil.o"; then
    echo "FAIL: secutil.cpp"; fail=1
fi
if ! "$CXX" -std=c++17 -Wall -Wextra -D_GNU_SOURCE -c src/core.cpp -o "$TMP/core.o"; then
    echo "FAIL: core.cpp"; fail=1
fi
[ "$fail" -eq 0 ] && echo "PASS: core 编译通过"

step "编译安全判分器"
if "$CXX" -std=c++17 -O2 -o "$TMP/filter" tools/filter.cpp; then
    echo "PASS: filter 编译通过"
else
    echo "FAIL: filter 编译失败"; fail=1
fi

step "判分器安全测试"

# run_case <name> <answer-content> <output-file> <expected-score>
run_case() {
    local name="$1" ans="$2" out="$3" want="$4"
    local d; d="$(mktemp -d "$TMP/case.XXXXXX")"
    printf '%s' "$ans" > "$d/ans"
    printf '' > "$d/in"
    ARBITER_SCORE_PATH="$d/score" "$TMP/filter" "$d/in" "$out" "$d/ans" 2>/dev/null
    local got; got="$(tail -1 "$d/score" 2>/dev/null)"
    rm -rf "$d"
    if [ "$got" = "$want" ]; then
        echo "PASS: $name (score=$got)"
    else
        echo "FAIL: $name (want=$want got=${got:-<none>})"; fail=1
    fi
}

d="$(mktemp -d "$TMP/case.XXXXXX")"
printf '1 2 3\n' > "$d/ans"; printf '1 2 3\n' > "$d/out"
run_case "正确输出" "1 2 3" "$d/out" "100"
rm -rf "$d"

d="$(mktemp -d "$TMP/case.XXXXXX")"
printf 'nan\n' > "$d/out"
run_case "NaN 输出" "1" "$d/out" "0"
rm -rf "$d"

d="$(mktemp -d "$TMP/case.XXXXXX")"
printf '4294967297\n' > "$d/out"
run_case "2^32+1 整数（32 位截断）" "1" "$d/out" "0"
rm -rf "$d"

d="$(mktemp -d "$TMP/case.XXXXXX")"
printf '1.05\n' > "$d/out"
run_case "eps 过宽（1.05 vs 1.0）" "1.0" "$d/out" "0"
rm -rf "$d"

d="$(mktemp -d "$TMP/case.XXXXXX")"
: > "$d/out"
run_case "空输出" "1" "$d/out" "0"
rm -rf "$d"

d="$(mktemp -d "$TMP/case.XXXXXX")"
mkfifo "$d/out"
timeout 5 env ARBITER_SCORE_PATH="$d/score" "$TMP/filter" "$d/in" "$d/out" "$d/ans" 2>/dev/null
got="$(tail -1 "$d/score" 2>/dev/null)"
[ "$got" = "0" ] && echo "PASS: FIFO 输出不阻塞且判 0" || { echo "FAIL: FIFO"; fail=1; }
rm -rf "$d"

d="$(mktemp -d "$TMP/case.XXXXXX")"
printf '1\n' > "$d/ans"; printf '1\n' > "$d/real"; ln -s "$d/real" "$d/out"
run_case "符号链接输出" "1" "$d/out" "0"
rm -rf "$d"

echo
if [ "$fail" -eq 0 ]; then
    echo "全部通过"
else
    echo "存在失败项"; exit 1
fi
