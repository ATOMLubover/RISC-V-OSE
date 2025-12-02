#include <stdio.h>

#define LOGBLOCKS 30

struct LogHeader {
    int n;
    int block[LOGBLOCKS];
};

struct Log {
    int start;
    int outstanding;
    int committing;
    int dev;
    struct LogHeader lh;
};

int main() {
    printf("sizeof(struct LogHeader) = %lu\n", sizeof(struct LogHeader));
    printf("sizeof(struct Log) = %lu\n", sizeof(struct Log));
    printf("LOGBLOCKS = %d\n", LOGBLOCKS);
    return 0;
}
