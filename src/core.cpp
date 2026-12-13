// core.cpp —— 评测核心（安全加固版）
//
// 与还原版的差异（逐条对应漏洞修复）：
//   V-19/V-23/V-25 命令注入 : system() → execvp()（argv 形式）
//   V-01 降权失败静默      : setgid/setuid 检查返回值，失败 _exit(126)
//   V-01 降权顺序          : 先 setgid(+setgroups) 再 setuid
//   V-01 部署自适应        : euid==0 才切 uid:gid；普通用户运行保持自身身份
//                            （原版 UID 60000/GID 2000，可用 ARBITER_RUN_UID/GID 覆盖）
//   V-14 rlimit 硬限制     : rlim_max = rlim_cur，子进程无法提回
//   V-16 资源限制          : 追加 CPU/CORE/FSIZE/NOFILE/NPROC
//   V-17/V-20 全局 score   : 每次评测 mkstemp 私有文件 + O_NOFOLLOW
//   V-18 score 消息溢出    : strcpy(path,line) → snprintf 有界回填
//   V-03/V-30 输出文件     : 普通文件校验 + O_NOFOLLOW
//   V-31 filter 失败/读失败: 一律判 0 分
//
// 仍然保留的命名与注释（GenCompCmd/CompileSrc/runUnderCtrl/...）用于与
// 原版地址对照，方便审计。

#include "core.h"
#include "secutil.h"

#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <unistd.h>
#include <fcntl.h>
#include <grp.h>
#include <sys/stat.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <sys/types.h>

// ---------------------------------------------------------------------------
// 全局状态（对应 .bss 中的 _ZL14userprogrampid 等）
// ---------------------------------------------------------------------------
static pid_t userprogrampid = 0;

// 原程序 .bss 中的 _ZL10exitstatus（callfilter 返回值，仅记录不判断）
static int g_exitstatus = 0;

static volatile sig_atomic_t g_alarm = 0;

// 降权目标：与原版一致（uid 60000 / gid 2000）
static constexpr uid_t kRunUid = 60000;
static constexpr gid_t kRunGid = 2000;

// 部署事实：评测机可能以 root 运行，也可能以普通用户运行。
// 普通用户运行时没有 CAP_SETUID，无法切换身份，此时选手进程只能继承
// 评测机身份（部署方应把评测机本身跑在专用低权限用户下）。
// 两个环境变量允许 root 部署时覆盖降权目标。
static uid_t run_uid()
{
    const char* s = getenv("ARBITER_RUN_UID");
    if (s && *s) {
        char* end = nullptr;
        unsigned long v = strtoul(s, &end, 10);
        if (end && *end == '\0' && v < 4294967295UL)
            return static_cast<uid_t>(v);
    }
    return kRunUid;
}

static gid_t run_gid()
{
    const char* s = getenv("ARBITER_RUN_GID");
    if (s && *s) {
        char* end = nullptr;
        unsigned long v = strtoul(s, &end, 10);
        if (end && *end == '\0' && v < 4294967295UL)
            return static_cast<gid_t>(v);
    }
    return kRunGid;
}

static void sig_alarm(int) { g_alarm = 1; }
void sig_child(int) { /* 原程序: 空实现，仅用于打断 wait */ }

// 0x74750
void set_ticker(int seconds)
{
    alarm(seconds > 0 ? (unsigned)seconds : 0);
}

// 0x745c0
void sig_evaluate(int)
{
    g_alarm = 1;
}

// ---------------------------------------------------------------------------
// GenCompCmd  (0x74600)
// 生成人类可读的命令文本，仅用于日志/界面显示；执行走 execvp。
// ---------------------------------------------------------------------------
int GenCompCmd(char* out, const char* src, const char* exe,
               const char* tmpl, size_t outsz)
{
    if (!out || outsz == 0 || !src || !exe || !tmpl)
        return 0;

    char fmt[256];
    if (strlen(tmpl) >= sizeof(fmt))
        return 0;
    snprintf(fmt, sizeof(fmt), "%s", tmpl);

    // 把 %i / %o 占位符统一改成 %s
    for (char* p = fmt; *p; ++p) {
        if (p[0] == '%' && (p[1] == 'i' || p[1] == 'o')) p[1] = 's';
    }

    int n = snprintf(out, outsz, fmt, exe, src);
    return (n > 0 && (size_t)n < outsz) ? 1 : 0;
}

