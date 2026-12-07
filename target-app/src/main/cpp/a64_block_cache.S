    .text
    .global BlockCacheArithmeticProbe
    .type BlockCacheArithmeticProbe, %function
BlockCacheArithmeticProbe:
    mov w0, #3
    mov w1, #7
    add w2, w0, w1
    sub w2, w2, #1
    cmp w2, #9
    b.ne .Lblock_cache_fail
    mov w0, #708
    ret
.Lblock_cache_fail:
    mov w0, #-1
    ret
    .size BlockCacheArithmeticProbe, .-BlockCacheArithmeticProbe

    .global BlockCacheControlFlowProbe
    .type BlockCacheControlFlowProbe, %function
BlockCacheControlFlowProbe:
    mov w0, #0
    mov w1, #4
.Lcontrol_flow_loop:
    add w0, w0, #3
    subs w1, w1, #1
    b.ne .Lcontrol_flow_loop
    cmp w0, #12
    b.ne .Lcontrol_flow_fail
    mov w0, #711
    ret
.Lcontrol_flow_fail:
    mov w0, #-1
    ret
    .size BlockCacheControlFlowProbe, .-BlockCacheControlFlowProbe

    .global BlockCacheBitBranchProbe
    .type BlockCacheBitBranchProbe, %function
BlockCacheBitBranchProbe:
    mov w2, #0
    cbnz w2, .Lbit_branch_fail
    cbz w2, .Lbit_branch_zero
    b .Lbit_branch_fail
.Lbit_branch_zero:
    mov w0, #712
    tbnz w0, #0, .Lbit_branch_fail
    tbz w0, #0, .Lbit_branch_ok
.Lbit_branch_fail:
    mov w0, #-1
    ret
.Lbit_branch_ok:
    ret
    .size BlockCacheBitBranchProbe, .-BlockCacheBitBranchProbe

    .global BlockCacheCallProbe
    .type BlockCacheCallProbe, %function
BlockCacheCallProbe:
    mov x9, x30
    bl .Lcall_helper
    cmp w0, #713
    b.ne .Lcall_fail
    mov w0, #713
    ret x9
.Lcall_helper:
    mov w0, #713
    ret
.Lcall_fail:
    mov w0, #-1
    ret x9
    .size BlockCacheCallProbe, .-BlockCacheCallProbe
