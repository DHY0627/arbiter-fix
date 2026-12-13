// secutil.cpp —— 安全工具函数实现（纯 POSIX，无 Qt）
#include "secutil.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <limits.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>

int exec_cmd(char* const argv[], int* exit_code)
{
    if (!argv || !argv[0]) return -1;

    pid_t pid = fork();
    if (pid < 0) return -1;

    if (pid == 0) {
        // 子进程：独立进程组，便于父进程整组回收
        setpgid(0, 0);
        execvp(argv[0], argv);
        _exit(127);
    }

    setpgid(pid, pid);   // 父进程侧也设置，避免竞态

    int st = 0;
    while (waitpid(pid, &st, 0) < 0) {
        if (errno == EINTR) continue;
        return -1;
    }
    if (exit_code) *exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    return 0;
}

bool safe_path_component(const char* name, size_t maxlen)
{
    if (!name || !*name) return false;
    size_t n = strlen(name);
    if (n == 0 || n >= maxlen) return false;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) return false;
    for (const char* p = name; *p; ++p) {
        unsigned char c = (unsigned char)*p;
        if (c == '/' || c == '\\' || c < 0x20 || c == 0x7f) return false;
    }
    return true;
}

bool path_within(const char* path, const char* root)
{
    if (!path || !root) return false;
    char rp[PATH_MAX], rr[PATH_MAX];
    if (!realpath(path, rp) || !realpath(root, rr)) return false;

    size_t rl = strlen(rr);
    if (rl == 0) return false;
    // root 为 "/" 时任何绝对路径都在其下
    if (rl == 1 && rr[0] == '/') return rp[0] == '/';
    if (strncmp(rp, rr, rl) != 0) return false;
    // 前缀必须到路径分隔符边界，防 /tmp/home2 vs /tmp/home
    return rp[rl] == '\0' || rp[rl] == '/';
}

static bool lstat_regular(const char* path, struct stat* out)
{
    if (!path) return false;
    struct stat st{};
    if (lstat(path, &st) != 0) return false;
    if (!S_ISREG(st.st_mode)) return false;
    if (out) *out = st;
    return true;
}

int open_regular_ro(const char* path)
{
    struct stat st{};
    if (!lstat_regular(path, &st)) return -1;
    // O_NOFOLLOW：即使检查后文件被替换，也不会跟随符号链接
    return open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
}

bool is_regular_file(const char* path)
{
    return lstat_regular(path, nullptr);
}

bool copy_file(const char* src, const char* dst)
{
    int in = open_regular_ro(src);
    if (in < 0) return false;

    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (out < 0) {
        close(in);
        return false;
    }

    char buf[65536];
    bool ok = true;
    for (;;) {
        ssize_t n = read(in, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            ok = false;
            break;
        }
        if (n == 0) break;
        ssize_t off = 0;
        while (off < n) {
            ssize_t w = write(out, buf + off, (size_t)(n - off));
            if (w < 0) {
                if (errno == EINTR) continue;
                ok = false;
                break;
            }
            off += w;
        }
        if (!ok) break;
    }

    close(in);
    if (close(out) != 0) ok = false;
    if (!ok) unlink(dst);
    return ok;
}

int make_private_file(char* path, size_t pathsz, int* fd)
{
    if (!path || pathsz < 16 || !fd) return -1;

    // 优先放在 TMPDIR，否则 /tmp；目录必须是可用的
    const char* dir = getenv("TMPDIR");
    if (!dir || !*dir) dir = "/tmp";

    char tmpl[PATH_MAX];
    int n = snprintf(tmpl, sizeof(tmpl), "%s/arbiter_score.XXXXXX", dir);
    if (n <= 0 || (size_t)n >= sizeof(tmpl)) return -1;

    int f = mkstemp(tmpl);
    if (f < 0) return -1;

    // mkstemp 已保证唯一且权限 0600；路径长度检查后回填
    if (strlen(tmpl) >= pathsz) {
        close(f);
        unlink(tmpl);
        return -1;
    }
    snprintf(path, pathsz, "%s", tmpl);
    *fd = f;
    return 0;
}
