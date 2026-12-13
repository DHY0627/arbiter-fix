#!/bin/bash
# 测试 safe_filter 的判分行为（覆盖 V-26/V-27/V-28/V-29/V-30/V-31）
set -u
cd "$(dirname "$0")/.."
FILTER=${FILTER:-./safe_filter}
[ -x "$FILTER" ] || { echo "先运行 build.sh"; exit 1; }

SCORE=$(mktemp)
work=$(mktemp -d)
trap 'rm -rf "$work" "$SCORE"' EXIT
pass=0; fail=0

run() { # run <名称> <期望:right|wrong> <ans内容> <out内容>
  local name=$1 want=$2 ans=$3 out=$4
  printf '%s\n' "$ans" > "$work/a.ans"
  printf '%s\n' "$out" > "$work/a.out"
  SAFE_SCORE="$SCORE" "$FILTER" /dev/null "$work/a.out" "$work/a.ans" >/dev/null 2>&1
  local rc=$?
  if { [ "$want" = right ] && [ $rc -eq 0 ]; } || { [ "$want" = wrong ] && [ $rc -ne 0 ]; }; then
    printf '%-40s PASS\n' "$name"; pass=$((pass+1))
  else
    printf '%-40s FAIL (rc=%d want=%s)\n' "$name" "$rc" "$want"; fail=$((fail+1))
  fi
}

run "整数正确"            right "3"      "3"
run "整数 +2^32 不再等价" wrong "3"      "4294967299"
run "整数 4 不等于 3"     wrong "3"      "4"
run "浮点正确"            right "3.0"    "3.0"
run "浮点 eps=0.1 不再通过" wrong "3"     "3.09"
run "NaN 不再判对"        wrong "3"      "nan"
run "inf 不再判对"        wrong "3"      "inf"
run "空输出不撞 -1 初值"  wrong "-1"     ""
run "字符串正确"          right "hello"  "hello"
run "字符串不同"          wrong "hello"  "hell0"

# FIFO 用例：safe_filter 必须立刻判错而不是阻塞
ans="-1"
printf '%s\n' "$ans" > "$work/a.ans"
rm -f "$work/a.out"; mkfifo "$work/a.out"
timeout 5 env SAFE_SCORE="$SCORE" "$FILTER" /dev/null "$work/a.out" "$work/a.ans" >/dev/null 2>&1
rc=$?
if [ $rc -ne 0 ] && [ $rc -ne 124 ]; then
  printf '%-40s PASS\n' "FIFO 输出不阻塞"; pass=$((pass+1))
else
  printf '%-40s FAIL (rc=%d)\n' "FIFO 输出不阻塞" "$rc"; fail=$((fail+1))
fi

# 符号链接输出用例：O_NOFOLLOW 必须拒绝
ln -s /etc/passwd "$work/a.out" 2>/dev/null || { rm -f "$work/a.out"; ln -s /etc/passwd "$work/a.out"; }
timeout 5 env SAFE_SCORE="$SCORE" "$FILTER" /dev/null "$work/a.out" "$work/a.ans" >/dev/null 2>&1
rc=$?
if [ $rc -ne 0 ] && [ $rc -ne 124 ]; then
  printf '%-40s PASS\n' "符号链接输出被拒绝"; pass=$((pass+1))
else
  printf '%-40s FAIL (rc=%d)\n' "符号链接输出被拒绝" "$rc"; fail=$((fail+1))
fi

echo
echo "通过 $pass，失败 $fail"
[ $fail -eq 0 ]
