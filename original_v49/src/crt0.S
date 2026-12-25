/*
 * crt0.S : point d'entrée. Chargé n'importe où en Chip RAM par le bootblock.
 * 1) applique la table de relocation (ajoutée par tools/build.py)
 * 2) efface le BSS, installe notre pile, appelle main()
 * hw_reboot : reset "magique" officiel Commodore (compatible A1000 / KS 1.x)
 */
        .section .text.start,"ax"
        .globl  _start
_start:
        bra.w   1f
        .long   0               /* +4 : offset de la table de relocation */
        .long   0               /* +8 : nombre d'entrées */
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
        .globl  hw_reboot
hw_reboot:
        move.l  4.w,%a6
        lea     magic(%pc),%a5
        jsr     -30(%a6)        /* exec Supervisor() */
        .balignw 4,0x4e71
magic:
        lea     2.w,%a0
        .balignw 4,0x4e71
        reset                   /* RESET et JMP dans le même mot long : */
        jmp     (%a0)           /* exécuté grâce au prefetch du 68000   */
