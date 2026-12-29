;******************************************************************************
; @file             NtQueryFullAttributesFile.asm
;******************************************************************************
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
; @function        NtQueryFullAttributesFile
;******************************************************************************
global      NtQueryFullAttributesFile
NtQueryFullAttributesFile:

    push    r13
    push    r12
    push    rbp
    push    rdi
    push    rsi
    push    rbx
    
    sub     rsp,    152
    
    test    rcx,    rcx
    je      .check_arguments
    
    mov     r12,    rdx
    
    test    rdx,    rdx
    je      .check_arguments
    
    cmp     dword ptr [rcx],    47
    ja      .check_arguments_2

.check_arguments:

    mov     ebx,    STATUS_INVALID_PARAMETER
    jmp     .done

.check_arguments_2:

    mov     r13,    qword ptr [rcx + 16]
    
    test    r13,    r13
    je      .check_arguments
    
    cmp     qword ptr [rcx + 8],    0
    
    mov     ebx,    STATUS_NOT_SUPPORTED
    jne     .done
    
    cmp     qword ptr [r13 + 8],    0
    je      .check_name
    
    mov     eax,    dword ptr [r13 + 0]
    
    test    ax,    ax
    je      .check_name
    
    test    al,    1
    jne     .check_name
    
    cmp     word ptr [r13 + 2],    ax
    jb      .check_name
    
    shr     ax
    
    mov     dword ptr [rsp + 40],    4
    xor     ecx,    ecx
    xor     r8d,    r8d
    mov     dword ptr [rsp + 32],    12288
    
    movzx   ebp,    ax
    
    lea     rsi,    [rsp + 56]
    lea     r9,    [rsp + 48]
    
    mov     qword ptr [rsp + 56],    rcx
    lea     rax,    [rbp + 9]
    
    mov     rdx,    rsi
    or      rcx,    -1
    
    mov     qword ptr [rsp + 48],    rax
    call    NtAllocateVirtualMemory
    
    mov     ebx,    eax
    
    test    eax,    eax
    jne     .allocate_path
    
    mov     rdx,    qword ptr [rsp + 56]
    mov     rax,    qword ptr [rsp + 48]
    
    lea     rdi,    [rdx + 8]
    
    mov     qword ptr [rdx],    rax
    xor     eax,    eax

.validate_character:

    mov     rcx,    qword ptr [r13 + 8]
    mov     cx,    word ptr [rcx + rax*2]
    
    lea     r8d,    [rcx - 1]
    
    cmp     r8w,    254
    jbe     .copy_path
    
    call    directory_free

.check_name:

    mov     ebx,    STATUS_OBJECT_NAME_INVALID
    jmp     .done

.copy_path:

    cmp     cx,    92
    jne     .copy_path_2
    
    mov     ecx,    47

.copy_path_2:

    mov     byte ptr [rdx + 8 + rax],    cl
    inc     rax
    
    cmp     rax,    rbp
    jb      .validate_character
    
    mov     byte ptr [rdx + 8 + rbp],    0
    mov     edx,    HEX (04)

.stat:

    mov     eax,    edx
    syscall
    
    mov     ebp,    eax
    
    cmp     eax,    -4
    je      .stat
    
    call    directory_free
    
    test    ebp,    ebp
    jns     .check_size
    
    mov     ebx,    STATUS_ACCESS_VIOLATION
    
    cmp     ebp,    -14
    je      .done
    jl      .branch_4
    
    mov     ebx,    STATUS_INVALID_HANDLE
    
    cmp     ebp,    -9
    je      .done
    jl      .branch_2
    
    mov     ebx,    STATUS_OBJECT_NAME_NOT_FOUND
    
    cmp     ebp,    -2
    je      .done
    
    mov     ebx,    STATUS_IO_DEVICE_ERROR
    
    cmp     ebp,    -5
    je      .done
    
    mov     ebx,    STATUS_UNSUCCESSFUL
    inc     ebp
    
    jmp     .branch_3

.branch_2:

    cmp     ebp,    -12
    je      .allocate_path
    
    mov     ebx,    STATUS_UNSUCCESSFUL
    cmp     ebp,    -13

.branch_3:

    jne     .done
    
    mov     ebx,    STATUS_ACCESS_DENIED
    jmp     .done

.branch_4:

    mov     ebx,    STATUS_TOO_MANY_OPENED_FILES
    
    cmp     ebp,    -24
    je      .done
    jl      .branch_5
    
    mov     ebx,    STATUS_NOT_A_DIRECTORY
    
    cmp     ebp,    -20
    je      .done
    
    mov     ebx,    STATUS_UNSUCCESSFUL
    
    cmp     ebp,    -22
    je      .check_arguments
    
    jmp     .done

.branch_5:

    mov     ebx,    STATUS_NAME_TOO_LONG
    
    cmp     ebp,    -36
    je      .done
    
    mov     ebx,    STATUS_UNSUCCESSFUL
    
    cmp     ebp,    -38
    jne     .done
    
    mov     ebx,    STATUS_NOT_IMPLEMENTED
    jmp     .done

.check_size:

    mov     rcx,    qword ptr [rsp + 96]
    
    test    rcx,    rcx
    js      .check_size_2
    
    mov     rdx,    18014398509481983
    mov     rax,    qword ptr [rsp + 112]
    
    cmp     rdx,    rax
    jb      .check_size_2
    
    mov     r9,    922337203685
    
    xor     edx,    edx
    xor     r8d,    r8d
    
    mov     qword ptr [r12],    rdx
    mov     edx,    45486225
    
    shl     rdx,    8
    add     rdx,    qword ptr [rsp + 120]
    
    cmp     r9,    rdx
    jb      .check_filetime
    
    imul    r8,    rdx,    10000000

.check_filetime:

    mov     edx,    45486225
    mov     qword ptr [r12 + 8],    r8
    
    xor     r8d,    r8d
    mov     r9,    922337203685
    
    shl     rdx,    8
    add     rdx,    qword ptr [rsp + 128]
    
    cmp     r9,    rdx
    jb      .check_filetime_2
    
    imul    r8,    rdx,    10000000

.check_filetime_2:

    mov     edx,    45486225
    mov     qword ptr [r12 + 16],    r8
    
    xor     r8d,    r8d
    mov     r9,    922337203685
    
    shl     rdx,    8
    add     rdx,    qword ptr [rsp + 136]
    
    cmp     r9,    rdx
    jb      .file_size
    
    imul    r8,    rdx,    10000000

.file_size:

    shl     rax,    9
    
    mov     qword ptr [r12 + 24],    r8
    xor     edx,    edx
    
    mov     qword ptr [r12 + 32],    rax
    mov     eax,    dword ptr [rsp + 72]
    
    mov     r8d,    eax
    and     r8d,    61440
    
    cmp     r8d,    16384
    jne     .attributes
    
    xor     ecx,    ecx
    mov     edx,    16

.attributes:

    test    al,    -110
    jne     .normal_attribute
    
    mov     eax,    edx
    or      eax,    1

.branch_6:

    mov     qword ptr [r12 + 40],    rcx
    mov     dword ptr [r12 + 48],    eax
    
    jmp     .done

.normal_attribute:

    mov     eax,    128
    
    test    edx,    edx
    je      .branch_6
    
    mov     eax,    16
    jmp     .branch_6

.allocate_path:

    mov     ebx,    STATUS_NO_MEMORY
    jmp     .done

.check_size_2:

    mov     ebx,    STATUS_INTEGER_OVERFLOW

.done:

    add     rsp,    152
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
