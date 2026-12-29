;******************************************************************************
; @file             RtlGetCurrentDirectory_U.asm
;******************************************************************************
%ifndef     HEX
% define        HEX(y)                  0x##y
%endif


.code

;******************************************************************************
; @function        RtlGetCurrentDirectory_U
;******************************************************************************
global      RtlGetCurrentDirectory_U
RtlGetCurrentDirectory_U:

    push    r13
    push    r12
    
    mov     r12d,    ecx
    push    rbp
    
    mov     rbp,    rdx
    
    push    rdi
    push    rsi
    push    rbx
    
    mov     ebx,    256
    sub     rsp,    72

.branch_2:

    xor     eax,    eax
    xor     r8d,    r8d
    
    lea     rdx,    [rsp + 56]
    or      rcx,    -1
    
    mov     dword ptr [rsp + 40],    4
    lea     r9,    [rsp + 48]
    
    mov     dword ptr [rsp + 32],    12288
    mov     qword ptr [rsp + 56],    rax
    
    lea     rax,    [rbx + 8]
    
    mov     qword ptr [rsp + 48],    rax
    call    NtAllocateVirtualMemory
    
    test    eax,    eax
    jne     .allocate_path
    
    mov     rdx,    qword ptr [rsp + 56]
    mov     rax,    qword ptr [rsp + 48]
    
    mov     r8d,    HEX (4F)
    mov     qword ptr [rdx],    rax
    
    lea     rdi,    [rdx + 8]

.getcwd:

    mov     eax,    r8d
    mov     rsi,    rbx
    syscall
    
    mov     r13d,    eax
    
    cmp     eax,    -4
    je      .getcwd
    
    test    eax,    eax
    jns     .path_length
    
    call    directory_free
    
    cmp     r13d,    -34
    jne     .allocate_path
    
    cmp     rbx,    1073741823
    jbe     .grow_buffer

.allocate_path:

    xor     ebx,    ebx
    jmp     .done

.grow_buffer:

    add     rbx,    rbx
    jmp     .branch_2

.path_length:

    xor     eax,    eax

.path_length_2:

    cmp     rbx,    rax
    je      .validate_path_2
    
    cmp     byte ptr [rdi + rax],    0
    je      .validate_path
    
    inc     rax
    jmp     .path_length_2

.validate_path:

    test    rax,    rax
    je      .validate_path_2
    
    cmp     byte ptr [rdx + 8],    47
    je      .check_buffer

.validate_path_2:

    call    directory_free
    jmp     .allocate_path

.check_buffer:

    lea     ebx,    [rax + 2 + rax]
    
    cmp     r12d,    ebx
    jb      .check_buffer_2
    
    xor     edx,    edx
    
    test    rbp,    rbp
    jne     .copy_path

.check_buffer_2:

    call    directory_free
    jmp     .done

.copy_path:

    mov     r8b,    byte ptr [rdi + rdx]
    mov     ecx,    92
    
    cmp     r8b,    47
    je      .copy_path_2
    
    movzx   ecx,    r8b

.copy_path_2:

    mov     word ptr [rbp + 0 + rdx*2],    cx
    inc     rdx
    
    cmp     rax,    rdx
    jnb     .copy_path
    
    call    directory_free
    sub     ebx,    2

.done:

    add     rsp,    72
    mov     eax,    ebx
    pop     rbx
    pop     rsi
    pop     rdi
    pop     rbp
    pop     r12
    pop     r13
    ret

;******************************************************************************
; @function        directory_free
;******************************************************************************
directory_free:

    test    rdi,    rdi
    je      .branch
    
    sub     rsp,    40
    lea     rax,    [rdi - 8]
    
    mov     r9d,    16384
    or      rcx,    -1
    
    mov     qword ptr [rsp + 8],    rax
    mov     rax,    qword ptr [rdi - 8]
    
    lea     rdx,    [rsp + 8]
    sub     rsp,    32
    
    mov     qword ptr [rsp + 56],    rax
    lea     r8,    [rsp + 56]
    
    call    NtFreeVirtualMemory
    
    add     rsp,    72
    ret

.branch:

    ret
