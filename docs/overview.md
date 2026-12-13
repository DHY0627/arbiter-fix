# 修复方案总览

本仓库在反汇编还原的 `arbiter_local` Qt5 工程上做源码级修复，并提供不依赖重编译的
运行时组件。漏洞编号与原理见配套研究仓库 `arbiter` 的 `docs/vulnerabilities/`。

---

## 1. 三层修复

| 层 | 文件 | 作用 | 部署方式 |
|---|---|---|---|
| 源码级修复 | 仓库根工程（`src/`、`tools/`） | 从源码消灭注入、越界、降权、资源限制类问题 | 重新编译 |
| 运行时加固 | `runtime/arbiter_harden.c` → `libarbiter_harden.so` | LD_PRELOAD 拦截 libc，拦截降权失败、注入、符号链接、FIFO、rlimit 放宽 | 不重编译 |
| 判分器替换 | `runtime/safe_filter.c` → `safe_filter` | 修复 NaN / eps / 32 位截断 / 空输出 / FIFO 类判分漏洞 | 替换题包 filter |

三层互补：源码级是根治，运行期层用于无法重编译的存量部署。

---

## 2. 部署模型（V-01 自适应）

评测机实际以**普通用户**运行（官方 NOI Linux 的启动方式），也可能被 root 启动，
两种情况下降权语义不同：

| 启动身份 | 修复后的行为 |
|---|---|
| 普通用户 | 没有 `CAP_SETUID`，`setuid(60000)` 必然 `EPERM`。修复跳过切换、保持自身身份继续评测（原版忽略失败继续，行为相同但不再把评测打成 126） |
| root | 先 `setgid`/`setgroups` 再 `setuid` 到 60000:2000，任一步失败 `_exit(126)`；再 `setuid(0)` 自检回不到 root |

降权目标可由 `ARBITER_RUN_UID` / `ARBITER_RUN_GID` 覆盖。

**边界**：普通用户部署下，选手与评测器同 uid（同用户越权），代码无法单独消除。
部署方应让评测器本身以专用低权限用户运行，并配合题包目录权限隔离。

---

## 3. 无法在源码层表达的问题

| 问题 | 原因 | 处理 |
|---|---|---|
| 32 位 `strcpy_chk` 栈布局缺陷 | 原二进制编译产物，还原工程无此实现 | 运行时层（`arbiter_harden.c`）兜底 |
| V-02 答案文件权限 | 取决于部署时的文件权限 | 部署检查清单 |
| V-04/05/06/07 | 需要进程隔离（cgroup/namespace/独立用户） | 部署方配置 + 运行时隔离 |
| V-11/15/20 | 全局 `/tmp` 路径与共享状态 | 源码层已改私有 score 文件，基本消除 |
| V-24 | 产物残留，取决于部署目录权限 | 部署清理 |

---

## 4. 文档索引

| 文件 | 内容 |
|---|---|
| [source-fixes.md](source-fixes.md) | 漏洞 → 文件 → 修改点 → 验证 对照表 |
| [hardening.md](hardening.md) | 运行时加固库实现细节、测试记录、bug 修复历史 |

---

## 5. 构建与验证

```sh
./build_fixed.sh    # 编译 secutil/core/filter + 判分器安全测试（7 项）
mkdir build && cd build && cmake .. && make -j4   # 完整 Qt 构建
cd runtime && ./build.sh                           # 编译加固库
```

验证结果见根 README「验证记录」。
