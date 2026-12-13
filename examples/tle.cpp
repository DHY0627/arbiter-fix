// 测试用例: 死循环（用于验证超时判定）
#include <cstdio>

int main()
{
    freopen("a+b.in", "r", stdin);
    freopen("a+b.out", "w", stdout);
    volatile unsigned long long x = 0;
    for (;;) ++x;   // 永不退出
    return 0;
}