// ---------------------------------------------------------------------------
// CompileSrc  (0x74f60)
// 以 argv 形式执行编译命令（execvp，不经过 shell），然后检查产物存在且为普通文件。
// ---------------------------------------------------------------------------
int CompileSrc(const char* src, char* const cmd_argv[])
{
    if (!src || !cmd_argv || !cmd_argv[0])
        return CORE_COMPILE_FAIL;

    sync();
    fflush(nullptr);

    int exit_code = -1;
    if (exec_cmd(cmd_argv, &exit_code) != 0 || exit_code != 0) {
        sync();
        fflush(nullptr);
        return CORE_COMPILE_FAIL;
    }

    sync();
    fflush(nullptr);

    // 原版用 fopen(src,"rb") 判断产物；这里同时要求它是普通文件（非 FIFO/链接）
    if (!is_regular_file(src))
        return CORE_COMPILE_FAIL;
    return CORE_COMPILE_OK;
}

// ---------------------------------------------------------------------------
// runUnderCtrl  (0x74a20)
// 子进程：独立进程组 → 不可提权 → 重定向 stdio → rlimit → 降权 → exec
// 父进程：alarm 超时 → wait4 取 rusage → 超时 kill 整组
// ---------------------------------------------------------------------------
static void apply_child_limits(float timelimit, int memlimit)
{
    // 内存：硬限制与软限制一致（V-14）。
    // 普通用户部署时不能把硬限制抬到超过系统值，故先取 min(请求, 当前硬限制)；
    // 若仍失败（例如容器内限制更严），退化为只压低软限制。
    if (memlimit > 0) {
        struct rlimit nr{};
        rlim_t want = static_cast<rlim_t>(memlimit) << 20;
        struct rlimit cur{};
        if (getrlimit(RLIMIT_AS, &cur) == 0 &&
            cur.rlim_max != RLIM_INFINITY && want > cur.rlim_max)
            want = cur.rlim_max;
        nr.rlim_cur = nr.rlim_max = want;
        if (setrlimit(RLIMIT_AS, &nr) != 0) {
            nr.rlim_cur = want;
            nr.rlim_max = cur.rlim_max;
            setrlimit(RLIMIT_AS, &nr);
        }
    }

    // CPU：软/硬都设为上限 + 1s，防止绕过（V-16）
    {
        struct rlimit cpu{};
        rlim_t sec = static_cast<rlim_t>(std::ceil(timelimit > 0 ? timelimit : 1.0f)) + 1;
        cpu.rlim_cur = cpu.rlim_max = sec;
        setrlimit(RLIMIT_CPU, &cpu);
    }

    // 核心转储、单文件大小、打开文件数、进程数（V-16）
    struct rlimit core{0, 0};
    setrlimit(RLIMIT_CORE, &core);

    struct rlimit fsize{};
    fsize.rlim_cur = fsize.rlim_max = static_cast<rlim_t>(64) << 20;
    setrlimit(RLIMIT_FSIZE, &fsize);

    struct rlimit nofile{};
    nofile.rlim_cur = nofile.rlim_max = 64;
    setrlimit(RLIMIT_NOFILE, &nofile);

    struct rlimit nproc{};
    nproc.rlim_cur = nproc.rlim_max = 64;
    setrlimit(RLIMIT_NPROC, &nproc);
}

