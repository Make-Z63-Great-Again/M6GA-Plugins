/* Code placed in an unused page of the firmware's text (module.c copies it there and sets the words marked "set").
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * hook_keys, from 0x41011978: the firmware's decoder of the button report (x0 = report, x1, x2 kept). While a game
 *   runs, the report goes into a ring for the game and the firmware decodes a copy without the game's buttons.
 * hook_shutter, from 0x40fc7d7c: the shutter button's contacts (w0 = line, w1 = pressed). They do not come through
 *   the report: they end the menu and would take a picture. A press during a game is dropped, and its release too.
 * hook_touch, from 0x40d5a058: the menu's input manager gets a touch. While a game runs it does not.
 * hook_sound, called instead of 0x40e42878 from 0x40e4383c: the firmware's sound task hands a buffer to its player
 *   (x0 = {address, chunk bytes, chunks, -, endless}). For the endless sound the game asked for (module.c) it is
 *   the game's ring instead of the firmware's own sample.
 * All do nothing once the game has not renewed `until` for some seconds, so a stuck game gives the buttons back.
 * State (module.c struct keys): +0 active, +4 head, +8 until, +16 dropped contacts, +20 sound wanted, +24 ring, +32 rings handed over, +0x80 keep mask, +0x100 filtered copy, +0x180 ring 16 x 128. */
    .section .rodata.hooks, "a"
    .balign 64
    .globl hook_keys, hook_keys_back, hook_touch, hook_touch_back, hook_shutter, hook_shutter_back, hook_sound, hook_sound_back, hook_state, hook_end
hook_keys:
    ldr     x9, hook_state
    ldr     w10, [x9]
    cbz     w10, 2f
    mrs     x11, cntvct_el0
    ldr     x12, [x9, #8]
    cmp     x11, x12
    b.hi    2f
    ldr     w13, [x9, #4]
    and     w14, w13, #15
    add     x14, x9, x14, lsl #7
    add     x14, x14, #0x180
    add     x15, x9, #0x80
    add     x16, x9, #0x100
    mov     x17, #0
1:  ldrb    w10, [x0, x17]
    ldrb    w11, [x15, x17]
    strb    w10, [x14, x17]
    and     w10, w10, w11
    strb    w10, [x16, x17]
    add     x17, x17, #1
    cmp     x17, #128
    b.lo    1b
    dmb     ish
    add     w13, w13, #1
    str     w13, [x9, #4]
    mov     x0, x16
2:  sub     sp, sp, #0xc0               /* the replaced instruction */
hook_keys_back:
    nop                                 /* set: b 0x4101197c */
    .balign 64, 0x1f
hook_touch:
    ldr     x9, hook_state
    ldr     w10, [x9]
    cbz     w10, 3f
    mrs     x11, cntvct_el0
    ldr     x12, [x9, #8]
    cmp     x11, x12
    b.hi    3f
    ret
3:  mov     x2, x1                      /* the replaced instruction */
hook_touch_back:
    nop                                 /* set: b 0x40d5a05c */
    .balign 64, 0x1f
hook_shutter:
    ldr     x9, hook_state
    and     w10, w0, #31
    mov     w11, #1
    lsl     w10, w11, w10
    ldr     w12, [x9, #16]
    cbz     w1, 5f
    ldr     w11, [x9]                   /* a press */
    cbz     w11, 4f
    mrs     x11, cntvct_el0
    ldr     x13, [x9, #8]
    cmp     x11, x13
    b.hi    4f
    orr     w12, w12, w10
    str     w12, [x9, #16]
    ret
5:  tst     w12, w10                    /* a release: dropped when its press was */
    b.eq    4f
    bic     w12, w12, w10
    str     w12, [x9, #16]
    ret
4:  stp     x30, x19, [sp, #-0x10]!     /* the replaced instruction */
hook_shutter_back:
    nop                                 /* set: b 0x40fc7d80 */
    .balign 64, 0x1f
hook_sound:
    ldr     x9, hook_state
    ldr     w10, [x9, #20]
    cbz     w10, 6f
    movz    x11, #0x95f0                /* the sound task's request: +8 times to play (0 = endless), +12 sound */
    movk    x11, #0x03ab, lsl #16
    movk    x11, #0xa, lsl #32
    ldr     w12, [x11, #12]
    cmp     w12, w10
    b.ne    6f
    ldr     w12, [x11, #8]
    cbnz    w12, 6f
    ldr     x12, [x9, #24]
    str     x12, [x0]
    mov     w12, #2048
    str     w12, [x0, #8]
    mov     w12, #16
    str     w12, [x0, #12]
    ldr     w12, [x9, #32]
    add     w12, w12, #1
    str     w12, [x9, #32]
6:
hook_sound_back:
    nop                                 /* set: b 0x40e42878 */
    .balign 8
hook_state:
    .quad   0                           /* set: the state block */
    .balign 64
hook_end:
