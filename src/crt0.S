/*
 * crt0.S: entry point. Loaded anywhere in Chip RAM by the boot block.
 * 1) applies the relocation table (added by tools/build.py)
 * 2) clears the BSS, installs our stack, calls main()
 * hw_reboot: Commodore's official "magic" reset (works on A1000 / KS 1.x)
 */
        .section .text.start,"ax"
        .globl  _start
_start:
        bra.w   1f
        .long   0               /* +4: offset of the relocation table */
        .long   0               /* +8: number of entries */
1:
        lea     _start(%pc),%a0
        move.l  %a0,%d1
        move.l  4(%a0),%d0
        lea     0(%a0,%d0.l),%a1
        move.l  8(%a0),%d0
        bra.s   3f
2:      move.l  (%a1)+,%d2
        add.l   %d1,0(%a0,%d2.l)
3:      subq.l  #1,%d0
        bpl.s   2b
        nop
        nop
        lea     __bss_start,%a0
        lea     __bss_end,%a1
4:      cmp.l   %a1,%a0
        bcc.s   5f
        clr.l   (%a0)+
        bra.s   4b
5:      lea     __stack_top,%sp
        jsr     main
6:      bra.s   6b

        .text
/* void *exec_grab(uint32_t *size): AllocMem(AvailMem(MEMF_LARGEST), 0) */
        .globl  exec_grab
exec_grab:
        movem.l %d2/%a6,-(%sp)
        move.l  4.w,%a6
        move.l  #0x20000,%d1    /* MEMF_LARGEST */
        jsr     -216(%a6)       /* AvailMem */
        move.l  %d0,%d2
        moveq   #0,%d1          /* any memory */
        jsr     -198(%a6)       /* AllocMem */
        tst.l   %d0
        bne.s   1f
        moveq   #0,%d2
1:      move.l  12(%sp),%a0
        move.l  %d2,(%a0)
        move.l  %d0,%a0         /* GCC expects pointers in a0 */
        movem.l (%sp)+,%d2/%a6
        rts

        .globl  hw_reboot
hw_reboot:
        move.l  4.w,%a6
        lea     magic(%pc),%a5
        jsr     -30(%a6)        /* exec Supervisor() */
        .balignw 4,0x4e71
magic:
        lea     2.w,%a0
        .balignw 4,0x4e71
        reset                   /* RESET and JMP in the same longword:  */
        jmp     (%a0)           /* runs thanks to the 68000's prefetch  */
