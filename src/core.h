// core.h —— 评测核心原语（对应原版 arbiter_local 的 C 层函数）
//
// 函数与地址对照（原版）：
//   GenCompCmd      0x74600
//   CompileSrc      0x74f60
//   runUnderCtrl    0x74a20
//   callfilter      0x75140
//   readscorefile   0x74fd0
//   sampletest      0x751d0
//   TaskTest        0x75850
//   set_ticker      0x74750
//   sig_evaluate    0x745c0
//   sig_child       0x745b0
//
// 安全加固说明（相对还原版）：
//   - 所有原本经 system() 执行的命令改为 argv 形式（execvp），彻底消除命令注入；
//   - 子进程先降组权再降用户权，任何一步失败立即退出（不再静默带权运行）；
//   - rlimit 硬限制与软限制一致，子进程无法自行提回；
//   - 每次评测使用私有 score 文件，避免 /tmp/_eval.score 全局竞争与符号链接攻击。
//
// 本层不使用 Qt，纯 POSIX，便于单独测试。
#pragma once

#include <cstdio>
#include <string>

// 原程序 CTaskInfo 的 C 层等价（评测所需字段）
struct CTaskInfoC {
    std::string home;        // 题目根目录
    std::string taskname;    // 任务名，如 "a+b"
    std::string plugname;    // filter 名称，如 "fulltext_e"
    float       timelimit = 1.0f;
    int         memlimit  = 256;
    int         samplenum = 0;
    int         commitType = 0;
};

// 返回码
constexpr int CORE_OK           = 0;
constexpr int CORE_COMPILE_OK   = 100;
constexpr int CORE_COMPILE_FAIL = -101;
constexpr int CORE_TIMEOUT      = -103;
constexpr int CORE_MLE          = -108;
constexpr int CORE_SYSERR       = -106;

// 0x74600：把模板里的 %i / %o 替换为实际路径，生成人类可读的命令文本。
// 返回值仅用于日志/界面显示，绝不直接交给 shell。
int GenCompCmd(char* out, const char* src, const char* exe,
               const char* tmpl, size_t outsz);

// 0x74f60：编译选手源码。
//   src      期望产出的可执行文件路径
//   cmd_argv 编译命令 argv（如 {"gcc", "-O2", "-o", "a+b", "a+b.cc", nullptr}）
// 不再接受 shell 命令字符串。
int CompileSrc(const char* src, char* const cmd_argv[]);

// 0x74a20：在 rlimit + 超时控制下运行选手程序
int runUnderCtrl(const char* prog, float timelimit, int memlimit,
                 float* used, char* status, int* exitcode);

// 0x75140：执行 filter，stdout 重定向到本次评测私有的 score_path。
//   argv       filter 的 argv（argv[0] 为 filter 路径）
//   score_path 私有分数文件（由 make_private_file 创建）
// 返回 filter 退出码；负值表示执行失败。
int callfilter(char* const argv[], const char* score_path);

// 0x74fd0：读取 score 文件。
//   第一行为判分消息（回填到 msg，有界），第二行为分数。
int readscorefile(const char* path, char* msg, size_t msgsz, int* score);

// 0x751d0：单个样例评测
int sampletest(CTaskInfoC* t, int idx, int* score, float* used, char* status);

// 0x75850：整套题目评测
int TaskTest(CTaskInfoC* t, FILE* log, int* total);

// 0x74750 / 0x745c0 / 0x745b0：计时与信号
void set_ticker(int seconds);
void sig_evaluate(int sig);
void sig_child(int sig);
