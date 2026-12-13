// ftp.cpp —— FTP 客户端（安全加固版）
//
// 相对还原版的差异：
//   V-08  PASV 越界          : ParsePasvReply 增加目标缓冲长度参数，
//                              解析前校验字段长度，host 目标至少 64 字节；
//   V-08b Host 越界          : List 的栈上 host 改为 64 字节，解析结果有界拷贝；
//   V-09  明文口令           : 口令不出现在任何日志；USER/PASS 长度受限；
//   V-10  CRLF 注入          : CWD 参数拒绝 CR/LF；
//   V-13  setDir 溢出        : strcpy(m_dir) → 带上限的 snprintf；
//   V-21  ReadReply 溢出     : strcpy(m_reply) → snprintf；
//   V-34  回复解析越界       : List 的 recv 结果按实际长度有界拷贝。
#include "ftp.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>

GetByFTP::GetByFTP() = default;

GetByFTP::~GetByFTP() { closeAll(); }

void GetByFTP::closeAll()
{
    if (m_ctrl >= 0) { ::close(m_ctrl); m_ctrl = -1; }
    if (m_data >= 0) { ::close(m_data); m_data = -1; }
}

// 0x53e70
int GetByFTP::ConnectServer(char* host, char* port)
{
    if (!host || !port) return -1;

    struct addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo* res = nullptr;
    if (getaddrinfo(host, port, &hints, &res) != 0 || !res)
        return -1;
    int fd = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) { freeaddrinfo(res); return -1; }
    if (::connect(fd, res->ai_addr, res->ai_addrlen) != 0) {
        freeaddrinfo(res); ::close(fd); return -1;
    }
    freeaddrinfo(res);
    m_ctrl = fd;
    return 0;
}

// 0x53d80 —— 已是有界版本
int GetByFTP::ReadLine(int fd, char* buf, unsigned long len)
{
    if (!buf || len == 0) return -1;
    unsigned long i = 0;
    while (i + 1 < len) {
        char c;
        ssize_t n = ::recv(fd, &c, 1, 0);
        if (n <= 0) break;
        buf[i++] = c;
        if (c == '\n') break;
    }
    buf[i] = 0;
    return (int)i;
}

// 0x53f10
int GetByFTP::ReadReply(int fd)
{
    char buf[0xc8] = {0};
    int r = ReadLine(fd, buf, sizeof(buf));
    if (r <= 0) return -1;
    // 有界拷贝（原版裸 strcpy 可被长回复溢出）
    snprintf(m_reply, sizeof(m_reply), "%s", buf);
    return 0;
}

// 0x540f0
bool GetByFTP::CheckCode(char* reply, const char* code)
{
    if (!reply || !code) return false;
    return strncmp(reply, code, strlen(code)) == 0;
}

// 0x54120
bool GetByFTP::Login(const char* user, const char* pass)
{
    if (!user || !pass || strlen(user) > 128 || strlen(pass) > 128)
        return false;

    char cmd[0x200];
    snprintf(cmd, sizeof(cmd), "USER %s\r\n", user);
    if (::send(m_ctrl, cmd, strlen(cmd), 0) < 0) return false;
    ReadReply(m_ctrl);

    // 口令仅用于本次连接，不写入任何日志
    snprintf(cmd, sizeof(cmd), "PASS %s\r\n", pass);
    if (::send(m_ctrl, cmd, strlen(cmd), 0) < 0) return false;
    ReadReply(m_ctrl);
    return CheckCode(m_reply, "230");
}

// 0x542c0
bool GetByFTP::Pasv()
{
    const char* cmd = "PASV\r\n";
    if (::send(m_ctrl, cmd, strlen(cmd), 0) < 0) return false;
    ReadReply(m_ctrl);
    if (!CheckCode(m_reply, "227"))
        return false;
    ParsePasvReply(m_reply, m_host, sizeof(m_host), m_port, sizeof(m_port));
    return m_host[0] != '\0';
}

