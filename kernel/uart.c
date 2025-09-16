#include "memlayout.h"

#define Reg(reg) ((volatile unsigned char *)(UART0 + (reg)))

#define RHR 0                 // receive holding register (for input bytes)
#define THR 0                 // transmit holding register (for output bytes)
#define IER 1                 // interrupt enable register
#define IER_RX_ENABLE (1<<0)
#define IER_TX_ENABLE (1<<1)
#define FCR 2                 // FIFO control register
#define FCR_FIFO_ENABLE (1<<0)
#define FCR_FIFO_CLEAR (3<<1) // clear the content of the two FIFOs
#define ISR 2                 // interrupt status register
#define LCR 3                 // line control register
#define LCR_EIGHT_BITS (3<<0)
#define LCR_BAUD_LATCH (1<<7) // special mode to set baud rate
#define LSR 5                 // line status register
#define LSR_RX_READY (1<<0)   // input is waiting to be read from RHR
#define LSR_TX_IDLE (1<<5)    // THR can accept another character to send

#define ReadReg(reg) (*(Reg(reg)))
#define WriteReg(reg, v) (*(Reg(reg)) = (v))

/// @brief 初始化 UART
void uart_init( void )
{
    // 暂时不考虑以下内存式寄存器的细节
    WriteReg( IER, 0x00 );
    WriteReg( LCR, LCR_BAUD_LATCH );
    WriteReg( 0, 0x03 );
    WriteReg( 1, 0x00 );
    WriteReg( LCR, LCR_EIGHT_BITS );
    WriteReg( FCR, FCR_FIFO_ENABLE | FCR_FIFO_CLEAR );
    WriteReg( IER, IER_TX_ENABLE | IER_RX_ENABLE );

    // 这里把 spinlock 初始化也删掉了
}

/// @brief 通过 UART 发送一个字符
/// @param c 待发送字符
void uart_putc( char c )
{
    // 这个地方把所有的错误处理全部删掉了，暂时不处理

    // 轮询检查 LSR 的 TX 空闲标志，确保 THR 都是空闲的
    // 防止 OS 输入速度与 UART 硬件消费速度不匹配，覆盖内存导致字符丢失
    while ( ( ReadReg( LSR ) & LSR_TX_IDLE ) == 0 );

    WriteReg( THR, c );
}

/// @brief 通过 UART 发送一个字符串，底层调用 uart_putc
/// @param s 待发送字符串
void uart_puts( char* s )
{
    while ( *s )
    {
        uart_putc( *s );
        s++;
    }
}
