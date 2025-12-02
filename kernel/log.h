#ifndef _LOG_H_
#define _LOG_H_

#include "defs.h"
#include "fs.h"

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

// Global log state defined in log.c
extern struct Log log;

// 日志系统函数
void log_init( int dev );
void begin_op( void );
void end_op( void );
void log_write( struct Buf* bp );

#endif // !_LOG_H_