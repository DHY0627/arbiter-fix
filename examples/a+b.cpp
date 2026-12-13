// 示例选手程序: a+b
// 注意: arbiter 把 stdin/stdout 重定向到 /dev/null，
//       选手程序需要自行 freopen 读写题目文件（与原 NOI 环境一致）。
#include <cstdio>

int main()
{
    freopen("a+b.in", "r", stdin);
    freopen("a+b.out", "w", stdout);

    long long a = 0, b = 0;
    if (scanf("%lld %lld", &a, &b) != 2) return 1;
    printf("%lld\n", a + b);
    return 0;
}
