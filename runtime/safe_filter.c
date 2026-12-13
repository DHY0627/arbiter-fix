/*
 * safe_filter.c —— 安全判分器参考实现（替换 Arbiter 的 filter）
 *
 * 原 filter 是每个题包自带的独立判分二进制，存在：
 *   V-26  NaN 判对（comisd + jbe 对 NaN 恒成立）
 *   V-27  eps 固定 0.1 过宽
 *   V-28  %f 写 4 字节却按 8 字节整数读，eps 失效
 *   V-29  %d 32 位截断，ans+2^32 等价
 *   V-30  fopen 不校验普通文件，FIFO 阻塞
 *   V-31  读入变量初值 -1，空输出可撞答案
 *   V-03  跟随符号链接读取 .out
 *
 * 本实现用「严格解析 + 完整消费 + 类型安全比较」替代上述逻辑。
 *
 * 接口（与 filter 一致）：
 *   safe_filter <input_file> <output_file> <answer_file>
 *   - 输入文件：仅为兼容参数位，可不读
 *   - 输出文件：选手程序 stdout（<task>.out）
 *   - 答案文件：标准答案（<task>.ans）
 * 行为：
 *   - 判定正确：打印 "Right output!!!"，写 score 10，退出码 0
 *   - 判定错误：打印 "Wrong answer"，写 score 0，退出码 1
 *   - score 文件默认 /tmp/_eval.score，格式 "<消息> / <分数>\n"（与原实现一致）
 * 环境变量：
 *   SAFE_EPS        浮点相对误差上限，默认 1e-6（绝对误差同时受 1e-9 保护）
 *   SAFE_SCORE      score 文件路径，默认 /tmp/_eval.score
 *   SAFE_DEBUG=1    打印解析细节到 stderr
 *
 * 编译：gcc -O2 -Wall -Wextra -o safe_filter safe_filter.c
 */

#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_TEXT (16 * 1024 * 1024) /* 16 MiB，防止超大文件拖垮评测 */
#define MAX_LEN 4096

static int debug = 0;
static double g_eps = 1e-6;
static const char *g_score = "/tmp/_eval.score";

/* 打开一个必须是普通文件、且不跟随符号链接的文件，读入文本。
 * 返回 0 成功；-1 失败。调用方负责 free。 */
static int read_regular(const char *path, char **out, size_t *len) {
  int fd;
  struct stat st;
  char *buf;
  size_t cap, n = 0;

  if (!path) return -1;
  /* V-30：FIFO/设备会让 open/read 阻塞或产生不可控行为，先 stat */
  if (stat(path, &st) != 0) return -1;
  if (!S_ISREG(st.st_mode)) {
    if (debug) fprintf(stderr, "[safe_filter] 非普通文件: %s\n", path);
    return -1;
  }
  if (st.st_size < 0 || st.st_size > MAX_TEXT) return -1;

  /* V-03：O_NOFOLLOW，防止选手把 out 换成指向答案的符号链接 */
  fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0) return -1;

  cap = (size_t)st.st_size + 1;
  buf = malloc(cap);
  if (!buf) {
    close(fd);
    return -1;
  }
  for (;;) {
    ssize_t r;
    if (n == cap - 1) {
      /* 缓冲已满：再探一次，文件确实到 EOF 才算正常 */
      char probe;
      r = read(fd, &probe, 1);
      if (r > 0) {
        free(buf);
        close(fd);
        return -1; /* 实际大小超预期，拒绝 */
      }
      if (r < 0 && errno == EINTR) continue;
      break;
    }
    r = read(fd, buf + n, cap - 1 - n);
    if (r < 0) {
      if (errno == EINTR) continue;
      free(buf);
      close(fd);
      return -1;
    }
    if (r == 0) break;
    n += (size_t)r;
  }
  close(fd);
  buf[n] = '\0';
  *out = buf;
  *len = n;
  return 0;
}

/* 去除首尾空白 */
static char *trim(char *s) {
  char *e;
  while (*s && isspace((unsigned char)*s)) s++;
  e = s + strlen(s);
  while (e > s && isspace((unsigned char)e[-1])) *--e = '\0';
  return s;
}

/* 严格整数解析：整串必须恰好是一个十进制整数（可带 +-）。
 * 返回 0 成功并写 *v。 */
static int parse_ll(const char *s, long long *v) {
  char *end;
  long long x;
  if (!s || !*s) return -1;
  errno = 0;
  x = strtoll(s, &end, 10);
  if (errno == ERANGE || end == s) return -1;
  while (*end && isspace((unsigned char)*end)) end++;
  if (*end != '\0') return -1;
  *v = x;
  return 0;
}

/* 严格浮点解析：整串恰为一个有限浮点数。
 * 拒绝 nan/inf/溢出（V-26）。 */
