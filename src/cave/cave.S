/* SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md) */
/* Recorded sound cave (Nikon Z6III C2.01): copied by recfx.wlm with z63.code.patch into an all-zero page of the
 * firmware's code window. Linked at CAVE + 0x40; CAVE..CAVE+0x40 holds run-time words:
 *   CAVE+0x10  u32  'Z6A1': the page is this module's
 *   CAVE+0x18  u64  address of the module's gate: u64 mark, u64 handler
 * Both hook sites are a `blr x8` that copies one portion of sound into the input buffer of the sound processor
 * (x0 where to, x1 from, w2 bytes, x8 the copy function). That call is pointed here: the copy runs first, then the
 * module's handler gets the buffer, its size, the copy function and the site. The mark is compared, so a page left
 * over from an earlier start never calls into memory that is no longer the module. */
        .section .cave, "ax"
        .globl recfx_hook
recfx_hook:
        stp  x29, x30, [sp, #-48]!
        mov  x29, sp
        stp  x19, x20, [sp, #16]
        stp  x21, x22, [sp, #32]
        mov  x19, x0
        mov  w20, w2
        mov  x21, x8
        blr  x8
        mov  x22, x0
        adr  x16, recfx_hook            /* CAVE + 0x40 */
        ldur x17, [x16, #0x18 - 0x40]
        cbz  x17, 1f
        ldr  x16, [x17]
        ldr  x9, recfx_mark
        cmp  x16, x9
        b.ne 1f
        ldr  x16, [x17, #8]
        cbz  x16, 1f
        mov  x0, x19
        mov  w1, w20
        mov  x2, x21
        ldr  x3, [x29, #8]
        blr  x16
1:      mov  x0, x22
        ldp  x21, x22, [sp, #32]
        ldp  x19, x20, [sp, #16]
        ldp  x29, x30, [sp], #48
        ret
        .balign 8
        .globl recfx_mark
recfx_mark:
        .quad 0x3130786663657236        /* "6recfx01" */
        .globl cave_end
cave_end:
