/*
 * test_harden.c —— 验证 arbiter_harden.so 的关键拦截
 *
 * 用法：在 LD_PRELOAD 下运行
 *   LD_PRELOAD=./libarbiter_harden.so ./test_harden
 * 预期：所有用例 PASS，退出码 0。
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails = 0;

static void check(const char *name, int cond) {
  printf("%-46s %s\n", name, cond ? "PASS" : "FAIL");
  if (!cond) fails++;
}

int main(void) {
  /* 1. 命令注入被拒绝（V-12/V-19/V-22/V-25/V-33 共性） */
  unlink("/tmp/harden_inj");
  check("system() 拒绝 ; 注入",
        system("cp -rf x; touch /tmp/harden_inj") != 0);
  check("注入命令确实未执行", access("/tmp/harden_inj", F_OK) != 0);

  /* 2. CRLF 注入被拒绝（V-22） */
  {
    const char *cmd = "RETR a\r\nDELE b";
    check("system() 拒绝 CRLF", system(cmd) != 0);
  }

  /* 3. 正常清理命令仍可用（V-34 的 find|xargs 不被误伤） */
  check("system() 允许正常 | 管道",
        system("echo -n ok|cat > /dev/null") == 0);

  /* 4. score 文件禁止符号链接（V-17） */
  {
    int fd;
    unlink("/tmp/harden_target");
    if (open("/tmp/harden_target", O_CREAT | O_WRONLY, 0600) >= 0) {
      unlink("/tmp/_eval.score");
      symlink("/tmp/harden_target", "/tmp/_eval.score");
      errno = 0;
      fd = open("/tmp/_eval.score", O_RDWR | O_CREAT | O_TRUNC, 0600);
      check("open(score) 拒绝符号链接", fd < 0 && errno == ELOOP);
      if (fd >= 0) close(fd);
      unlink("/tmp/_eval.score");
    }
  }

  /* 5. FIFO 输出被拒绝（V-30） */
  {
    FILE *f;
    unlink("/tmp/harden_fifo.out");
    check("mkfifo 创建成功", mkfifo("/tmp/harden_fifo.out", 0600) == 0);
    errno = 0;
    f = fopen("/tmp/harden_fifo.out", "r");
    check("fopen(.out) 拒绝 FIFO 且不阻塞", f == NULL && errno == EINVAL);
    if (f) fclose(f);
    unlink("/tmp/harden_fifo.out");
  }

  /* 6. RLIMIT_AS 硬限制钳制（V-14） */
  {
    struct rlimit in, got;
    in.rlim_cur = 256u * 1024u * 1024u;
    in.rlim_max = RLIM_INFINITY;
    check("setrlimit(RLIMIT_AS) 调用成功", setrlimit(RLIMIT_AS, &in) == 0);
    if (getrlimit(RLIMIT_AS, &got) == 0)
      check("RLIMIT_AS 硬限制不是 INFINITY",
            got.rlim_max != RLIM_INFINITY && got.rlim_max == 256u * 1024u * 1024u);
    else
      check("getrlimit 可用", 0);
  }

  /* 7. CORE 被扣为 0（V-16） */
  {
    struct rlimit got;
    if (getrlimit(RLIMIT_CORE, &got) == 0)
      check("RLIMIT_CORE 为 0", got.rlim_max == 0);
  }

  printf("\n%s\n", fails ? "有失败用例" : "全部通过");
  return fails ? 1 : 0;
}
