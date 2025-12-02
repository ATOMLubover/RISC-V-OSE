#include "log.h"
#include "defs.h"
#include "fs.h"
#include "bio.h"

// 全局日志状态
struct Log log;

extern struct SuperBlock sb;

// 前向声明
static void read_log_header( void );
static void write_log_header( void );
static void install_trans( void );
static void write_log( void );
static void commit_transaction( void );

/// @brief 初始化日志系统
void log_init( int dev ) {
    if ( sizeof( struct LogHeader ) >= BSIZE )
        panic( "initlog: too big logheader" );

    log.start = sb.log_start;
    log.dev = dev;
    log.outstanding = 0;
    log.committing = 0;

    // recover_from_log();

    // 读取日志头来确定日志状态，这里简化处理，假设启动时日志为空
    printf( "[boot] log_init: log_start=%d n_log=%d\n",
        ( int ) sb.log_start, ( int ) sb.n_log );
}

/// @brief 从日志区读取 LogHeader
static void read_log_header( void ) {
    struct Buf* bp;
    struct LogHeader* lh;
    int i;

    bp = buf_read( log.dev, log.start );
    lh = ( struct LogHeader* ) ( bp->data );
    log.lh.n = lh->n;
    for ( i = 0; i < log.lh.n; i++ ) {
        log.lh.block[i] = lh->block[i];
    }
    buf_release( bp );
}

/// @brief 将内存中的 LogHeader 写回日志区
static void write_log_header( void ) {
    struct Buf* bp;
    struct LogHeader* hb;
    int i;

    bp = buf_read( log.dev, log.start );
    hb = ( struct LogHeader* ) ( bp->data );
    hb->n = log.lh.n;
    for ( i = 0; i < log.lh.n; i++ ) {
        hb->block[i] = log.lh.block[i];
    }
    buf_write( bp );
    buf_release( bp );
}

/// @brief 从日志区恢复：将日志块内容拷贝到目标块
static void recover_from_log( void ) {
    read_log_header();
    install_trans(); // 安装日志中的事务
    log.lh.n = 0;
    write_log_header(); // 清空日志
}

/// @brief 将日志块拷贝到磁盘上的真实位置
static void install_trans( void ) {
    int tail;

    for ( tail = 0; tail < log.lh.n; tail++ ) {
        struct Buf* lbuf = buf_read( log.dev, log.start + tail + 1 ); // 日志块
        struct Buf* dbuf = buf_read( log.dev, log.lh.block[tail] );   // 目标块
        mem_move( dbuf->data, lbuf->data, BSIZE );
        buf_write( dbuf );
        buf_release( lbuf );
        buf_release( dbuf );
    }
}

/// @brief 将已标记的缓冲区拷贝到日志区
static void write_log( void ) {
    int tail;

    for ( tail = 0; tail < log.lh.n; tail++ ) {
        struct Buf* to = buf_read( log.dev, log.start + tail + 1 );
        struct Buf* from = buf_read( log.dev, log.lh.block[tail] );
        mem_move( to->data, from->data, BSIZE );
        buf_write( to );
        buf_release( from );
        buf_release( to );
    }
}

/// @brief 提交当前事务
static void commit_transaction( void ) {
    if ( log.lh.n > 0 ) {
        write_log();           // 将缓冲区拷贝到日志区
        write_log_header();    // 写日志头（提交点）
        install_trans();       // 将日志拷贝到真实位置
        log.lh.n = 0;
        write_log_header();    // 清空日志头
    }
}

/// @brief 开始一个文件系统操作（事务）
void begin_op( void ) {
    // 单线程简化：不需要加锁
    while ( log.committing ) {
        panic( "begin_op: committing" );
    }

    // 单线程环境下，outstanding 通常为 0 或 1
    log.outstanding += 1;
}

/// @brief 结束一个文件系统操作（事务）
void end_op( void ) {
    int do_commit = 0;

    log.outstanding -= 1;
    if ( log.outstanding < 0 )
        panic( "end_op: outstanding < 0" );

    if ( log.outstanding == 0 ) {
        do_commit = 1;
        log.committing = 1;
    }

    if ( do_commit ) {
        commit_transaction();
        log.committing = 0;
    }
}

/// @brief 将脏缓冲区块号记录到日志（延迟写入）
/// @param bp 缓冲区指针
void log_write( struct Buf* bp ) {
    int i;

    if ( log.lh.n >= LOGBLOCKS || log.lh.n >= sb.n_log - 1 )
        panic( "log_write: transaction too big" );
    if ( log.outstanding < 1 )
        panic( "log_write: outside of transaction" );

    // 检查是否已经记录过这个块
    for ( i = 0; i < log.lh.n; i++ ) {
        if ( log.lh.block[i] == bp->blockno )
            break;
    }

    // 如果未记录，则添加到日志
    if ( i == log.lh.n ) {
        log.lh.block[i] = bp->blockno;
        log.lh.n++;
    }
}
