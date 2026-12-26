; Each function of Windows' d3d9.dll: find the real one on first use, then jump to it with every argument as it came.
extrn g_real:qword
extrn ResolveReal:proc
.code
forward macro name, index
name proc
    mov rax, qword ptr [g_real + index * 8]
    test rax, rax
    jz @F
    jmp rax
@@:
    mov eax, index
    jmp resolve_and_go
name endp
endm
resolve_and_go proc frame
    push rcx
    .pushreg rcx
    push rdx
    .pushreg rdx
    push r8
    .pushreg r8
    push r9
    .pushreg r9
    sub rsp, 68h
    .allocstack 68h
    .endprolog
    movdqu [rsp + 20h], xmm0
    movdqu [rsp + 30h], xmm1
    movdqu [rsp + 40h], xmm2
    movdqu [rsp + 50h], xmm3
    mov ecx, eax
    call ResolveReal
    movdqu xmm0, [rsp + 20h]
    movdqu xmm1, [rsp + 30h]
    movdqu xmm2, [rsp + 40h]
    movdqu xmm3, [rsp + 50h]
    add rsp, 68h
    pop r9
    pop r8
    pop rdx
    pop rcx
    jmp rax
resolve_and_go endp
forward p_BeginEvent, 0
forward p_EndEvent, 1
forward p_GetStatus, 2
forward p_QueryRepeatFrame, 3
forward p_SetMarker, 4
forward p_SetOptions, 5
forward p_SetRegion, 6
forward p_DebugSetLevel, 7
forward p_DebugSetMute, 8
forward p_MaximizedShim, 9
forward p_Create9, 10
forward p_Create9Ex, 11
forward p_Create9On12, 12
forward p_Create9On12Ex, 13
forward p_ShaderValidatorCreate9, 14
forward p_PSGPError, 15
forward p_PSGPSampleTexture, 16
end