// 0x54380 —— 安全版解析
// 回复形如: 227 Entering Passive Mode (h1,h2,h3,h4,p1,p2)
// 原版把整段主机串裸 strcpy 进 32 字节栈缓冲；这里限制字段长度并按目标容量拷贝。
void GetByFTP::ParsePasvReply(char* reply, char* host, size_t hostsz,
                              char* port, size_t portsz)
{
    if (!reply || !host || !port || hostsz == 0 || portsz == 0) return;
    host[0] = '\0';
    port[0] = '\0';

    if (strncmp(reply, "227", 3) != 0) return;

    // 复制到本地缓冲，长度上限 256（超出视为异常回复）
    char buf[256];
    if (strlen(reply) >= sizeof(buf)) return;
    snprintf(buf, sizeof(buf), "%s", reply);

    char* p = strchr(buf, '(');
    if (!p) return;
    ++p;
    char* end = strchr(p, ')');
    if (end) *end = '\0';

    // 至少需要 h1,h2,h3,h4 四个逗号
    char* commas[6] = {nullptr};
    int ncommas = 0;
    for (char* t = p; *t && ncommas < 6; ++t)
        if (*t == ',') commas[ncommas++] = t;
    if (ncommas < 4) return;

    // 主机串 = p..commas[3]，长度必须 < hostsz
    size_t hlen = (size_t)(commas[3] - p);
    if (hlen == 0 || hlen >= hostsz) return;
    memcpy(host, p, hlen);
    host[hlen] = '\0';
    for (char* t = host; *t; ++t)
        if (*t == ',') *t = '.';

    // 端口：commas[3] 与 commas[4] 之间的数字
    if (ncommas >= 5) {
        long hi = strtol(commas[3] + 1, nullptr, 10);
        long lo = strtol(commas[4] + 1, nullptr, 10);
        if (hi > 0 && hi < 256 && lo >= 0 && lo < 256)
            snprintf(port, portsz, "%ld", hi * 256 + lo);
    }
}

// 0x54870
int GetByFTP::List(bool detail, char* buf)
{
    char host[64] = {0};        // 原版 32 字节，解析域名时易越界
    char port[16] = {0};
    if (!Pasv())
        return -1;
    ParsePasvReply(m_reply, host, sizeof(host), port, sizeof(port));
    if (!host[0] || !port[0])
        return -1;

    m_data = -1;
    struct sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)atoi(port));
    sa.sin_addr.s_addr = inet_addr(host);
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    if (::connect(fd, (struct sockaddr*)&sa, sizeof(sa)) != 0) {
        ::close(fd); return -1;
    }
    m_data = fd;

    const char* cmd = detail ? "LIST\r\n" : "NLST\r\n";
    if (::send(m_ctrl, cmd, strlen(cmd), 0) < 0) { ::close(fd); m_data = -1; return -1; }
    ReadReply(m_ctrl);

    if (buf) {
        // 调用方约定 buf 至少 512 字节；这里按实际接收长度有界拷贝
        char tmp[0x400] = {0};
        ssize_t n = ::recv(fd, tmp, sizeof(tmp) - 1, 0);
        if (n > 0) {
            tmp[n] = 0;
            snprintf(buf, 0x200, "%s", tmp);
        } else {
            buf[0] = '\0';
        }
    }
    ::close(fd);
    m_data = -1;
    return 0;
}

// 0x54b50
int GetByFTP::GetDir(const char* remote, char* out, size_t outsz)
{
    // 拒绝 CR/LF：CWD 参数来自配置/界面，直接拼接可注入额外 FTP 命令（V-10）
    if (!remote || strchr(remote, '\r') || strchr(remote, '\n'))
        return -1;

    char cmd[0x200];
    int n = snprintf(cmd, sizeof(cmd), "CWD %s\r\n", remote);
    if (n <= 0 || (size_t)n >= sizeof(cmd))
        return -1;
    if (::send(m_ctrl, cmd, strlen(cmd), 0) < 0) return -1;
    ReadReply(m_ctrl);
    if (!CheckCode(m_reply, "250"))
        return -1;

    snprintf(cmd, sizeof(cmd), "PWD\r\n");
    if (::send(m_ctrl, cmd, strlen(cmd), 0) < 0) return -1;
    ReadReply(m_ctrl);
    if (out && outsz > 0) {
        out[0] = '\0';
        char* q1 = strchr(m_reply, '"');
        char* q2 = q1 ? strchr(q1 + 1, '"') : nullptr;
        if (q1 && q2 && q2 > q1 + 1) {
            size_t len = (size_t)(q2 - q1 - 1);
            if (len >= outsz) len = outsz - 1;
            memcpy(out, q1 + 1, len);
            out[len] = '\0';
        }
    }
    return 0;
}

// 0x55310
int GetByFTP::setDir(const QString& dir)
{
    const QByteArray b = dir.toLatin1();
    if (b.size() <= 0 || (size_t)b.size() >= sizeof(m_dir))
        return -1;
    if (strchr(b.constData(), '\r') || strchr(b.constData(), '\n'))
        return -1;

    // 有界拷贝（原版 strcpy 到 512 字节成员可被超长路径溢出）
    snprintf(m_dir, sizeof(m_dir), "%s", b.constData());

    char cmd[0x200];
    int n = snprintf(cmd, sizeof(cmd), "CWD %s\r\n", m_dir);
    if (n <= 0 || (size_t)n >= sizeof(cmd))
        return -1;
    if (::send(m_ctrl, cmd, strlen(cmd), 0) < 0) return -1;
    ReadReply(m_ctrl);
    return CheckCode(m_reply, "250") ? 0 : -1;
}
