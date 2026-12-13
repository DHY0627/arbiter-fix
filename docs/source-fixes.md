# 源码级修复对照表

本仓库根目录就是**修复后的完整 Qt5 工程**（`src/`、`tools/`、`examples/`），
不再保留原始基线副本与 diff 补丁。本文件给出漏洞 → 文件 → 修改点 → 验证的对照。

- 修复版工程：仓库根（可直接构建，见根 README）
- 运行时兜底：`runtime/arbiter_harden.c`、`runtime/safe_filter.c`
- 部署前提与修复边界：`docs/overview.md`

> 说明：还原工程保留了原二进制中**不可在源码层表达**的缺陷（例如 32 位
> `strcpy_chk` 的栈布局），但所有能从源码消灭的注入、越界、降权、资源限制
> 问题都已修掉。运行期的兜底（LD_PRELOAD）仍见 `runtime/arbiter_harden.c`。

---

## 一、修复总览

| 漏洞 | 文件 | 函数/位置 | 修复方式 |
|---|---|---|---|
| V-01 降权失败静默 | `src/core.cpp` | `runUnderCtrl` 子进程 | `euid==0` 时先 `setgid`+`setgroups` 再 `setuid`，任一步失败 `_exit(126)`；再 `setuid(0)` 自检；普通用户运行时不切换身份（部署自适应） |
| V-01 降权顺序 | `src/core.cpp` | `runUnderCtrl` | 原顺序 `seteuid→setuid→setgid→setegid` 改为 `setgid→setgroups→setuid`；降权目标可由 `ARBITER_RUN_UID/GID` 覆盖 |
| V-03 输出文件符号链接 | `src/core.cpp`, `src/secutil.*` | `sampletest`, `callfilter` | 读前 `lstat` 判普通文件，打开带 `O_NOFOLLOW` |
| V-03 判分器读输出 | `tools/filter.cpp` | `read_regular_file` | `lstat` + `O_NOFOLLOW`，非普通文件直接判 0 |
| V-06 部分给分 | `tools/filter.cpp` | `main` | 保留比例给分但只做精确 token 比较 |
| V-08 PASV 越界 | `src/ftp.cpp` | `ParsePasvReply` | 增加目标缓冲长度参数，解析前校验字段长度 |
| V-08b Host 越界 | `src/ftp.cpp` | `List` | 栈缓冲 `host[32]`→`host[64]`，有界拷贝 |
| V-09 明文口令 | `src/ftp.cpp` | `Login` | 口令不写日志，USER/PASS 长度上限 128 |
| V-10 CRLF 注入 | `src/ftp.cpp` | `GetDir`, `setDir` | `CWD` 参数拒绝 `\r`/`\n` |
| V-12 编译产物名注入 | `src/core.cpp` | `CompileSrc` | 改为 `argv` 形式 `execvp`，不再拼 shell |
| V-13 setDir 溢出 | `src/ftp.cpp` | `setDir` | `strcpy(m_dir)`→带上限 `snprintf` |
| V-14 rlimit 硬限制 | `src/core.cpp` | `apply_child_limits` | `rlim_max = rlim_cur`，子进程无法提回 |
| V-16 资源限制 | `src/core.cpp` | `apply_child_limits` | 追加 `RLIMIT_CPU/CORE/FSIZE/NOFILE/NPROC` |
| V-17 全局 score 文件 | `src/core.cpp` | `sampletest`, `callfilter` | 每次评测 `mkstemp` 私有文件，`O_NOFOLLOW` |
| V-18 消息溢出 | `src/core.cpp` | `readscorefile` | `strcpy(path,line)`→`snprintf(msg,msgsz,...)` |
| V-19/V-23/V-25 命令注入 | `src/core.cpp` | `sampletest`, `TaskTest`, `CompileSrc` | 全部 `system()` 改 `execvp`/进程内复制 |
| V-21 ReadReply 溢出 | `src/ftp.cpp` | `ReadReply` | `strcpy(m_reply)`→`snprintf` |
| V-22 清理命令注入 | `src/thread.cpp` | `gotoDir` | `system("find...|xargs")` 改为 `QDir` 遍历删除 |
| V-22 任意删除 | `src/thread.cpp` | `gotoDir` | 删除不跟随符号链接，仅删条目本身 |
| V-26 NaN 绕过 | `tools/filter.cpp` | `parse_tokens` | 严格 `strtold`，显式拒绝 nan/inf |
| V-27 eps 过宽 | `tools/filter.cpp` | `tokens_equal` | 相对误差 1e-6 |
| V-28 整数/浮点不一致 | `tools/filter.cpp` | `parse_tokens`/`tokens_equal` | 统一数值比较 |
| V-29 32 位截断 | `tools/filter.cpp` | `Token`/`tokens_equal` | 整数 `long long` 精确比较 |
| V-30/V-03 非普通文件 | `tools/filter.cpp` | `read_regular_file` | `lstat`+`O_NOFOLLOW` |
| V-31 读失败判分 | `src/core.cpp`, `tools/filter.cpp` | `sampletest`, `main` | filter 失败/文件不可读一律 0 分 |
| V-33 路径穿越 | `src/thread.cpp`, `src/setupinfo.cpp` | `evalPlayer`, `loadPlayerInfo` | 选手名/任务名/filter 名做单分量与字符校验 |
| V-33 目录越界 | `src/thread.cpp` | `gotoDir` | 切换前 `realpath` 校验目标在选手根目录下 |
| V-33 目录名注入 | `src/mainwindow.cpp` | `adddir` | `system("cp -rf")` 改为 `QDir` 进程内递归复制 |
| V-34 回复解析越界 | `src/ftp.cpp` | `List` | `recv` 结果按实际长度有界拷贝 |

