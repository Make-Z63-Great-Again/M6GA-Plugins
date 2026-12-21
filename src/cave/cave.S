/* SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md) */
/* Film look cave (Nikon Z6III C2.01): copied by filmlook.wlm with z63.code.patch into an all-zero page of the
 * firmware's code window. Linked at CAVE + 0x40; CAVE..CAVE+0x40 holds run-time words:
 *   CAVE+0x10  u32  'Z6F1' once everything is in place
 *   CAVE+0x18  u64  address of the module's gate: u64 mark, u64 handler
 * Every hook site is one BL to the firmware function that describes a finished picture (x0 the shot's settings,
 * x1 the picture's descriptor). That BL is pointed here: the firmware function runs first, then the module's
 * handler gets the descriptor and the site. The mark is compared, so a page left over from an earlier start
 * never calls into memory that is no longer the module. */
        .section .cave, "ax"
        .globl film_hook
film_hook:
        stp  x29, x30, [sp, #-32]!
        mov  x29, sp
        stp  x19, x20, [sp, #16]
        mov  x19, x1
        bl   DESCRIBE
        mov  x20, x0
        adr  x16, film_hook             /* CAVE + 0x40 */
        ldur x17, [x16, #0x18 - 0x40]
        cbz  x17, 1f
        ldr  x16, [x17]
        ldr  x9, film_mark
        cmp  x16, x9
        b.ne 1f
        ldr  x16, [x17, #8]
        cbz  x16, 1f
        mov  x0, x19
        ldr  x1, [x29, #8]
        blr  x16
1:      mov  x0, x20
        ldp  x19, x20, [sp, #16]
        ldp  x29, x30, [sp], #32
        ret
        .balign 8
        .globl film_mark
film_mark:
        .quad 0x31306d6c69663636        /* "66film01" */
        .globl cave_end
cave_end:
