;******************************************************************************
; @file             NtQueryFullAttributesFile.asm
;******************************************************************************
.option     segment:use32
.386

%ifndef     HEX
% define        HEX(y)                  0x##y
%endif

%define     STATUS_UNSUCCESSFUL                             HEX (C0000001)
%define     STATUS_NOT_IMPLEMENTED                          HEX (C0000002)
%define     STATUS_ACCESS_VIOLATION                         HEX (C0000005)
%define     STATUS_INVALID_HANDLE                           HEX (C0000008)
%define     STATUS_INVALID_PARAMETER                        HEX (C000000D)
%define     STATUS_NO_MEMORY                                HEX (C0000017)
%define     STATUS_ACCESS_DENIED                            HEX (C0000022)
%define     STATUS_OBJECT_NAME_INVALID                      HEX (C0000033)
%define     STATUS_OBJECT_NAME_NOT_FOUND                    HEX (C0000034)
%define     STATUS_INTEGER_OVERFLOW                         HEX (C0000095)
%define     STATUS_NOT_SUPPORTED                            HEX (C00000BB)
%define     STATUS_NOT_A_DIRECTORY                          HEX (C0000103)
%define     STATUS_NAME_TOO_LONG                            HEX (C0000106)
%define     STATUS_TOO_MANY_OPENED_FILES                    HEX (C000011F)
%define     STATUS_IO_DEVICE_ERROR                          HEX (C0000185)

.code

;******************************************************************************
; @function        _NtQueryFullAttributesFile@8
;******************************************************************************
global      _NtQueryFullAttributesFile@8
_NtQueryFullAttributesFile@8:

    push    ebp
    mov     ebp,    esp
    
    push    edi
    push    esi
    push    ebx
    
    sub     esp,    140
    
    mov     eax,    dword ptr [ebp + 8]
    mov     edi,    dword ptr [ebp + 12]
    
    test    eax,    eax
    je      .check_arguments
    
    test    edi,    edi
    je      .check_arguments
    
    cmp     dword ptr [eax],    23
    ja      .check_arguments_2

.check_arguments:

    mov     esi,    STATUS_INVALID_PARAMETER
    jmp     .done

.check_arguments_2:

    mov     ebx,    dword ptr [eax + 8]
    
    test    ebx,    ebx
    je      .check_arguments
    
    mov     esi,    STATUS_NOT_SUPPORTED
    
    cmp     dword ptr [eax + 4],    0
    jne     .done
    
    cmp     dword ptr [ebx + 4],    0
    je      .check_name
    
    mov     eax,    dword ptr [ebx]
    
    test    ax,    ax
    je      .check_name
    
    test    al,    1
    jne     .check_name
    
    cmp     word ptr [ebx + 2],    ax
    jb      .check_name
    
    shr     ax
    
    movzx   eax,    ax
    mov     dword ptr [ebp - 136],    eax
    
    xor     edx,    edx
    mov     dword ptr [ebp - 112],    edx
    add     eax,    5
    mov     dword ptr [ebp - 116],    eax
    
    push    ecx
    push    ecx
    push    4
    push    12288
    
    lea     eax,    [ebp - 116]
    push    eax
    push    0
    
    lea     eax,    [ebp - 112]
    push    eax
    push    -1
    
    call    _NtAllocateVirtualMemory@24
    mov     esi,    eax
    
    pop     eax
    pop     edx
    
    test    esi,    esi
    jne     .allocate_path
    
    mov     edx,    dword ptr [ebp - 112]
    mov     eax,    dword ptr [ebp - 116]
    
    mov     dword ptr [edx],    eax
    lea     eax,    [edx + 4]
    
    mov     dword ptr [ebp - 140],    eax
    xor     eax,    eax
    
    mov     dword ptr [ebp - 128],    eax

.validate_character:

    mov     ecx,    dword ptr [ebx + 4]
    mov     eax,    dword ptr [ebp - 128]
    
    mov     cx,    word ptr [ecx + eax*2]
    lea     eax,    [ecx - 1]
    
    cmp     ax,    254
    jbe     .copy_path
    
    mov     eax,    dword ptr [ebp - 140]
    call    directory_free

.check_name:

    mov     esi,    STATUS_OBJECT_NAME_INVALID
    jmp     .done

.copy_path:

    cmp     cx,    92
    jne     .copy_path_2
    
    mov     ecx,    47

.copy_path_2:

    mov     eax,    dword ptr [ebp - 128]
    
    mov     byte ptr [edx + 4 + eax],    cl
    inc     dword ptr [ebp - 128]
    
    mov     eax,    dword ptr [ebp - 136]
    
    cmp     dword ptr [ebp - 128],    eax
    jb      .validate_character
    
    mov     byte ptr [edx + 4 + eax],    0
    mov     edx,    HEX (6A)

.stat:

    mov     eax,    edx
    mov     ebx,    dword ptr [ebp - 140]
    
    lea     ecx,    [ebp - 112]
    int     HEX (80)
    
    mov     ebx,    eax
    
    cmp     eax,    -4
    je      .stat
    
    mov     eax,    dword ptr [ebp - 140]
    call    directory_free
    
    test    ebx,    ebx
    jns     .check_size
    
    mov     esi,    STATUS_ACCESS_VIOLATION
    
    cmp     ebx,    -14
    je      .done
    jl      .branch_4
    
    mov     esi,    STATUS_INVALID_HANDLE
    
    cmp     ebx,    -9
    je      .done
    jl      .branch_2
    
    mov     esi,    STATUS_OBJECT_NAME_NOT_FOUND
    
    cmp     ebx,    -2
    je      .done
    
    mov     esi,    STATUS_IO_DEVICE_ERROR
    
    cmp     ebx,    -5
    je      .done
    
    mov     esi,    STATUS_UNSUCCESSFUL
    inc     ebx
    
    jmp     .branch_3

.branch_2:

    cmp     ebx,    -12
    je      .allocate_path
    
    mov     esi,    STATUS_UNSUCCESSFUL
    cmp     ebx,    -13

.branch_3:

    jne     .done
    
    mov     esi,    STATUS_ACCESS_DENIED
    jmp     .done

.branch_4:

    mov     esi,    STATUS_TOO_MANY_OPENED_FILES
    
    cmp     ebx,    -24
    je      .done
    jl      .branch_5
    
    mov     esi,    STATUS_NOT_A_DIRECTORY
    
    cmp     ebx,    -20
    je      .done
    
    mov     esi,    STATUS_UNSUCCESSFUL
    
    cmp     ebx,    -22
    je      .check_arguments
    
    jmp     .done

.branch_5:

    mov     esi,    STATUS_NAME_TOO_LONG
    
    cmp     ebx,    -36
    je      .done
    
    mov     esi,    STATUS_UNSUCCESSFUL
    
    cmp     ebx,    -38
    jne     .done
    
    mov     esi,    STATUS_NOT_IMPLEMENTED
    jmp     .done

.check_size:

    mov     eax,    dword ptr [ebp - 72]
    
    mov     dword ptr [ebp - 140],    eax
    mov     ebx,    dword ptr [ebp - 68]
    
    test    ebx,    ebx
    js      .check_size_2
    
    mov     eax,    dword ptr [ebp - 56]
    mov     edx,    dword ptr [ebp - 52]
    mov     dword ptr [ebp - 136],    eax
    mov     dword ptr [ebp - 132],    edx
    
    cmp     dword ptr [ebp - 132],    4194303
    ja      .check_size_2
    
    xor     eax,    eax
    
    mov     dword ptr [edi],    eax
    mov     dword ptr [edi + 4],    eax
    mov     eax,    dword ptr [ebp - 48]
    mov     edx,    dword ptr [ebp - 44]
    
    add     eax,    -1240428288
    adc     edx,    2
    
    mov     dword ptr [ebp - 128],    eax
    mov     dword ptr [ebp - 124],    edx
    mov     eax,    -1080764955
    mov     ecx,    dword ptr [ebp - 128]
    
    cmp     eax,    ecx
    mov     eax,    214
    sbb     eax,    dword ptr [ebp - 124]
    
    mov     eax,    0
    mov     edx,    0
    
    jc      .access_time
    imul    ecx,    dword ptr [ebp - 124],    10000000
    
    mov     edx,    10000000
    mov     eax,    dword ptr [ebp - 128]
    
    mul     edx
    add     edx,    ecx

