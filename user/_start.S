    .section .text
    .globl _start
_start:
    # Set up global pointer for small data accesses
    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop

    # Minimal user-space entry: call main(), then loop forever.
    call main
1:  j 1b
