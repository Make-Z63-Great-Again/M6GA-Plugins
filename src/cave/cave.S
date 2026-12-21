/* SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md) */
/* Lens effects cave (Nikon Z6III C2.01): copied by photofx.wlm with z63.code.patch into an all-zero page of the
 * firmware's code window. Linked at CAVE + 0x40; CAVE..CAVE+0x40 holds run-time words:
 *   CAVE+0x10  u32  'Z6P1': the page is this module's
 *   CAVE+0x18  u64  address of the module's gate: u64 mark, u64 handler
 * The first instruction of the firmware function that describes a finished picture (x0 the shot's settings, x1 the
 * picture's descriptor) is replaced by a branch to here. Only calls from the last steps of the photo pipeline are
 * looked at: the return address must be one of the five places, or the Film Look module's own call (its page
 * redirects the same five places, and its handler then runs after this one). Every other call goes on as before.
 * The mark is compared, so a page left over from an earlier start never calls into memory that is no longer the
 * module. */
        .section .cave, "ax"
        .globl photofx_hook
photofx_hook:
        adr  x9, places
        mov  w10, #6
1:      ldr  w11, [x9], #4
        cmp  x11, x30
        b.eq 2f
        subs w10, w10, #1
        b.ne 1b
describe:
        mov  x3, x1                     /* the replaced instruction */
        b    DESCRIBE_BODY
2:      stp  x29, x30, [sp, #-32]!
        mov  x29, sp
        stp  x19, x20, [sp, #16]
        mov  x19, x1
        bl   describe
        mov  x20, x0
        adr  x16, photofx_hook          /* CAVE + 0x40 */
        ldur x17, [x16, #0x18 - 0x40]
        cbz  x17, 3f
        ldr  x16, [x17]
        ldr  x9, photofx_mark
        cmp  x16, x9
        b.ne 3f
        ldr  x16, [x17, #8]
        cbz  x16, 3f
        mov  x0, x19
        ldr  x1, [x29, #8]
        blr  x16
3:      mov  x0, x20
        ldp  x19, x20, [sp, #16]
        ldp  x29, x30, [sp], #32
        ret
        .balign 8
places: .word 0x40e8b7d8, 0x40e8d740, 0x40e8dc1c, 0x40e8e930, 0x40e95774, 0x41782054
        .globl photofx_mark
photofx_mark:
        .quad 0x3130786670633636        /* "66cpfx01" */
        .globl cave_end
cave_end:
