# 源码级修复笔记

> Arbiter Local 未公开源码，本文件给出**若拿到源码时应如何改**的具体方案（关键 diff 片段），
> 与可直接部署的 `runtime/arbiter_harden.c` / `runtime/safe_filter.c` 互补。
> 每条对应 `docs/vulnerabilities/` 中的漏洞编号。

---

## 1. 权限与隔离

### V-01 降权顺序错误且不检查返回值

现状：`runUnderCtrl` 里先 setuid 后 setgid，且不检查返回值，失败后仍继续执行选手代码。

部署前提：评测机实际以普通用户运行（非 root）。此时没有 `CAP_SETUID`，四个调用
全部 `EPERM`，选手与评测器同 uid（同用户越权）；仅当评测机被 root 启动时，选手才
能 `setuid(0)` 恢复 root。修复必须两种部署都正确：

修复：

```c
/* euid==0 才需要（也才能）切换身份；失败必须终止 */
if (geteuid() == 0) {
    if (setgroups(0, NULL) != 0 ||
        setgid(gid) != 0 ||
        setuid(uid) != 0) {
        fprintf(stderr, "drop privileges failed: %s\n", strerror(errno));
        _exit(126);      /* fail-closed，绝不在 root 下跑选手代码 */
    }
    if (setuid(0) == 0) _exit(126);   /* 降权后复核：确认回不到 root */
}
/* 普通用户部署：无 CAP_SETUID，保持自身身份；部署方应让评测器本身
   以专用低权限用户运行，否则选手与评测器同用户，隔离无从谈起。 */
```

### V-05 无进程组隔离，可杀评测器

```c
/* 子进程：自成会话/进程组，评测器只 kill 组 */
pid = fork();
if (pid == 0) {
    setsid();               /* 或 setpgid(0, 0) */
    execv(...);
}
/* 超时/清理：只杀评测启动的进程组 */
kill(-pid, SIGKILL);
```

### V-06 fork 逃逸

```c
/* 子进程加入 cgroup v2 的叶子组，退出后清理整个 cgroup */
write_file("/sys/fs/cgroup/arbiter/<pid>/cgroup.procs", pid);
/* 超时后 */
write_file("/sys/fs/cgroup/arbiter/<pid>/cgroup.kill", "1");
```

### V-15 `/proc` 可窥探

系统配置层面：`mount -o remount,hidepid=2 /proc`，并让评测器与选手使用不同 uid（V-01 修复后自然成立）。

---

## 2. 答案与判分隔离

### V-02 标准答案同 uid 可读

```c
/* 评测前：答案目录只允许评测器读取 */
chmod(ans_dir, 0700);
chown(ans_dir, 0, 0);          /* root 所有 */
/* 选手进程降权到普通用户后再运行，天然不可读 */
```

### V-03 输出符号链接被跟随 / V-30 FIFO 阻塞

```c
/* filter 侧统一改为：先 fstat 校验普通文件 + O_NOFOLLOW */
int fd = open(out_path, O_RDONLY | O_NOFOLLOW);
struct stat st;
if (fd < 0 || fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
    fail("invalid output file");
}
FILE *f = fdopen(fd, "r");
```

### V-07 分数文件竞态

```c
/* 不再使用固定 /tmp/_eval.score；改用匿名管道或每评测独立临时目录 */
int p[2]; pipe(p);
/* filter 结果通过 p[1] 回传，评测器从 p[0] 读，全程无共享路径 */
```

---

## 3. 文件系统

### V-04 filter 可被选手替换

```c
/* 评测目录中 filter 只读且属主 root */
chown(filter_copy, 0, 0);
chmod(filter_copy, 0555);
/* 或直接从只读挂载/内存文件系统运行 filter */
```

### V-17 任意文件截断

```c
int fd = open(score_path, O_RDWR | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
```

### V-24 编译产物残留

```c
/* 每个评测点用 mkdtemp 独立目录，评测后整目录删除 */
char tmpl[] = "/tmp/arbiter.XXXXXX";
char *dir = mkdtemp(tmpl);
...
rm_rf(dir);   /* 评测结束 */
```

---

## 4. 命令执行（注入类）

### 通用原则

把所有 `system("... %s ...")` 改为 `execvp` 参数数组，**shell 只用于确实需要管道的场景**，且路径一律加引号。

### V-12 / V-19 / V-22 / V-23 / V-25 / V-33

```c
/* 反例：system 拼接 */
sprintf(cmd, "rm -rf %s;rm -rf %s.o", path, path);
system(cmd);

/* 正例：execvp 直接传参，无 shell 解析 */
char *argv[] = { "rm", "-rf", path, NULL };
posix_spawnp(NULL, "rm", NULL, &attr, argv, environ);
```

