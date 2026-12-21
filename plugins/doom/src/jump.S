/* Leaving the engine from anywhere (I_Quit, I_Error). SPDX-License-Identifier: GPL-2.0-or-later */
    .text
    .globl cam_setjmp
cam_setjmp:
    stp x19, x20, [x0]
    stp x21, x22, [x0, #16]
    stp x23, x24, [x0, #32]
    stp x25, x26, [x0, #48]
    stp x27, x28, [x0, #64]
    mov x1, sp
    stp x29, x30, [x0, #80]
    str x1, [x0, #96]
    mov w0, #0
    ret
    .globl cam_longjmp
cam_longjmp:
    ldp x19, x20, [x0]
    ldp x21, x22, [x0, #16]
    ldp x23, x24, [x0, #32]
    ldp x25, x26, [x0, #48]
    ldp x27, x28, [x0, #64]
    ldp x29, x30, [x0, #80]
    ldr x2, [x0, #96]
    mov sp, x2
    mov w0, w1
    ret
