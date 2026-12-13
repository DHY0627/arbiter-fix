// secutil.h —— 安全工具函数
//
// 本文件不属于原版程序，是安全加固版新增的支撑层。所有"原始代码用
// shell 命令字符串完成"的操作（复制文件、删除、编译、调用 filter）
// 都改由这里的 POSIX 原语完成，从根上消除命令注入（V-12/19/22/23/25/33）。
#pragma once

#include <cstddef>
#include <sys/types.h>

// 以 argv 形式执行程序（execvp），不经过 /bin/sh。
// 返回 0 表示成功 fork/wait，*exit_code 为子进程退出码；
// 返回 -1 表示 fork/wait 失败。
int exec_cmd(char* const argv[], int* exit_code = nullptr);

// 校验字符串可作为单一路径分量：非空、长度 < maxlen、不含 '/'、不为 "."/".."、
// 不含控制字符。选手名、任务名、filter 名都应先过这一关。
bool safe_path_component(const char* name, size_t maxlen);

// 校验 path 解析后确实位于 root 之下（realpath 比较，防 ../ 与符号链接逃逸）。
bool path_within(const char* path, const char* root);

// 打开只读普通文件：先 lstat 判 S_ISREG，再以 O_NOFOLLOW 打开。
// 拒绝 FIFO/设备/符号链接（V-03/V-30），且不会因 FIFO 阻塞（V-20）。
int open_regular_ro(const char* path);

// 判断路径是否是普通文件（不跟随符号链接）。
bool is_regular_file(const char* path);

// 进程内复制文件（替代 "cp -f"），保留新文件 0644 权限。
bool copy_file(const char* src, const char* dst);

// 生成独占的临时文件路径并创建（mkstemp），用于每次评测私有的 score 文件。
// 成功返回 0，*fd 为打开的 fd（调用方负责 close）。
int make_private_file(char* path, size_t pathsz, int* fd);