int runUnderCtrl(const char* prog, float timelimit, int memlimit,
                 float* used, char* status, int* exitcode)
{
    if (!prog || !status)
        return CORE_SYSERR;

    sync();

    struct sigaction sa{};
    sa.sa_handler = sig_child;
    sa.sa_flags = SA_RESTART;
    sigaction(SIGCHLD, &sa, nullptr);

    pid_t pid = fork();
    userprogrampid = pid;

    if (pid < 0) {
        snprintf(status, 128, "Client of evaluate system error.");
        if (used) *used = 0;
        if (exitcode) *exitcode = 0;
        return CORE_SYSERR;
    }

    if (pid == 0) {
        // ---------------- 子进程 ----------------
        setpgid(0, 0);                       // 独立进程组：超时整组回收

        // 禁止提权（配合降权，防止通过 setuid 文件提权）
        prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);

        alarm(0);
        close(0); (void)open("/dev/null", O_RDONLY);
        close(1); (void)open("/dev/null", O_WRONLY);
        close(2); (void)open("/dev/null", O_WRONLY);

        apply_child_limits(timelimit, memlimit);

        // 降权：先组权（含补充组清空），再用户权；任何一步失败立即退出。
        // 原版由 setuid(60000) 先执行，失败后 setgid/seteuid 也必然失败，
        // 但返回值全部被忽略，进程会带 root 权限继续跑（V-01 根因）。
        //
        // 部署自适应：评测机以 root 启动时才需要（也才能）切换身份；
        // 以普通用户运行时没有 CAP_SETUID，强行 setuid 只会失败，
        // 此时保持自身身份继续（选手与评测机同用户，需部署方隔离）。
        if (geteuid() == 0) {
            if (setgid(run_gid()) != 0) _exit(126);
            if (setgroups(0, nullptr) != 0) _exit(126);
            if (setuid(run_uid()) != 0) _exit(126);
            if (setuid(0) == 0) _exit(126);  // 确认已无法回到 root
        }

        char* const argv[] = { const_cast<char*>(prog), nullptr };
        execv(prog, argv);
        _exit(127);
    }

    // ---------------- 父进程 ----------------
    setpgid(pid, pid);

    struct sigaction sa2{};
    sa2.sa_handler = sig_alarm;
    sa2.sa_flags = 0;            // 不设 SA_RESTART，让 wait4 被 EINTR 打断
    sigaction(SIGALRM, &sa2, nullptr);

    g_alarm = 0;
    alarm(static_cast<unsigned>(std::ceil(timelimit > 0 ? timelimit : 1.0f)) + 1);

    int st = 0;
    struct rusage ru{};
    for (;;) {
        pid_t r = wait4(pid, &st, 0, &ru);
        if (r == pid) break;

        if (r < 0 && errno == EINTR) {
            if (g_alarm) {
                kill(-pid, SIGKILL);         // 整组回收（防止选手 fork 子进程逃逸）
                wait4(pid, &st, 0, &ru);
                alarm(0);
                if (used) {
                    *used = static_cast<float>(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) +
                            static_cast<float>(ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1e6f;
                }
                snprintf(status, 128, "Time out.");
                if (exitcode) *exitcode = 0;
                return CORE_TIMEOUT;
            }
            continue;
        }

        alarm(0);
        snprintf(status, 128, "Client of evaluate system error.");
        if (used) *used = 0;
        if (exitcode) *exitcode = 0;
        return CORE_SYSERR;
    }

    alarm(0);

    float t = static_cast<float>(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) +
              static_cast<float>(ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1e6f;
    if (used) *used = t;
    if (exitcode) *exitcode = WIFEXITED(st) ? WEXITSTATUS(st) : -1;

    if (t > timelimit) {
        snprintf(status, 128, "Time out.");
        return CORE_TIMEOUT;
    }

    // 段错误视为内存超限（与原版一致）
    if (WIFSIGNALED(st) && WTERMSIG(st) == SIGSEGV) {
        snprintf(status, 128, "Exceeding memory limit.");
        return CORE_MLE;
    }

    status[0] = '\0';
    return CORE_OK;
}

// ---------------------------------------------------------------------------
// callfilter  (0x75140)
// 把 filter 的 stdout 重定向到本次评测私有的 score 文件。
// 同时通过环境变量 ARBITER_SCORE_PATH 告知 filter 该路径（安全版 filter 使用）。
// ---------------------------------------------------------------------------
int callfilter(char* const argv[], const char* score_path)
{
    if (!argv || !argv[0] || !score_path)
        return -1;

    sync();

    // 先确认目标不是符号链接（V-17）；mkstemp 创建的文件本身是普通文件
    if (!is_regular_file(score_path))
        return -1;

    int fd = open(score_path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0)
        return -1;

    int saved = dup(1);
    if (saved < 0) {
        close(fd);
        return -1;
    }

    setenv("ARBITER_SCORE_PATH", score_path, 1);   // 供 filter 读取

    if (dup2(fd, 1) < 0) {
        close(fd);
        close(saved);
        return -1;
    }
    close(fd);

    int exit_code = -1;
    int r = exec_cmd(argv, &exit_code);

    // 恢复 stdout
    dup2(saved, 1);
    close(saved);

    g_exitstatus = exit_code;
    if (r != 0) return -1;
    return exit_code;
}

// ---------------------------------------------------------------------------
// readscorefile  (0x74fd0)
// 第一行为判分消息，第二行为分数；消息有界回填，不再溢出调用者缓冲（V-18）。
// ---------------------------------------------------------------------------
int readscorefile(const char* path, char* msg, size_t msgsz, int* score)
{
    if (!path || !msg || msgsz == 0 || !score)
        return -1;

    msg[0] = '\0';
    int s = 100;

    FILE* f = fopen(path, "r");
    if (!f) return -1;

    char* line = nullptr;
    size_t cap = 0;
    ssize_t n = getline(&line, &cap, f);
    if (n < 0) {
        fclose(f);
        free(line);
        return -1;
    }

    // 去掉换行
    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = '\0';
    snprintf(msg, msgsz, "%s", line);   // 有界回填（V-18）

    if (fscanf(f, "%d", &s) != 1) {
        fclose(f);
        free(line);
        return -1;
    }
    fclose(f);
    free(line);

    *score = s;
    return 0;
}

// ---------------------------------------------------------------------------
// sampletest  (0x751d0)
// 单样例：复制输入 → 运行 → filter → 读分。全程无 shell。
// ---------------------------------------------------------------------------
static int score_from_file(const char* path, int* score)
{
    char msg[512];
    if (readscorefile(path, msg, sizeof(msg), score) < 0) {
        *score = 0;
        return -1;
    }
    // 非法分数钳制到 [0,100]
    if (*score < 0) *score = 0;
    if (*score > 100) *score = 100;
    return 0;
}

int sampletest(CTaskInfoC* t, int idx, int* score, float* used, char* status)
{
    if (!t || !score || !used || !status)
        return CORE_SYSERR;

    *score = 0;
    *used = 0.0f;
    status[0] = '\0';

    // 字段长度与字符校验：拒绝路径分隔符/控制字符/超长（V-33 供应链）
    if (t->home.size() >= 1024 || t->taskname.size() >= 128 || t->plugname.size() >= 128)
        return CORE_SYSERR;
    if (!safe_path_component(t->taskname.c_str(), 128) ||
        !safe_path_component(t->plugname.c_str(), 128))
        return CORE_SYSERR;

    char in_src[2048], in_dst[2048], ans[2048];
    char prog[1024], in_arg[1024], out_arg[1024];

    snprintf(in_src, sizeof(in_src), "%s/evaldata/%s%d.in", t->home.c_str(), t->taskname.c_str(), idx);
    snprintf(in_dst, sizeof(in_dst), "./%s.in", t->taskname.c_str());
    snprintf(ans, sizeof(ans), "%s/evaldata/%s%d.ans", t->home.c_str(), t->taskname.c_str(), idx);
    snprintf(prog, sizeof(prog), "./%s", t->taskname.c_str());
    snprintf(in_arg, sizeof(in_arg), "./%s.in", t->taskname.c_str());
    snprintf(out_arg, sizeof(out_arg), "./%s.out", t->taskname.c_str());

    // 1) 进程内复制输入文件（替代 "cp -f %s/..."）
    if (!copy_file(in_src, in_dst)) {
        snprintf(status, 128, "Input file missing.");
        return CORE_SYSERR;
    }
    (void)chmod(in_dst, 0444);

    // 2) 运行选手程序
    int exitcode = 0;
    int rc = runUnderCtrl(prog, t->timelimit, t->memlimit, used, status, &exitcode);
    if (rc != CORE_OK)
        return rc;

    // 3) 本次评测私有的 score 文件（mkstemp，O_NOFOLLOW）
    char score_path[512];
    int sfd = -1;
    if (make_private_file(score_path, sizeof(score_path), &sfd) != 0) {
        snprintf(status, 128, "Cannot create score file.");
        return CORE_SYSERR;
    }
    close(sfd);

    // 4) 调用 filter（argv 形式）
    char plug_path[1024];
    snprintf(plug_path, sizeof(plug_path), "./%s", t->plugname.c_str());

    char* argv[5];
    argv[0] = plug_path;
    argv[1] = in_arg;
    argv[2] = out_arg;
    argv[3] = ans;
    argv[4] = nullptr;

    int frc = callfilter(argv, score_path);

    // 5) 读分；filter 异常或文件不可读一律 0 分（V-31）
    if (frc != 0) {
        *score = 0;
        unlink(score_path);
        snprintf(status, 128, "Filter failed.");
        return CORE_OK;
    }
    if (score_from_file(score_path, score) < 0) {
        unlink(score_path);
        snprintf(status, 128, "Cannot read score.");
        return CORE_OK;
    }
    unlink(score_path);
    return CORE_OK;
}

// ---------------------------------------------------------------------------
// TaskTest  (0x75850)
// 复制 filter 到工作目录，逐样例评测。
// ---------------------------------------------------------------------------
int TaskTest(CTaskInfoC* t, FILE* log, int* total)
{
    if (!t) return -1;

    if (t->home.size() >= 1024 || t->taskname.size() >= 128 || t->plugname.size() >= 128)
        return -1;
    if (!safe_path_component(t->taskname.c_str(), 128) ||
        !safe_path_component(t->plugname.c_str(), 128))
        return -1;

    // 进程内复制 filter（替代 "cp -f %s/%s/%s ./%s"）
    char filter_src[2048], filter_dst[1024];
    snprintf(filter_src, sizeof(filter_src), "%s/%s/%s", t->home.c_str(),
             t->taskname.c_str(), t->plugname.c_str());
    snprintf(filter_dst, sizeof(filter_dst), "./%s", t->plugname.c_str());
    if (!copy_file(filter_src, filter_dst))
        return -1;
    (void)chmod(filter_dst, 0555);

    int sum = 0;
    for (int i = 1; i <= t->samplenum; ++i) {
        int   sc = 0;
        float used = 0.0f;
        char  st[128] = {0};

        sampletest(t, i, &sc, &used, st);

        if (log) fprintf(log, "%d %d %.3f %s\n", i, sc, used, st);
        sum += sc;
    }

    if (total) *total = sum;
    return sum;
}
