#!/bin/bash
# wrapper.sh —— 以 root 直接启动 Arbiter（关闭 setuid 位），加载加固层与资源限制
#
# 用法：
#   sudo ./wrapper.sh /path/to/arbiter_local [arbiter 参数...]
# 说明：
#   1. 若二进制带 setuid 位，内核会忽略 LD_PRELOAD，必须先 chmod u-s；
#   2. 本脚本只做「进程级」加固，不替代 fix/patch-notes.md 中的源码修复；
#   3. 评测选手进程的资源限制由 arbiter_harden.so 在 setrlimit 处接管，
#      并可用 HARDEN_CPU / HARDEN_FSIZE 追加限制。
set -eu

HERE=$(cd "$(dirname "$0")" && pwd)
BIN=${1:?用法: wrapper.sh <arbiter_local> [参数...]}
shift

if [ "$(id -u)" -ne 0 ]; then
  echo "错误：需要 root 运行（Arbiter 需要创建/切换评测用户）" >&2
  exit 1
fi

if [ -u "$BIN" ]; then
  echo "错误：$BIN 带 setuid 位，LD_PRELOAD 会被内核忽略。" >&2
  echo "      请先执行: chmod u-s $BIN，再由 root 直接启动。" >&2
  exit 1
fi

[ -f "$HERE/libarbiter_harden.so" ] || { echo "请先运行 fix/build.sh" >&2; exit 1; }

# 兜底限制（harden 层还会在 setrlimit 处逐项钳制）
ulimit -c 0              # V-16：禁止 core dump
ulimit -f 524288         # 单文件 512 MiB，防写满磁盘（V-21/V-24）
ulimit -n 4096           # 文件描述符上限

export HARDEN_MODE=${HARDEN_MODE:-compat}
export HARDEN_CPU=${HARDEN_CPU:-}
export HARDEN_FSIZE=${HARDEN_FSIZE:-}

exec env LD_PRELOAD="$HERE/libarbiter_harden.so" "$BIN" "$@"
