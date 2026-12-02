#include <stdio.h>

/* 编译时由 -D 注入，未定义则用占位值 */
#ifndef MYBUILD_ARCH
#define MYBUILD_ARCH "unknown"
#endif

int main(void)
{
    printf("hello from mybuild skeleton\n");
    printf("  target arch : %s\n", MYBUILD_ARCH);
    printf("  board       : mr536 (sz2537)\n");
    return 0;
}
