/* void fxh_switch(void **save, void *load): save the callee-saved registers on this stack, continue on the other.
 * d8..d15 only in a plugin built with SIMD (FXH_SIMD): the unit is closed to other modules.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "fxhost_config.h"
    .section .text.fxh_switch, "ax"
    .global fxh_switch
    .type fxh_switch, %function
    .balign 4
fxh_switch:
    stp x19, x20, [sp, #-96]!
    stp x21, x22, [sp, #16]
    stp x23, x24, [sp, #32]
    stp x25, x26, [sp, #48]
    stp x27, x28, [sp, #64]
    stp x29, x30, [sp, #80]
#ifdef FXH_SIMD
    stp d8, d9, [sp, #-64]!
    stp d10, d11, [sp, #16]
    stp d12, d13, [sp, #32]
    stp d14, d15, [sp, #48]
#endif
    mov x9, sp
    str x9, [x0]
    mov sp, x1
#ifdef FXH_SIMD
    ldp d10, d11, [sp, #16]
    ldp d12, d13, [sp, #32]
    ldp d14, d15, [sp, #48]
    ldp d8, d9, [sp], #64
#endif
    ldp x21, x22, [sp, #16]
    ldp x23, x24, [sp, #32]
    ldp x25, x26, [sp, #48]
    ldp x27, x28, [sp, #64]
    ldp x29, x30, [sp, #80]
    ldp x19, x20, [sp], #96
    ret
    .size fxh_switch, . - fxh_switch
