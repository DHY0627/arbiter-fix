/*
 * arbiter_harden.c —— Arbiter Local 运行时加固层（LD_PRELOAD）
 *
 * 背景：Arbiter Local 是闭源二进制，无法直接打补丁。本文件通过
 *       LD_PRELOAD 拦截 libc 调用，在「评测器以 root 直接启动（未设 setuid 位）」
 *       的场景下修复下列漏洞：
 *
 *   V-01  setuid/setgid 失败必须中止（仅当真实 uid 仍为 0；普通用户部署放行）
 *   V-03  filter 打开 .out 时禁止跟随符号链接，且必须是普通文件（顺带修 V-30 FIFO）
 *   V-12  命令模板拼接注入（system 元字符过滤，compat 模式）
 *   V-14  RLIMIT_AS 硬限制不得为 INFINITY
 *   V-16  默认关闭 core dump，可选用 CPU/FSIZE 限制
 *   V-17  /tmp/_eval.score 打开时禁止跟随符号链接（O_NOFOLLOW）
 *   V-19  编译模板注入（同 V-12，走 system 检查）
 *   V-22  CRLF 注入（system 参数中的 \r \n 一律拒绝）
 *   V-25  adddir 注入（同上）
 *   V-30  FIFO 阻塞（fopen 只接受普通文件）
 *   V-33  名单玩家名注入（同上）
 *
 * 局限（必须阅读）：
 *   - 若 arbiter_local 带 setuid 位运行，内核会忽略 LD_PRELOAD，本层无效；
 *     这种情况请用 fix/wrapper.sh 以 root 直接启动（先 chmod u-s）。
 *   - V-02/V-04/V-05/V-06/V-07/V-15/V-20/V-21/V-24 需要源码或系统配置修复，
 *     见 fix/patch-notes.md。
 *   - 判分器（filter）是独立二进制，本层管不到，请用 fix/safe_filter.c 替换。
 *
 * 编译：
 *   gcc -shared -fPIC -O2 -Wall -Wextra -o libarbiter_harden.so arbiter_harden.c -ldl
 * 使用：
 *   LD_PRELOAD=./libarbiter_harden.so ./arbiter_local
 * 环境变量：
 *   HARDEN_MODE=compat|strict   默认 compat；strict 额外拒绝 | < > * 等
 *   HARDEN_CPU=秒               （可选）为评估进程设 RLIMIT_CPU
 *   HARDEN_FSIZE=字节           （可选）为评估进程设 RLIMIT_FSIZE
 *   HARDEN_SCORE_PATH           默认 /tmp/_eval.score
 *   HARDEN_OUT_EXT              默认 .out
 *   HARDEN_QUIET=1              关闭启动日志
 */

