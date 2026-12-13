// filter.cpp —— 安全版特殊判分器（示例实现，对应题包里的 fulltext_e）
//
// 用法（与原版一致）:
//     fulltext_e <输入文件> <选手输出> <标准答案>
// 分数文件:
//     优先使用环境变量 ARBITER_SCORE_PATH（安全版 arbiter 每次评测传入
//     mkstemp 生成的私有路径）；未设置时回退 /tmp/_eval.score。
//     格式：第一行消息，第二行分数（与 readscorefile 约定一致）。
//
// 修复的判分器漏洞：
//   V-26 NaN/Inf 绕过       : 严格 strtod，显式拒绝 nan/inf
//   V-27 eps 过宽           : 相对误差 1e-6（原版 0.1）
//   V-28 整数/浮点不一致    : 全部按 long double 精确解析，统一比较
//   V-29 32 位截断          : 用 long long 存整数，>2^32 的差异不再被视为相等
//   V-30/V-03 非普通文件    : 读取前 lstat 校验 S_ISREG，O_NOFOLLOW 打开
//   V-31 读失败即判错       : 任一文件不可读/为空一律 0 分，绝不默认给分
//   V-06 部分给分           : 保持原版的按 token 比例给分，但只做精确比较
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

namespace {

constexpr size_t kMaxFileSize = 16u * 1024 * 1024;   // 16 MiB
constexpr long double kRelEps = 1e-6L;               // 相对误差

// 读取整个常规文件；FIFO/设备/符号链接直接拒绝，读取失败返回 false。
bool read_regular_file(const char* path, std::string& out)
{
    if (!path || !*path) return false;

    struct stat st{};
    if (lstat(path, &st) != 0) return false;
    if (!S_ISREG(st.st_mode)) return false;           // V-30 / V-03
    if (st.st_size < 0 || (size_t)st.st_size > kMaxFileSize) return false;

    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return false;

    out.clear();
    out.reserve((size_t)st.st_size + 1);

    char buf[65536];
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            close(fd);
            return false;
        }
        if (n == 0) break;
        out.append(buf, (size_t)n);
        if (out.size() > kMaxFileSize) {
            close(fd);
            return false;                             // 超限视为非法
        }
    }
    close(fd);
    return !out.empty();
}

struct Token {
    bool is_int = false;
    long long i = 0;
    long double d = 0.0L;
};

// 逐 token 解析：整数与浮点分开处理。任何非法 token（nan/inf/无法解析）返回 false。
bool parse_tokens(const std::string& text, std::vector<Token>& toks)
{
    const char* p = text.c_str();
    const char* end = p + text.size();

    while (p < end) {
        while (p < end && (unsigned char)*p <= ' ') ++p;
        if (p >= end) break;

        char* q = nullptr;
        errno = 0;

        // 先尝试整数（不吞小数点）
        long long iv = strtoll(p, &q, 10);
        if (q != p && (*q == '\0' || (unsigned char)*q <= ' ' ||
                       *q == '\n' || *q == '\r')) {
            Token t;
            t.is_int = true;
            t.i = iv;
            toks.push_back(t);
            p = q;
            continue;
        }

        // 再按浮点解析
        errno = 0;
        q = nullptr;
        long double dv = strtold(p, &q);
        if (q == p) return false;                     // 无法解析
        if (errno == ERANGE) return false;            // 溢出/下溢
        if (std::isnan((double)dv) || std::isinf((double)dv))
            return false;                             // V-26：拒绝 nan/inf
        if (*q != '\0' && (unsigned char)*q > ' ' &&
            *q != '\n' && *q != '\r')
            return false;                             // 残留字符

        // 形如 "1." / "1e3" 等仍是合法浮点；若整串是整数形式则已在上一步处理
        Token t;
        t.is_int = false;
        t.d = dv;
        toks.push_back(t);
        p = q;
    }
    return true;
}

bool tokens_equal(const Token& a, const Token& b)
{
    if (a.is_int != b.is_int) {
        // 一方整数一方浮点：允许 1 与 1.0 等价（统一按数值比较）
        const long double av = a.is_int ? (long double)a.i : a.d;
        const long double bv = b.is_int ? (long double)b.i : b.d;
        return std::fabs(av - bv) <= kRelEps * (std::fabs(bv) > 1.0L ? std::fabs(bv) : 1.0L);
    }
    if (a.is_int)
        return a.i == b.i;                            // long long 精确比较（V-29）

    const long double diff = std::fabs(a.d - b.d);
    const long double scale = std::fabs(b.d) > 1.0L ? std::fabs(b.d) : 1.0L;
    return diff <= kRelEps * scale;                   // V-27
}

int write_score(int score)
{
    const char* path = getenv("ARBITER_SCORE_PATH");
    if (!path || !*path) path = "/tmp/_eval.score";

    struct stat st{};
    if (lstat(path, &st) == 0 && !S_ISREG(st.st_mode))
        return 1;                                     // 拒绝符号链接/FIFO

    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return 1;

    char buf[64];
    int n = snprintf(buf, sizeof(buf), "OK\n%d\n", score);
    ssize_t w = write(fd, buf, (size_t)n);
    close(fd);
    return (w == n) ? 0 : 1;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: %s <in> <out> <ans>\n", argv[0]);
        return 2;
    }

    std::string in_text, out_text, ans_text;
    // 输入文件：存在即可读；读不到不直接判错（部分题目无 in 文件也能判）
    (void)read_regular_file(argv[1], in_text);

    // 标准答案读不到 = 评测环境错误，直接判 0 并返回错误码
    if (!read_regular_file(argv[3], ans_text)) {
        fprintf(stderr, "answer file unreadable\n");
        return write_score(0);
    }

    // 选手输出读不到/为空 → 0 分（V-31）
    if (!read_regular_file(argv[2], out_text)) {
        return write_score(0);
    }

    std::vector<Token> out_toks, ans_toks;
    if (!parse_tokens(out_text, out_toks) || out_toks.empty())
        return write_score(0);
    if (!parse_tokens(ans_text, ans_toks) || ans_toks.empty())
        return write_score(0);

    int score = 0;
    if (out_toks.size() == ans_toks.size()) {
        size_t same = 0;
        for (size_t i = 0; i < ans_toks.size(); ++i)
            if (tokens_equal(out_toks[i], ans_toks[i])) ++same;
        if (same == ans_toks.size())
            score = 100;
        else
            score = (int)(same * 100 / ans_toks.size());   // 按 token 比例
    } else {
        // 数量不一致时按前缀正确比例给分（与原版语义接近，但不做宽松匹配）
        const size_t n = ans_toks.size() < out_toks.size() ? ans_toks.size() : out_toks.size();
        size_t same = 0;
        for (size_t i = 0; i < n; ++i)
            if (tokens_equal(out_toks[i], ans_toks[i])) ++same;
        score = n ? (int)(same * 100 / ans_toks.size()) : 0;
    }

    return write_score(score);
}
