/*
 * bootblock.S : bloc de démarrage (1024 octets). Appelé par le Kickstart
 * avec a1 = IOStdReq trackdisk (DF0:) et a6 = ExecBase.
 * Charge le programme (secteurs 2..) en Chip RAM et saute dessus.
 * PROG_LEN et ALLOC_LEN sont fournis par tools/build.py (--defsym).
 */
        .text
        .ascii  "DOS"
        .byte   0
        .long   0               /* somme de contrôle (calculée au build) */
        .long   880
start:
        movem.l %d2-%d7/%a2-%a6,-(%sp)
        move.l  %a1,%a5
        move.l  #ALLOC_LEN,%d0
        move.l  #0x10002,%d1    /* MEMF_CHIP | MEMF_CLEAR */
        jsr     -198(%a6)       /* AllocMem */
        tst.l   %d0
        beq.s   fail
        move.l  %d0,%a4
        move.l  %a5,%a1
        move.w  #2,28(%a1)      /* CMD_READ */
        move.l  #PROG_LEN,36(%a1)
        move.l  %a4,40(%a1)
        move.l  #1024,44(%a1)
        jsr     -456(%a6)       /* DoIO */
        move.l  %a5,%a1
        tst.b   31(%a1)         /* io_Error */
        bne.s   fail
        move.w  #9,28(%a1)      /* TD_MOTOR off */
        clr.l   36(%a1)
        jsr     -456(%a6)
        jmp     (%a4)
fail:
        movem.l (%sp)+,%d2-%d7/%a2-%a6
        moveq   #-1,%d0
        rts
