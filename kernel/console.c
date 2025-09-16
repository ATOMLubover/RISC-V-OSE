extern void uart_putc( char c );

void console_putc( char c )
{
    uart_putc( c );
}
