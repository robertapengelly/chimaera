;******************************************************************************
; @file             RtlGetCurrentDirectory_U.asm
;******************************************************************************
.option     segment:use32
.386

%ifndef     HEX
% define        HEX(y)                  0x##y
%endif


.code

;******************************************************************************
; @function        _RtlGetCurrentDirectory_U@8
;******************************************************************************
global      _RtlGetCurrentDirectory_U@8
_RtlGetCurrentDirectory_U@8:

    push    ebp
    mov     ebp,    esp
    
    push    edi
    push    esi
    push    ebx
    
    sub     esp,    44
    mov     edi,    256

.branch_2:

    xor     eax,    eax
    
    mov     dword ptr [ebp - 28],    eax
    lea     eax,    [edi + 4]
    
    mov     dword ptr [ebp - 32],    eax
    
    push    edx
    push    edx
    push    4
    push    12288
    
    lea     eax,    [ebp - 32]
    
    push    eax
    push    0
    
    lea     eax,    [ebp - 28]
    
    push    eax
    push    -1
    call    _NtAllocateVirtualMemory@24
    
    mov     dword ptr [ebp - 44],    eax
    pop     ecx
    pop     ebx
    
    test    eax,    eax
    jne     .allocate_path
    
    mov     edx,    dword ptr [ebp - 28]
    mov     eax,    dword ptr [ebp - 32]
    
    mov     dword ptr [edx],    eax
    lea     ebx,    [edx + 4]

.getcwd:

    mov     eax,    HEX (B7)
    mov     ecx,    edi
    int     HEX (80)
    
    mov     esi,    eax
    
    cmp     eax,    -4
    je      .getcwd
    
    test    eax,    eax
    jns     .path_length
    
    mov     eax,    ebx
    call    directory_free
    
    cmp     esi,    -34
    jne     .allocate_path
    
    cmp     edi,    1073741823
    jbe     .grow_buffer

.allocate_path:

    xor     edi,    edi
    jmp     .done

.grow_buffer:

    add     edi,    edi
    jmp     .branch_2

.path_length:

    xor     eax,    eax

.path_length_2:

    cmp     edi,    eax
    je      .validate_path_2
    
    cmp     byte ptr [ebx + eax],    0
    je      .validate_path
    
    inc     eax
    jmp     .path_length_2

.validate_path:

    test    eax,    eax
    je      .validate_path_2
    
    cmp     byte ptr [edx + 4],    47
    je      .check_buffer

.validate_path_2:

    mov     eax,    ebx
    call    directory_free
    
    jmp     .allocate_path

.check_buffer:

    lea     esi,    [eax + 1]
    
    add     esi,    esi
    mov     edi,    esi
    
    cmp     dword ptr [ebp + 12],    0
    je      .check_buffer_2
    
    cmp     dword ptr [ebp + 8],    esi
    jnb     .copy_path

.check_buffer_2:

    mov     eax,    ebx
    call    directory_free
    
    jmp     .done

.copy_path:

    mov     edx,    dword ptr [ebp - 44]
    mov     dl,    byte ptr [ebx + edx]
    mov     ecx,    92
    
    cmp     dl,    47
    je      .copy_path_2
    
    movzx   ecx,    dl

.copy_path_2:

    mov     edx,    dword ptr [ebp + 12]
    mov     edi,    dword ptr [ebp - 44]
    
    mov     word ptr [edx + edi*2],    cx
    inc     dword ptr [ebp - 44]
    
    mov     ecx,    dword ptr [ebp - 44]
    
    cmp     eax,    ecx
    jnb     .copy_path
    
    mov     eax,    ebx
    call    directory_free
    
    lea     edi,    [esi - 2]

.done:

    mov     eax,    edi
    lea     esp,    [ebp - 12]
    pop     ebx
    pop     esi
    pop     edi
    pop     ebp
    ret     8

;******************************************************************************
; @function        directory_free
;******************************************************************************
directory_free:

    test    eax,    eax
    je      .branch
    
    push    ebp
    
    mov     ebp,    esp
    sub     esp,    40
    
    lea     edx,    [eax - 4]
    
    mov     dword ptr [ebp - 28],    edx
    mov     eax,    dword ptr [eax - 4]
    mov     dword ptr [ebp - 12],    eax
    
    push    16384
    lea     eax,    [ebp - 12]
    
    push    eax
    lea     eax,    [ebp - 28]
    
    push    eax
    push    -1
    call    _NtFreeVirtualMemory@16
    
    leave
    ret

.branch:

    ret
