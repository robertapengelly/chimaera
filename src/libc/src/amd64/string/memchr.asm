;******************************************************************************
; @file             memchr.asm
;******************************************************************************
%ifndef     HEX
% define        HEX(y)                  0x##y
%endif

;******************************************************************************
; @function        memchr
;******************************************************************************
global      memchr
memchr:

    push    rdi
    
    mov     rdi,    rcx
    mov     eax,    edx
    mov     rcx,    r8
    
    test    rcx,    rcx
    jz      .L2
    
    cld
    
    repne   scasb
    jne     .L2
    
    dec     rdi
    
    mov     rax,    rdi
    jmp     .L1

.L2:

    xor     eax,    eax

.L1:

    pop     rdi
    ret
