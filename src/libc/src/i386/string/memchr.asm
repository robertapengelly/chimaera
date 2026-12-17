;******************************************************************************
; @file             memchr.asm
;******************************************************************************
.option     segment:use32
.386

%ifndef     HEX
% define        HEX(y)                  0x##y
%endif

;******************************************************************************
; @function        _memchr
;******************************************************************************
global      _memchr
_memchr:

    push    ebp
    mov     ebp,    esp
    
    push    edi
    
    mov     edi,    dword ptr [ebp + 8]
    mov     eax,    dword ptr [ebp + 12]
    mov     ecx,    dword ptr [ebp + 16]
    
    test    ecx,    ecx
    jz      .L2
    
    cld
    
    repne   scasb
    jne     .L2
    
    dec     edi
    
    mov     eax,    edi
    jmp     .L1

.L2:

    xor     eax,    eax

.L1:

    pop     edi
    pop     ebp
    ret
