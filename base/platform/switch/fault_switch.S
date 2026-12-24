.section .text.__wrap___libnx_exception_entry, "ax", %progbits
.p2align 2
.globl __wrap___libnx_exception_entry
.type __wrap___libnx_exception_entry, %function
__wrap___libnx_exception_entry:
    adrp x2, fault_stack_top
    add x2, x2, :lo12:fault_stack_top
    mov x3, sp
    mov sp, x2
    sub sp, sp, #656
    stp x0, x1, [sp, #0]
    stp x3, x30, [sp, #16]
    stp x9, x10, [sp, #32]
    stp x11, x12, [sp, #48]
    stp x13, x14, [sp, #64]
    stp x15, x16, [sp, #80]
    stp x17, x18, [sp, #96]
    str x29, [sp, #112]
    mrs x10, fpcr
    mrs x11, fpsr
    stp x10, x11, [sp, #128]
    add x9, sp, #144
    st1 {v0.2d, v1.2d, v2.2d, v3.2d}, [x9], #64
    st1 {v4.2d, v5.2d, v6.2d, v7.2d}, [x9], #64
    st1 {v8.2d, v9.2d, v10.2d, v11.2d}, [x9], #64
    st1 {v12.2d, v13.2d, v14.2d, v15.2d}, [x9], #64
    st1 {v16.2d, v17.2d, v18.2d, v19.2d}, [x9], #64
    st1 {v20.2d, v21.2d, v22.2d, v23.2d}, [x9], #64
    st1 {v24.2d, v25.2d, v26.2d, v27.2d}, [x9], #64
    st1 {v28.2d, v29.2d, v30.2d, v31.2d}, [x9]
    bl switch_fault
    mov w2, w0
    ldp x10, x11, [sp, #128]
    msr fpcr, x10
    msr fpsr, x11
    add x9, sp, #144
    ld1 {v0.2d, v1.2d, v2.2d, v3.2d}, [x9], #64
    ld1 {v4.2d, v5.2d, v6.2d, v7.2d}, [x9], #64
    ld1 {v8.2d, v9.2d, v10.2d, v11.2d}, [x9], #64
    ld1 {v12.2d, v13.2d, v14.2d, v15.2d}, [x9], #64
    ld1 {v16.2d, v17.2d, v18.2d, v19.2d}, [x9], #64
    ld1 {v20.2d, v21.2d, v22.2d, v23.2d}, [x9], #64
    ld1 {v24.2d, v25.2d, v26.2d, v27.2d}, [x9], #64
    ld1 {v28.2d, v29.2d, v30.2d, v31.2d}, [x9]
    ldp x0, x1, [sp, #0]
    ldp x3, x30, [sp, #16]
    ldp x9, x10, [sp, #32]
    ldp x11, x12, [sp, #48]
    ldp x13, x14, [sp, #64]
    ldp x15, x16, [sp, #80]
    ldp x17, x18, [sp, #96]
    ldr x29, [sp, #112]
    mov sp, x3
    cbz w2, 1f
    mov w0, wzr
    svc 0x28
1:
    b __real___libnx_exception_entry
.size __wrap___libnx_exception_entry, . - __wrap___libnx_exception_entry

.section .bss.fault_stack, "aw", %nobits
.p2align 4
.space 0x10000
fault_stack_top:
