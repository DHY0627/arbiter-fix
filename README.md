# arbiter-fix —— Arbiter Local 评测器安全加固实现

[NOI Linux](https://www.noi.cn/) 自带评测器 `arbiter_local`（x86-64、Qt5、未 strip 的
闭源二进制，1,065,888 B）的**修复代码**：在反汇编还原的 Qt5 工程上完成源码级加固，
并提供不依赖重编译的运行时加固组件。

> 本仓库只包含**修复后**的工程与修复文档，**不包含原始反汇编基线副本、原始 diff 补丁**。
> 漏洞原理、触发过程与 PoC 见配套研究仓库 `arbiter`（docs/、poc/）。

---

## 一、仓库结构

```
.
├── CMakeLists.txt / arbiter.pro   Qt5 构建（CMake 或 qmake）
├── src/                           修复后的 Qt5 源码
│   ├── secutil.h/.cpp             安全工具层（execvp / 路径校验 / 私有文件）
│   ├── core.h/.cpp                评测核心（降权、rlimit、filter、score 文件）
│   ├── ftp.h/.cpp                 有界拷贝的 FTP 客户端
│   ├── thread.h/.cpp              评测线程（gotoDir 去 shell、路径穿越校验）
│   ├── mainwindow.h/.cpp          GUI（adddir 去 shell）
│   └── ...                        setupinfo / stat / report / dialogs / types
├── tools/filter.cpp               安全判分器（示例 fulltext_e）
├── examples/                      演示题包
├── runtime/                       不依赖重编译的运行时加固
│   ├── arbiter_harden.c           LD_PRELOAD 加固库（降权自检、注入过滤、score 防跟随、rlimit 钳制）
│   ├── safe_filter.c              强化版判分器（C 源码，64 位精确比较）
│   ├── wrapper.sh                 启动封装
│   ├── build.sh                   编译加固库
│   └── tests/                     加固库与判分器测试
├── docs/
│   ├── overview.md                修复方案总览、部署模型、修复边界
│   ├── source-fixes.md            漏洞 → 文件 → 修改点 → 验证 对照表
│   └── hardening.md               运行时加固库细节与测试记录
└── build_fixed.sh                 编译纯 POSIX 部分 + 判分器安全测试
```

---

## 二、快速开始

### 1. 验证（无需 Qt）

```sh
./build_fixed.sh
```

编译 `secutil.cpp`、`core.cpp`、`tools/filter.cpp` 并运行判分器安全测试，
预期：编译零告警、7/7 PASS。

### 2. 完整构建（需 Qt5，NOI Linux 环境）

```sh
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j4
./arbiter_local
```

依赖 Qt5 Core / Gui / Widgets / PrintSupport / Network（5.12+）。
也可用 qmake：`qmake arbiter.pro && make -j4`。

### 3. 运行时加固（可选，不重编译）

```sh
cd runtime && ./build.sh && cd ..
ARBITER_HARDEN_MODE=strict runtime/wrapper.sh /path/to/arbiter_local
```

`LD_PRELOAD` 对 setuid 二进制无效，此层不能替代源码修复。

---

## 三、修复覆盖

完整对照见 [docs/source-fixes.md](docs/source-fixes.md)。

| 类别 | 漏洞 | 修复手段 |
|---|---|---|
| 降权 | V-01 | `euid==0` 才切换：先组后户、失败 `_exit(126)`、`setuid(0)` 自检；普通用户部署保持自身身份 |
| 命令注入/路径 | V-12/19/22/23/25 | 全部 `system()` → `execvp` / 进程内 `QDir` 复制删除 |
| 资源限制 | V-14/16 | `rlim_max` 钳制（含普通用户上限退化）；追加 CPU/CORE/FSIZE/NOFILE/NPROC |
| score 文件 | V-17/18/20 | 每次评测 `mkstemp` 私有文件 + `O_NOFOLLOW`，有界回填 |
| 字符串溢出 | V-08/08b/13/21/34 | 全部 `snprintf`/有界拷贝 |
| FTP | V-08b/09/10/13/21/34 | PASV 解析长度校验、拒 CRLF、口令不落日志 |
| 路径穿越 | V-33 | 玩家名/任务名/filter 名单分量校验 + realpath 越界校验 |
| 判分器 | V-26/27/28/29/30/31/03 | 拒 nan/inf、eps 1e-6、long long 精确比较、普通文件校验、失败即 0 分 |

---

## 四、部署模型（重要）

| 评测器启动身份 | 行为 |
|---|---|
| 普通用户（官方部署） | 无 `CAP_SETUID`，不尝试切换身份，选手进程继承评测器身份；同 uid 越权需部署方隔离 |
| root | fail-closed 降权到 60000:2000，任一步失败即 `_exit(126)` |

普通用户部署下，请把评测器本身跑在**专用低权限用户**下，以缩小选手能访问的范围；
该问题无法由代码单独根除。详见 [docs/overview.md](docs/overview.md)。

---

## 五、验证记录

| 项目 | 结果 |
|---|---|
| `g++ -c src/secutil.cpp` / `src/core.cpp`（-Wall -Wextra） | 通过，零告警 |
| `g++ -O2 tools/filter.cpp` | 通过 |
| 判分器安全测试 7 项 | 7/7 PASS |
| 普通用户下 LD_PRELOAD 加固库（`setuid(60000)` EPERM） | 放行继续运行，不再 126 |
| 加固库自身测试 | 通过（见 runtime/tests） |
| Qt 全量编译 | 未在非 NOI 环境验证（本机无 Qt5 开发包） |

---

## 六、免责声明

本项目为安全研究/教学用途，研究对象为公开发布的评测器二进制。
请遵守相关法律法规，勿用于未经授权的系统。