---

## 二、新增文件

| 文件 | 作用 |
|---|---|
| `src/secutil.h` / `src/secutil.cpp` | 安全工具层：`exec_cmd`（execvp 执行）、`safe_path_component`、`path_within`（realpath 前缀校验）、`open_regular_ro`、`copy_file`、`make_private_file` |

## 三、保留但无法在源码层修复的项

| 漏洞 | 原因 | 兜底 |
|---|---|---|
| V-02 答案文件可读 | 文件权限由评测环境决定 | `runtime/arbiter_harden.c` + 部署检查清单 |
| V-04/V-05/V-06/V-07 | 需要 cgroup/内核隔离（fork bomb、文件数、句柄、时间） | `RLIMIT_*` 已覆盖一部分；完整隔离需容器 |
| V-11/V-15/V-20 | 全局 `/tmp/_eval.score` 竞争仅在被替换为符号链接时触发 | 私有 score 文件已消除；仍建议 `TMPDIR` 指向私有目录 |
| V-24 | 用户目录权限/`umask` | 部署配置 |

## 四、编译验证

```sh
# 纯 POSIX 部分（core + secutil）可独立编译
g++ -std=c++17 -Wall -Wextra -D_GNU_SOURCE -c src/secutil.cpp -o /tmp/secutil.o
g++ -std=c++17 -Wall -Wextra -D_GNU_SOURCE -c src/core.cpp   -o /tmp/core.o

# 判分器
g++ -std=c++17 -O2 -o /tmp/filter tools/filter.cpp

# 完整 Qt 工程（需 Qt5 开发环境，如 NOI Linux）
mkdir -p build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release && make -j4
```

本机（无 Qt5 开发包）已验证：`secutil.cpp`、`core.cpp`、`tools/filter.cpp`
编译通过。Qt 相关文件（`thread.cpp`/`mainwindow.cpp`/`ftp.cpp` 等）需在
NOI Linux 上编译验证。

## 五、判分器安全测试（已通过）

| 用例 | 结果 |
|---|---|
| 正确答案 `1 2 3` | 100 |
| 输出 `nan` | 0 |
| 输出 `4294967297`（2³²+1，对答案 `1`） | 0（原版因 32 位截断判对） |
| 输出 `1.05`（对答案 `1.0`） | 0（原版 eps=0.1 判对） |
| 空输出 | 0 |
| 输出为 FIFO | 0，且不阻塞 |
| 输出为符号链接 | 0 |

## 六、与运行期加固库的关系

- 本仓库根目录的工程是**根治**：漏洞从源码消灭。
- `runtime/arbiter_harden.c` 是**兜底**：在不能重编译的部署里拦截，两者互补。
- 两者叠加时，加固库的拦截点不会再触发（因为危险调用已不存在），
  但保留它可防御未覆盖的第三方组件（如题包自带 filter）。