#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define LOG(fmt, ...)                                                          \
  do {                                                                         \
    if (!quiet) {                                                              \
      char _b[512];                                                            \
      int _n = snprintf(_b, sizeof(_b), "[arbiter_harden] " fmt "\n",          \
                        ##__VA_ARGS__);                                        \
      if (_n > 0) (void)!write(STDERR_FILENO, _b, (size_t)_n);                 \
    }                                                                          \
  } while (0)

static int quiet = 0;
static int strict_mode = 0;
static const char *g_score_path = "/tmp/_eval.score";
static const char *g_out_ext = ".out";

/* ---- 真实函数指针 ---- */
static int (*real_open)(const char *, int, ...);
static int (*real_open64)(const char *, int, ...);
static int (*real_openat)(int, const char *, int, ...);
static FILE *(*real_fopen)(const char *, const char *);
static FILE *(*real_fopen64)(const char *, const char *);
static int (*real_system)(const char *);
static int (*real_setrlimit)(__rlimit_resource_t, const struct rlimit *);
static int (*real_setuid)(uid_t);
static int (*real_setgid)(gid_t);
static int (*real_seteuid)(uid_t);
static int (*real_setegid)(gid_t);

static void resolve(void) {
  if (!real_open) real_open = dlsym(RTLD_NEXT, "open");
  if (!real_open64) real_open64 = dlsym(RTLD_NEXT, "open64");
  if (!real_openat) real_openat = dlsym(RTLD_NEXT, "openat");
  if (!real_fopen) real_fopen = dlsym(RTLD_NEXT, "fopen");
  if (!real_fopen64) real_fopen64 = dlsym(RTLD_NEXT, "fopen64");
  if (!real_system) real_system = dlsym(RTLD_NEXT, "system");
  if (!real_setrlimit) real_setrlimit = dlsym(RTLD_NEXT, "setrlimit");
  if (!real_setuid) real_setuid = dlsym(RTLD_NEXT, "setuid");
  if (!real_setgid) real_setgid = dlsym(RTLD_NEXT, "setgid");
  if (!real_seteuid) real_seteuid = dlsym(RTLD_NEXT, "seteuid");
  if (!real_setegid) real_setegid = dlsym(RTLD_NEXT, "setegid");
}

/* ---------- 工具函数 ---------- */

static int is_score_path(const char *path) {
  return path && strcmp(path, g_score_path) == 0;
}

static int is_output_path(const char *path) {
  size_t n, m;
  if (!path) return 0;
  n = strlen(path);
  m = strlen(g_out_ext);
  return n > m && strcmp(path + n - m, g_out_ext) == 0;
}

/* 判断 shell 命令是否含注入元字符。返回 1=危险。 */
static int shell_meta(const char *cmd) {
  const char *p;
  if (!cmd) return 0;
  for (p = cmd; *p; p++) {
    switch (*p) {
    case '\n':
    case '\r':
      return 1; /* V-22 CRLF */
    case '`':
    case '$':
      return 1; /* 命令替换 */
    case ';':
      return 1; /* V-12/V-33 命令分隔 */
    case '&':
      if (p[1] == '&') return 1;
      break;
    default:
      break;
    }
    if (strict_mode) {
      if (*p == '|' || *p == '<' || *p == '>') return 1;
    }
  }
  /* ${VAR} 变体 */
  if (strstr(cmd, "${")) return 1;
  return 0;
}

/* ---------- 构造函数 ---------- */

__attribute__((constructor)) static void harden_init(void) {
  struct rlimit rl;
  const char *e;

  resolve();
  quiet = getenv("HARDEN_QUIET") ? 1 : 0;

  e = getenv("HARDEN_MODE");
  strict_mode = e && strcmp(e, "strict") == 0;
  e = getenv("HARDEN_SCORE_PATH");
  if (e) g_score_path = e;
  e = getenv("HARDEN_OUT_EXT");
  if (e) g_out_ext = e;

  /* V-16：默认禁 core dump */
  rl.rlim_cur = rl.rlim_max = 0;
  if (real_setrlimit) real_setrlimit(RLIMIT_CORE, &rl);

  /* V-21：可选 CPU 限制（编译、选手程序都继承） */
  e = getenv("HARDEN_CPU");
  if (e && real_setrlimit) {
    rl.rlim_cur = (rlim_t)atol(e);
    rl.rlim_max = rl.rlim_cur + 1;
    real_setrlimit(RLIMIT_CPU, &rl);
  }

  /* V-16：可选输出大小限制 */
  e = getenv("HARDEN_FSIZE");
  if (e && real_setrlimit) {
    rl.rlim_cur = rl.rlim_max = (rlim_t)atoll(e);
    real_setrlimit(RLIMIT_FSIZE, &rl);
  }

  LOG("active pid=%d mode=%s score=%s", (int)getpid(),
      strict_mode ? "strict" : "compat", g_score_path);
}

/* ---------- V-01：降权失败必须中止 ----------
 *
 * 部署前提：评测机可能以 root 运行，也可能以普通用户运行（官方 NOI Linux
 * 的启动方式）。只有「真实 uid 仍为 0」时，降权失败才意味着选手进程能
 * setuid(0) 恢复 root / 或仍以 root 身份运行，此时必须中止。
 *
 * 非 root 运行时原版 setuid(60000) 本来就会 EPERM，原程序忽略后继续以当前
 * 身份评测 —— 这是既有的同 uid 越权问题（V-01 部署前提），加固库不能把它
 * 变成硬失败（否则整台评测机对所有选手都返回 126）。该场景由源码修复层
 * 处理（普通用户部署时保持自身身份）。
 */
static void fatal_drop(const char *fn, int rc) {
  LOG("FATAL: %s failed (rc=%d, errno=%d:%s) —— 拒绝在未降权状态下继续评测",
      fn, rc, errno, strerror(errno));
  _exit(126);
}

/* 真实 uid 仍为 0：失败后仍可能拿到/保留 root 特权 */
static int still_root(void) { return getuid() == 0; }

int setuid(uid_t u) {
  int rc;
  resolve();
  rc = real_setuid(u);
  if (rc != 0 && still_root()) fatal_drop("setuid", rc);
  return rc;
}

int setgid(gid_t g) {
  int rc;
  resolve();
  rc = real_setgid(g);
  if (rc != 0 && still_root()) fatal_drop("setgid", rc);
  return rc;
}

int seteuid(uid_t u) {
  int rc;
  resolve();
  rc = real_seteuid(u);
  if (rc != 0 && still_root()) fatal_drop("seteuid", rc);
  return rc;
}

int setegid(gid_t g) {
  int rc;
  resolve();
  rc = real_setegid(g);
  if (rc != 0 && still_root()) fatal_drop("setegid", rc);
  return rc;
}

/* ---------- V-14 / V-16：资源限制 ---------- */

int setrlimit(__rlimit_resource_t res, const struct rlimit *rl) {
  struct rlimit c;
  resolve();
  c = *rl;
  if (res == RLIMIT_AS && c.rlim_max == RLIM_INFINITY) {
    /* V-14：硬限制设为 INFINITY 等于没限制，改为不超过软限制 */
    LOG("WARN: RLIMIT_AS hard=INFINITY，已钳制为 soft=%llu",
        (unsigned long long)c.rlim_cur);
    c.rlim_max = c.rlim_cur;
  }
  if (res == RLIMIT_CORE) {
    c.rlim_cur = c.rlim_max = 0; /* V-16 */
  }
  {
    int rc = real_setrlimit(res, &c);
    /* 普通用户部署时无法把硬限制抬到系统值以上：退化为只压低软限制 */
    if (rc != 0 && res == RLIMIT_AS) {
      struct rlimit cur;
      if (getrlimit(RLIMIT_AS, &cur) == 0) {
        struct rlimit nr = c;
        if (cur.rlim_max != RLIM_INFINITY && nr.rlim_max > cur.rlim_max)
          nr.rlim_max = cur.rlim_max;
        if (nr.rlim_cur > nr.rlim_max) nr.rlim_cur = nr.rlim_max;
        rc = real_setrlimit(res, &nr);
      }
    }
    return rc;
  }
}

/* ---------- V-17：score 文件禁止跟随符号链接 ---------- */

int open(const char *path, int flags, ...) {
  mode_t mode = 0;
  va_list ap;
  if (flags & (O_CREAT | O_TMPFILE)) {
    va_start(ap, flags);
    mode = (mode_t)va_arg(ap, int);
    va_end(ap);
  }
  resolve();
  if (is_score_path(path)) {
    flags |= O_NOFOLLOW | O_CLOEXEC;
  }
  return real_open(path, flags, mode);
}

int open64(const char *path, int flags, ...) {
  mode_t mode = 0;
  va_list ap;
  if (flags & (O_CREAT | O_TMPFILE)) {
    va_start(ap, flags);
    mode = (mode_t)va_arg(ap, int);
    va_end(ap);
  }
  resolve();
  if (is_score_path(path)) {
    flags |= O_NOFOLLOW | O_CLOEXEC;
  }
  return real_open64(path, flags, mode);
}

int openat(int dirfd, const char *path, int flags, ...) {
  mode_t mode = 0;
  va_list ap;
  if (flags & (O_CREAT | O_TMPFILE)) {
    va_start(ap, flags);
    mode = (mode_t)va_arg(ap, int);
    va_end(ap);
  }
  resolve();
  if (is_score_path(path)) {
    flags |= O_NOFOLLOW | O_CLOEXEC;
  }
  return real_openat(dirfd, path, flags, mode);
}

/* ---------- V-03 / V-30：只接受普通文件 ---------- */

static int open_regular(const char *path) {
  int fd;
  struct stat st;
  if (!path) {
    errno = EINVAL;
    return -1;
  }
  /* 先 lstat 判断类型，再打开：否则对 FIFO 直接 open 会阻塞 */
  if (lstat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
    errno = EINVAL;
    LOG("WARN: 拒绝打开非普通文件（FIFO/符号链接/设备）: %s", path);
    return -1;
  }
  fd = real_open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC, 0);
  if (fd < 0) return -1;
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
    close(fd);
    errno = EINVAL;
    LOG("WARN: 拒绝打开非普通文件（FIFO/符号链接/设备）: %s", path);
    return -1;
  }
  return fd;
}

FILE *fopen(const char *path, const char *mode) {
  resolve();
  if (is_output_path(path) && mode && mode[0] == 'r') {
    int fd = open_regular(path);
    if (fd < 0) return NULL;
    return fdopen(fd, mode);
  }
  return real_fopen(path, mode);
}

FILE *fopen64(const char *path, const char *mode) {
  resolve();
  if (is_output_path(path) && mode && mode[0] == 'r') {
    int fd = open_regular(path);
    if (fd < 0) return NULL;
    return fdopen(fd, mode);
  }
  return real_fopen64(path, mode);
}

/* ---------- V-12 / V-19 / V-22 / V-25 / V-33：命令注入 ---------- */

int system(const char *cmd) {
  resolve();
  if (cmd && shell_meta(cmd)) {
    LOG("DENY: system() 命令含 shell 元字符，已拒绝执行：%.120s", cmd);
    errno = EPERM;
    return -1;
  }
  return real_system(cmd);
}