static int parse_double_strict(const char *s, double *v) {
  char *end;
  double x;
  if (!s || !*s) return -1;
  errno = 0;
  x = strtod(s, &end);
  if (end == s || errno == ERANGE) return -1;
  while (*end && isspace((unsigned char)*end)) end++;
  if (*end != '\0') return -1;
  if (isnan(x) || isinf(x)) return -1; /* V-26 */
  *v = x;
  return 0;
}

/* 判断字符串是否是浮点形式（含 . 或 e/E） */
static int looks_float(const char *s) {
  return strchr(s, '.') || strchr(s, 'e') || strchr(s, 'E');
}

static void write_score(const char *msg, int score) {
  FILE *f = fopen(g_score, "w");
  if (!f) {
    if (debug) fprintf(stderr, "[safe_filter] 无法写 score: %s\n", g_score);
    return;
  }
  fprintf(f, "%s / %d\n", msg, score);
  fclose(f);
}

static void verdict(int ok, const char *why) {
  const char *msg = ok ? "Right output!!!" : "Wrong answer";
  fputs(msg, stdout);
  fputc('\n', stdout);
  fflush(stdout);
  write_score(msg, ok ? 10 : 0);
  if (debug && why) fprintf(stderr, "[safe_filter] %s (%s)\n", msg, why);
  exit(ok ? 0 : 1);
}

int main(int argc, char **argv) {
  char *out = NULL, *ans = NULL;
  size_t out_len = 0, ans_len = 0;
  char *o, *a;
  const char *e;

  if (argc < 4) {
    fprintf(stderr, "usage: %s <input> <output> <answer>\n", argv[0]);
    return 2;
  }
  debug = getenv("SAFE_DEBUG") ? 1 : 0;
  e = getenv("SAFE_EPS");
  if (e) {
    char *end;
    double v = strtod(e, &end);
    if (end != e && v > 0 && v < 1e-2) g_eps = v; /* 拒绝 0.1 这类过宽容差 */
  }
  e = getenv("SAFE_SCORE");
  if (e) g_score = e;

  /* 读答案与选手输出，双方都必须是普通文件 */
  if (read_regular(argv[3], &ans, &ans_len) != 0) {
    if (debug) fprintf(stderr, "[safe_filter] 答案文件不可用\n");
    verdict(0, "answer unreadable");
  }
  if (read_regular(argv[2], &out, &out_len) != 0) {
    /* 选手没产出/产出非普通文件 → 判错（V-31：不再有 -1 初值碰撞） */
    verdict(0, "output unreadable or not regular");
  }

  a = trim(ans);
  o = trim(out);
  if (debug)
    fprintf(stderr, "[safe_filter] ans=\"%s\" out=\"%s\"\n", a, o);

  /* 空答案：只允许空输出 */
  if (!*a) verdict(*o == '\0', "empty answer");

  /* 类型判定：先整数，再浮点，否则字符串 */
  {
    long long ai, oi;
    double ad, od;

    if (!looks_float(a) && parse_ll(a, &ai) == 0) {
      /* 整数：64 位精确比较，杜绝 32 位截断（V-29） */
      if (parse_ll(o, &oi) != 0) verdict(0, "output not integer");
      if (debug)
        fprintf(stderr, "[safe_filter] int ans=%lld out=%lld\n", ai, oi);
      verdict(ai == oi, "int mismatch");
    }

    if (parse_double_strict(a, &ad) == 0) {
      /* 浮点：严格解析 + 有限性检查 + 窄容差（V-26/V-27/V-28） */
      if (parse_double_strict(o, &od) != 0) verdict(0, "output not finite float");
      {
        double diff = fabs(od - ad);
        double scale = fabs(ad) > 1.0 ? fabs(ad) : 1.0;
        if (debug)
          fprintf(stderr, "[safe_filter] float ans=%.17g out=%.17g diff=%.3g eps=%.3g\n",
                  ad, od, diff, g_eps);
        if (diff <= g_eps * scale || diff <= 1e-9)
          verdict(1, "float ok");
        verdict(0, "float mismatch");
      }
    }
  }

  /* 字符串：逐字节精确比较（保留行内空白语义，只去掉行尾空白） */
  {
    size_t i;
    if (o[0] == '\0' && a[0] != '\0') verdict(0, "empty output");
    if (strlen(o) != strlen(a)) verdict(0, "length mismatch");
    for (i = 0; a[i]; i++) {
      if (o[i] != a[i]) {
        if (debug) fprintf(stderr, "[safe_filter] 字符串第 %zu 字节不同\n", i);
        verdict(0, "string mismatch");
      }
    }
    verdict(1, "string ok");
  }
  return 1;
}
