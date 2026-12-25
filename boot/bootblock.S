/*
 * bootblock.S: boot block (1024 bytes). Called by Kickstart with
 * a1 = trackdisk IOStdReq (DF0:) and a6 = ExecBase.
 * Loads the program (sectors 2..) into Chip RAM and jumps to it.
 * PROG_LEN and ALLOC_LEN are supplied by tools/build.py (--defsym).
 */
        .text
        .ascii  "DOS"
        .byte   0
        .long   0               /* checksum (computed by the build) */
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