需要管道时（如 `find|xargs`）改为 `nftw()`/`fts()` 在进程内遍历删除，不要经过 shell。

编译命令（V-19）：

```c
char *argv[] = { "gcc", "-O2", "-o", out, src, NULL };
```

### V-34 清理误删

```c
/* chdir 前校验：必须位于受控评测根目录内 */
char *real = realpath(home_tmp, NULL);
if (!real || strncmp(real, eval_root, strlen(eval_root)) != 0) {
    _exit(126);
}
chdir(real);
/* 用进程内删除替代 find|xargs|rm -rf */
```

---

## 5. 内存安全

### V-08 / V-08b / V-10 FTP 解析

```c
/* 限制响应长度，所有 strcpy 改 snprintf，并检查返回值 */
if (len >= sizeof(buf)) return -1;
snprintf(buf, sizeof(buf), "%s", line);
/* 空指针 deref：解析前检查字段是否为空 */
```

### V-09 `setAllTask` 无宽度 `%s`

```c
/* 反例 */
sscanf(line, "%s", buf);
/* 正例 */
sscanf(line, "%255s", buf);   /* 宽度 = sizeof(buf)-1 */
```

### V-11 / V-18 `readscorefile` 无界 `strcpy`

```c
/* 反例 */
strcpy(path, line);
/* 正例 */
if (strlen(line) >= sizeof(path)) return -1;
memcpy(path, line, strlen(line) + 1);
```

### V-32 `evalPlayer` 路径拼接溢出

```c
/* 所有 __sprintf_chk/__strcpy_chk 目标 0x400 缓冲改为 snprintf 并检查截断 */
int n = snprintf(buf, sizeof(buf), "%s/%s/day%d/%s", home, "players", day, player);
if (n < 0 || (size_t)n >= sizeof(buf)) {
    report_error("path too long");
    return;
}
```

---

## 6. 资源限制

### V-14 内存硬限制为 INFINITY / V-16 无 CPU/FSIZE/NPROC 限制

```c
/* 统一设置，且硬限制不允许 INFINITY */
struct rlimit rl;
rl.rlim_cur = rl.rlim_max = 256ull << 20; setrlimit(RLIMIT_AS, &rl);
rl.rlim_cur = 10;  rl.rlim_max = 10;      setrlimit(RLIMIT_CPU, &rl);
rl.rlim_cur = rl.rlim_max = 64ull << 20;  setrlimit(RLIMIT_FSIZE, &rl);
rl.rlim_cur = rl.rlim_max = 0;            setrlimit(RLIMIT_CORE, &rl);
rl.rlim_cur = 256; rl.rlim_max = 256;     setrlimit(RLIMIT_NOFILE, &rl);
/* 进程数用 cgroup pids.max 更可靠 */
```

### V-21 编译无超时

```c
/* 编译放入子进程，带超时监控 */
pid_t pid = spawn_gcc(...);
if (wait_timeout(pid, 30) != 0) {
    kill(pid, SIGKILL);
    fail("compile timeout");
}
```

---

## 7. 并发

### V-20 全局状态数据竞争

```c
/* 每个评测线程持有自己的 EvalState，不再写全局变量 */
typedef struct { pid_t pid; int status; struct rusage ru; } EvalState;
EvalState st = {0};
/* 需要共享的汇总数据用 mutex 保护 */
```

---

## 8. 判分器（filter）

直接用 `runtime/safe_filter.c` 替换题包自带 filter，或按其中逻辑修原 filter：

```c
/* V-26：拒绝 NaN */
if (isnan(x) || isinf(x)) { wrong(); }

/* V-27：容差收紧到 1e-6，并改为相对误差 */
if (fabs(out - ans) > 1e-6 * fmax(1.0, fabs(ans))) wrong();

/* V-28：统一用 double，不做 float/整数位模式混用 */
double out, ans;   /* 都用 %lf 读 */

/* V-29：用 64 位整数比较，不做 32 位截断 */
long long out, ans;

/* V-31：读失败必须判错，不要用 -1 初值兜底 */
if (fscanf(f, "%lld", &out) != 1) wrong();

/* V-30：打开前 fstat 校验普通文件（见 V-03 片段） */
```

---

## 9. 网络

### V-13 FTP 明文口令

```c
/* 改用 FTPS（TLS）或 SFTP；无法改协议时至少：口令不落日志、最小权限账号 */
```

---

## 修复优先级

1. **P0（选手单方面可利用）**：V-01、V-02、V-26、V-31、V-03、V-04、V-05、V-07
2. **P1（评测环境被污染时）**：V-12、V-19、V-33、V-32、V-09、V-11、V-18、V-34
3. **P2（质量/可用性/DoS）**：其余（V-14、V-16、V-21、V-24、V-27…）

P0 项必须先修，它们决定了「选手能否直接拿分或提权」。