.access_time:

    mov     dword ptr [edi + 8],    eax
    mov     dword ptr [edi + 12],    edx
    
    mov     eax,    dword ptr [ebp - 40]
    mov     edx,    dword ptr [ebp - 36]
    
    add     eax,    -1240428288
    adc     edx,    2
    
    mov     dword ptr [ebp - 128],    eax
    mov     dword ptr [ebp - 124],    edx
    
    mov     eax,    -1080764955
    mov     ecx,    dword ptr [ebp - 128]
    
    cmp     eax,    ecx
    mov     eax,    214
    sbb     eax,    dword ptr [ebp - 124]
    
    mov     eax,    0
    mov     edx,    0
    
    jc      .write_time
    imul    ecx,    dword ptr [ebp - 124],    10000000
    
    mov     edx,    10000000
    mov     eax,    dword ptr [ebp - 128]
    
    mul     edx
    add     edx,    ecx

.write_time:

    mov     dword ptr [edi + 16],    eax
    mov     dword ptr [edi + 20],    edx
    
    mov     eax,    dword ptr [ebp - 32]
    mov     edx,    dword ptr [ebp - 28]
    
    add     eax,    -1240428288
    adc     edx,    2
    
    mov     dword ptr [ebp - 128],    eax
    mov     dword ptr [ebp - 124],    edx
    mov     eax,    -1080764955
    mov     ecx,    dword ptr [ebp - 128]
    
    cmp     eax,    ecx
    mov     eax,    214
    sbb     eax,    dword ptr [ebp - 124]
    
    mov     eax,    0
    mov     edx,    0
    
    jc      .change_time
    imul    ecx,    dword ptr [ebp - 124],    10000000
    
    mov     edx,    10000000
    mov     eax,    dword ptr [ebp - 128]
    
    mul     edx
    add     edx,    ecx

.change_time:

    mov     dword ptr [edi + 24],    eax
    mov     dword ptr [edi + 28],    edx
    
    mov     eax,    dword ptr [ebp - 136]
    mov     edx,    dword ptr [ebp - 132]
    
    shld    edx,    eax,    9
    shl     eax,    9
    
    mov     dword ptr [edi + 32],    eax
    mov     dword ptr [edi + 36],    edx
    mov     eax,    dword ptr [ebp - 96]
    mov     edx,    eax
    
    and     edx,    61440
    
    cmp     edx,    16384
    jne     .attributes
    
    xor     ecx,    ecx
    
    mov     dword ptr [ebp - 140],    ecx
    xor     ebx,    ebx

.attributes:

    test    al,    -110
    jne     .normal_attribute
    
    xor     eax,    eax
    
    cmp     edx,    16384
    sete    al
    
    shl     eax,    4
    or      eax,    1
    
    jmp     .file_size

.normal_attribute:

    mov     eax,    128
    
    cmp     edx,    16384
    jne     .file_size
    
    mov     eax,    16

.file_size:

    mov     ecx,    dword ptr [ebp - 140]
    mov     dword ptr [edi + 40],    ecx
    mov     dword ptr [edi + 44],    ebx
    mov     dword ptr [edi + 48],    eax
    jmp     .done

.allocate_path:

    mov     esi,    STATUS_NO_MEMORY
    jmp     .done

.check_size_2:

    mov     esi,    STATUS_INTEGER_OVERFLOW

.done:

    mov     eax,    esi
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
