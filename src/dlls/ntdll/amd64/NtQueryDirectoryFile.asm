;******************************************************************************
; @file             NtQueryDirectoryFile.asm
;******************************************************************************
%ifndef     HEX
% define        HEX(y)                  0x##y
%endif

%define     STATUS_BUFFER_OVERFLOW                          HEX (80000005)
%define     STATUS_NO_MORE_FILES                            HEX (80000006)
%define     STATUS_UNSUCCESSFUL                             HEX (C0000001)
%define     STATUS_NOT_IMPLEMENTED                          HEX (C0000002)
%define     STATUS_INVALID_INFO_CLASS                       HEX (C0000003)
%define     STATUS_INFO_LENGTH_MISMATCH                     HEX (C0000004)
%define     STATUS_ACCESS_VIOLATION                         HEX (C0000005)
%define     STATUS_INVALID_HANDLE                           HEX (C0000008)
%define     STATUS_INVALID_PARAMETER                        HEX (C000000D)
%define     STATUS_NO_SUCH_FILE                             HEX (C000000F)
%define     STATUS_NO_MEMORY                                HEX (C0000017)
%define     STATUS_ACCESS_DENIED                            HEX (C0000022)
%define     STATUS_OBJECT_NAME_NOT_FOUND                    HEX (C0000034)
%define     STATUS_NOT_SUPPORTED                            HEX (C00000BB)
%define     STATUS_NOT_A_DIRECTORY                          HEX (C0000103)
%define     STATUS_NAME_TOO_LONG                            HEX (C0000106)
%define     STATUS_TOO_MANY_OPENED_FILES                    HEX (C000011F)
%define     STATUS_IO_DEVICE_ERROR                          HEX (C0000185)

.code

;******************************************************************************
; @function        NtQueryDirectoryFile
;******************************************************************************
global      NtQueryDirectoryFile
NtQueryDirectoryFile:

    push    r15
    push    r14
    push    r13
    push    r12
    push    rbp
    push    rdi
    push    rsi
    push    rbx
    
    sub     rsp,    136
    
    mov     bl,    byte ptr [rsp + 272]
    mov     r12,    qword ptr [rsp + 240]
    
    mov     qword ptr [rsp + 208],    rcx
    
    mov     r15,    qword ptr [rsp + 248]
    mov     rdi,    qword ptr [rsp + 280]
    
    mov     byte ptr [rsp + 63],    bl
    mov     eax,    dword ptr [rsp + 288]
    
    test    r12,    r12
    je      .validate_io
    
    or      r8,    r9
    xor     r14d,    r14d
    
    or      rdx,    r8
    
    mov     qword ptr [r12 + 8],    r14
    je      .check_class
    
    mov     eax,    STATUS_NOT_SUPPORTED
    mov     ebp,    STATUS_NOT_SUPPORTED
    
    mov     qword ptr [r12],    rax
    jmp     .done_2

.check_class:

    cmp     dword ptr [rsp + 264],    12
    je      .check_length
    
    mov     eax,    STATUS_INVALID_INFO_CLASS
    mov     ebp,    STATUS_INVALID_INFO_CLASS
    
    mov     qword ptr [r12],    rax
    jmp     .done_2

.check_length:

    test    r15,    r15
    sete    cl
    
    cmp     dword ptr [rsp + 256],    11
    setbe   dl
    
    or      cl,    dl
    
    mov     byte ptr [rsp + 62],    cl
    je      .check_handle
    
    mov     eax,    STATUS_INFO_LENGTH_MISMATCH
    mov     ebp,    STATUS_INFO_LENGTH_MISMATCH
    mov     qword ptr [r12],    rax
    
    jmp     .done_2

.check_handle:

    cmp     qword ptr [rsp + 208],    2147483647
    
    mov     rbx,    qword ptr directory_searches
    jbe     .find_search_2
    
    mov     eax,    STATUS_INVALID_HANDLE
    mov     ebp,    STATUS_INVALID_HANDLE
    
    mov     qword ptr [r12],    rax
    jmp     .done_2

.find_search:

    mov     rcx,    qword ptr [rsp + 208]
    
    cmp     qword ptr [rbx + 8],    rcx
    je      .rewind
    
    mov     rbx,    qword ptr [rbx]

.find_search_2:

    test    rbx,    rbx
    jne     .find_search
    
    jmp     .check_pattern

.rewind:

    mov     r8,    rbx
    mov     r9,    rbx
    
    test    al,    al
    jne     .rewind_2
    
    jmp     .check_record_length

.check_pattern:

    test    rdi,    rdi
    je      .branch_2
    
    mov     esi,    dword ptr [rdi]
    
    test    esi,    1
    jne     .check_pattern_2
    
    cmp     word ptr [rdi + 2],    si
    jb      .check_pattern_2
    
    test    si,    si
    je      .check_pattern_3
    
    cmp     qword ptr [rdi + 8],    0
    jne     .check_pattern_3

.check_pattern_2:

    mov     eax,    STATUS_INVALID_PARAMETER
    mov     qword ptr [r12],    rax

.validate_io:

    mov     ebp,    STATUS_INVALID_PARAMETER
    jmp     .done_2

.check_pattern_3:

    shr     si
    
    movzx   esi,    si
    jmp     .branch_3

.branch_2:

    xor     esi,    esi

.branch_3:

    lea     rax,    [rsi + rsi]
    
    xor     r13d,    r13d
    xor     r8d,    r8d
    
    or      rcx,    -1
    add     rax,    1080
    
    lea     rdx,    [rsp + 120]
    lea     r9,    [rsp + 112]
    
    mov     dword ptr [rsp + 40],    4
    mov     dword ptr [rsp + 32],    12288
    
    mov     qword ptr [rsp + 120],    r13
    mov     qword ptr [rsp + 112],    rax
    
    call    NtAllocateVirtualMemory
    
    test    eax,    eax
    je      .branch_4
    
    mov     eax,    STATUS_NO_MEMORY
    mov     ebp,    STATUS_NO_MEMORY
    
    mov     qword ptr [r12],    rax
    jmp     .done_2

.branch_4:

    mov     rax,    qword ptr [rsp + 120]
    mov     rcx,    qword ptr [rsp + 208]
    
    xor     ebp,    ebp
    
    mov     rdx,    qword ptr [rsp + 112]
    mov     qword ptr [rax + 16],    rcx
    
    lea     r8,    [rax + 8]
    xor     ecx,    ecx
    
    mov     qword ptr [rax],    rdx
    mov     qword ptr [rax + 24],    rbp
    mov     qword ptr [rax + 32],    rbp
    mov     qword ptr [rax + 40],    rsi
    
    test    rsi,    rsi
    je      .init_search
    
    lea     rcx,    [rax + 1080]

.init_search:

    mov     qword ptr [rax + 48],    rcx
    xor     edx,    edx

.copy_pattern:

    cmp     rsi,    rdx
    je      .link_search
    
    mov     r9,    qword ptr [rdi + 8]
    mov     r9w,    word ptr [r9 + rdx*2]
    
    mov     word ptr [rcx + rdx*2],    r9w
    inc     rdx
    
    jmp     .copy_pattern

.link_search:

    mov     rdx,    qword ptr directory_searches
    mov     byte ptr [rsp + 62],    1
    mov     qword ptr directory_searches,    r8
    mov     qword ptr [rax + 8],    rdx

.rewind_2:

    mov     r9d,    HEX (08)

.rewind_3:

    xor     esi,    esi
    
    mov     edi,    dword ptr [rsp + 208]
    mov     eax,    r9d
    mov     edx,    esi
    syscall
    
    mov     edi,    eax
    
    cmp     eax,    -4
    je      .rewind_3
    
    test    eax,    eax
    jns     .reset_search
    
    call    directory_status
    mov     ebp,    eax
    
    test    rbx,    rbx
    jne     .done
    
    jmp     .cleanup_2

.reset_search:

    xor     r11d,    r11d
    mov     r9,    rbx
    mov     rbx,    r8
    
    mov     qword ptr [r8 + 16],    r11
    mov     qword ptr [r8 + 24],    r11

.check_record_length:

    lea     rax,    [rbx + 48]
    
    xor     ebp,    ebp
    xor     r8d,    r8d
    
    mov     qword ptr [rsp + 64],    rax

.next_record:

    mov     r14,    qword ptr [rbx + 16]
    mov     rdi,    qword ptr [rbx + 24]
    
    cmp     r14,    rdi
    jne     .check_record
    
    mov     r10d,    HEX (D9)
    lea     rsi,    [rbx + 48]

.read_entries:

    mov     rdi,    qword ptr [rbx + 8]
    mov     eax,    r10d
    mov     edx,    1024
    syscall
    
    movsx   rdi,    eax
    
    cmp     edi,    -4
    je      .read_entries
    
    test    edi,    edi
    jg      .reset_buffer
    
    test    rbp,    rbp
    jne     .return_entries
    
    test    edi,    edi
    je      .read_result
    
    call    directory_status
    
    mov     ebp,    eax
    jmp     .cleanup

.read_result:

    mov     ebp,    STATUS_NO_MORE_FILES
    
    test    r9,    r9
    jne     .cleanup
    
    mov     ebp,    STATUS_NO_SUCH_FILE
    jmp     .cleanup

.reset_buffer:

    cmp     edi,    1024
    jbe     .reset_buffer_3

.reset_buffer_2:

    mov     ebp,    STATUS_IO_DEVICE_ERROR
    jmp     .cleanup

.reset_buffer_3:

    xor     r10d,    r10d
    mov     qword ptr [rbx + 24],    rdi
    
    xor     r14d,    r14d
    mov     qword ptr [rbx + 16],    r10

.check_record:

    sub     rdi,    r14
    
    cmp     rdi,    19
    jbe     .reset_buffer_2
    
    mov     rax,    qword ptr [rsp + 64]
    lea     r10,    [rax + r14]
    
    movzx   ecx,    word ptr [r10 + 16]
    
    cmp     rcx,    19
    jbe     .reset_buffer_2
    
    cmp     rdi,    rcx
    jb      .reset_buffer_2
    
    lea     rax,    [rcx - 19]
    xor     r13d,    r13d

.name_length:

    cmp     byte ptr [r10 + 19 + r13],    0
    je      .name_length_2
    
    inc     r13
    
    cmp     r13,    rax
    jb      .name_length

.name_length_2:

    test    r13,    r13
    je      .reset_buffer_2
    
    cmp     r13,    rax
    je      .reset_buffer_2
    
    mov     r11,    qword ptr [rbx + 40]
    
    test    r11,    r11
    je      .check_buffer
    
    lea     rax,    [r10 + 19]
    
    mov     rdx,    qword ptr [rbx + 32]
    mov     rsi,    r11
    mov     qword ptr [rsp + 104],    r9
    mov     rdi,    rax
    mov     qword ptr [rsp + 96],    r8
    mov     qword ptr [rsp + 88],    rcx
    mov     qword ptr [rsp + 80],    r10
    mov     qword ptr [rsp + 48],    rax
    mov     qword ptr [rsp + 72],    r11
    call    directory_match
    
    mov     r10,    qword ptr [rsp + 80]
    mov     rcx,    qword ptr [rsp + 88]
    
    test    eax,    eax
    
    mov     r8,    qword ptr [rsp + 96]
    mov     r9,    qword ptr [rsp + 104]
    
    jne     .check_buffer
    
    cmp     rdx,    1
    jbe     .skip_record
    
    mov     r11,    qword ptr [rsp + 72]
    lea     rax,    [rdx + rdx]
    
    cmp     word ptr [r11 - 4 + rdx*2],    46
    jne     .skip_record
    
    cmp     word ptr [r11 - 2 + rax],    42
    jne     .skip_record
    
    mov     rdi,    qword ptr [rsp + 48]
    sub     rdx,    2
    
    mov     rsi,    r11
    mov     qword ptr [rsp + 96],    r9
    mov     qword ptr [rsp + 88],    r8
    mov     qword ptr [rsp + 80],    rcx
    mov     qword ptr [rsp + 72],    r10
    call    directory_match
    
    mov     r10,    qword ptr [rsp + 72]
    mov     rcx,    qword ptr [rsp + 80]
    
    test    eax,    eax
    
    mov     r8,    qword ptr [rsp + 88]
    mov     r9,    qword ptr [rsp + 96]
    
    je      .skip_record

.check_buffer:

    lea     rax,    [rbp + 7]
    
    mov     edx,    dword ptr [rsp + 256]
    lea     r11,    [r13 + 6]
    
    and     rax,    -8
    add     r11,    r11
    
    cmp     rdx,    rax
    jnb     .check_buffer_2
    
    jmp     .return_entries

.skip_record:

    add     r14,    rcx
    mov     rdx,    r8
    mov     qword ptr [rbx + 16],    r14

.skip_record_2:

    mov     r8,    rdx
    jmp     .next_record

.check_buffer_2:

    mov     rsi,    rdx
    sub     rsi,    rax
    
    cmp     rsi,    r11
    jnb     .align_entries
    
    test    rbp,    rbp
    jne     .return_entries
    
    test    r9,    r9
    jne     .buffer_full
    
    xor     r9d,    r9d
    add     r13d,    r13d
    
    mov     rax,    rdx
    mov     qword ptr [r15],    r9
    
    shr     rax
    
    mov     dword ptr [r15 + 8],    r13d
    lea     rdx,    [rax - 6]

.copy_partial_name:

    cmp     rbp,    rdx
    jnb     .buffer_overflow
    
    movzx   ecx,    byte ptr [r10 + 19 + rbp]
    
    mov     word ptr [r15 + 12 + rbp*2],    cx
    inc     rbp
    
    jmp     .copy_partial_name

.buffer_overflow:

    add     rax,    rax
    
    mov     ebp,    STATUS_BUFFER_OVERFLOW
    mov     qword ptr [r12 + 8],    rax
    
    jmp     .cleanup

.align_entries:

    cmp     rbp,    rax
    jnb     .link_record
    
    mov     byte ptr [r15 + rbp],    0
    inc     rbp
    
    jmp     .align_entries

.link_record:

    lea     rdx,    [r15 + rax]
    
    test    r8,    r8
    je      .write_record
    
    mov     rsi,    rdx
    sub     rsi,    r8
    
    mov     dword ptr [r8],    esi

.write_record:

    xor     r8d,    r8d
    
    mov     qword ptr [rdx],    r8
    lea     r8d,    [r13 + r13]
    
    mov     dword ptr [rdx + 8],    r8d
    xor     r8d,    r8d

.copy_name:

    movzx   ebp,    byte ptr [r10 + 19 + r8]
    
    mov     word ptr [rdx + 12 + r8*2],    bp
    inc     r8
    
    cmp     r8,    r13
    jb      .copy_name
    
    add     qword ptr [rbx + 16],    rcx
    
    cmp     byte ptr [rsp + 63],    0
    lea     rbp,    [r11 + rax]
    
    je      .skip_record_2

.return_entries:

    mov     qword ptr [r12 + 8],    rbp

.buffer_full:

    xor     ebp,    ebp

.cleanup:

    test    ebp,    ebp
    je      .done
    
    cmp     byte ptr [rsp + 62],    0
    je      .done
    
    cmp     ebp,    STATUS_BUFFER_OVERFLOW
    je      .done
    
    cmp     ebp,    STATUS_NO_SUCH_FILE
    je      .done

.cleanup_2:

    mov     rcx,    qword ptr [rsp + 208]
    call    __directory_close

.done:

    mov     eax,    ebp
    mov     qword ptr [r12],    rax

.done_2:

    add     rsp,    136
    mov     eax,    ebp
    pop     rbx
    pop     rsi
    pop     rdi
    pop     rbp
    pop     r12
    pop     r13
    pop     r14
    pop     r15
    ret

;******************************************************************************
; @function        directory_status
;******************************************************************************
directory_status:

    mov     eax,    STATUS_ACCESS_VIOLATION
    
    cmp     edi,    -14
    je      .map_error_5
    jl      .map_error_3
    
    mov     eax,    STATUS_INVALID_HANDLE
    
    cmp     edi,    -9
    je      .map_error_5
    jl      .map_error
    
    mov     eax,    STATUS_OBJECT_NAME_NOT_FOUND
    
    cmp     edi,    -2
    je      .map_error_5
    
    mov     eax,    STATUS_IO_DEVICE_ERROR
    
    cmp     edi,    -5
    je      .map_error_5
    
    mov     eax,    STATUS_UNSUCCESSFUL
    inc     edi
    
    jmp     .map_error_2

.map_error:

    mov     eax,    STATUS_NO_MEMORY
    
    cmp     edi,    -12
    je      .map_error_5
    
    mov     eax,    STATUS_UNSUCCESSFUL
    cmp     edi,    -13

.map_error_2:

    jne     .map_error_5
    
    mov     eax,    STATUS_ACCESS_DENIED
    ret

.map_error_3:

    mov     eax,    STATUS_TOO_MANY_OPENED_FILES
    
    cmp     edi,    -24
    je      .map_error_5
    jl      .map_error_4
    
    mov     eax,    STATUS_NOT_A_DIRECTORY
    
    cmp     edi,    -20
    je      .map_error_5
    
    mov     eax,    STATUS_UNSUCCESSFUL
    
    cmp     edi,    -22
    jne     .map_error_5
    
    mov     eax,    STATUS_INVALID_PARAMETER
    ret

.map_error_4:

    mov     eax,    STATUS_NAME_TOO_LONG
    
    cmp     edi,    -36
    je      .map_error_5
    
    mov     eax,    STATUS_UNSUCCESSFUL
    
    cmp     edi,    -38
    jne     .map_error_5
    
    mov     eax,    STATUS_NOT_IMPLEMENTED

.map_error_5:

    ret

;******************************************************************************
; @function        directory_match
;******************************************************************************
directory_match:

    mov     r9,    rdi
    or      r10,    -1
    
    xor     r11d,    r11d
    xor     eax,    eax
    xor     edi,    edi

.match_star:

    movzx   ecx,    byte ptr [r9 + rdi]
    
    test    cl,    cl
    je      .trailing_star_2
    
    cmp     rax,    rdx
    jnb     .retry_match
    
    mov     r8w,    word ptr [rsi + rax*2]
    
    cmp     r8w,    42
    jne     .match_character
    
    mov     r10,    rax
    mov     r11,    rdi
    
    inc     rax
    jmp     .match_star

.match_character:

    cmp     r8w,    63
    jne     .match
    
    inc     rax
    inc     rdi
    
    jmp     .match_star

.retry_match:

    cmp     r10,    -1
    je      .retry_match_2
    
    lea     rdi,    [r11 + 1]
    lea     rax,    [r10 + 1]
    
    mov     r11,    rdi
    jmp     .match_star

.trailing_star:

    cmp     word ptr [rsi + rax*2],    42
    jne     .match_result
    
    inc     rax

.trailing_star_2:

    cmp     rax,    rdx
    jb      .trailing_star

.match_result:

    cmp     rax,    rdx
    sete    al
    
    movzx   eax,    al
    ret

.retry_match_2:

    xor     eax,    eax
    ret

.match:

    push    rbx

.uppercase:

    lea     ebx,    [r8 - 97]
    
    cmp     bx,    25
    ja      .uppercase_2
    
    sub     r8d,    32

.uppercase_2:

    lea     ebx,    [rcx - 97]
    
    cmp     bx,    25
    ja      .match_character_2
    
    sub     ecx,    32

.match_character_2:

    cmp     cx,    r8w
    jne     .retry_match_3

.match_character_3:

    inc     rax
    inc     rdi
    
    jmp     .match_star_3

.match_star_2:

    mov     r8w,    word ptr [rsi + rax*2]
    
    cmp     r8w,    42
    jne     .match_character_4
    
    mov     r10,    rax
    mov     r11,    rdi
    
    inc     rax

.match_star_3:

    movzx   ecx,    byte ptr [r9 + rdi]
    
    test    cl,    cl
    je      .trailing_star_4
    
    cmp     rax,    rdx
    jb      .match_star_2

.retry_match_3:

    cmp     r10,    -1
    je      .retry_match_4
    
    lea     rdi,    [r11 + 1]
    lea     rax,    [r10 + 1]
    
    mov     r11,    rdi
    jmp     .match_star_3

.match_character_4:

    cmp     r8w,    63
    jne     .uppercase
    
    jmp     .match_character_3

.trailing_star_3:

    cmp     word ptr [rsi + rax*2],    42
    jne     .match_result_2
    
    inc     rax

.trailing_star_4:

    cmp     rax,    rdx
    jb      .trailing_star_3

.match_result_2:

    cmp     rax,    rdx
    sete    al
    
    movzx   eax,    al
    jmp     .match_result_3

.retry_match_4:

    xor     eax,    eax

.match_result_3:

    pop     rbx
    ret

;******************************************************************************
; @function        __directory_close
;******************************************************************************
global      __directory_close
__directory_close:

    mov     rax,    qword ptr directory_searches
    lea     rdx,    directory_searches

.find_handle:

    test    rax,    rax
    je      .branch
    
    mov     r8,    qword ptr [rdx]
    
    cmp     qword ptr [r8 + 8],    rcx
    je      .find_handle_2
    
    mov     rax,    qword ptr [r8]
    mov     rdx,    r8
    
    jmp     .find_handle

.find_handle_2:

    sub     rsp,    56
    
    mov     rcx,    qword ptr [rax]
    mov     r9d,    16384
    
    lea     r8,    [rsp + 40]
    mov     qword ptr [rdx],    rcx
    
    lea     rdx,    [rax - 8]
    mov     rax,    qword ptr [rax - 8]
    
    or      rcx,    -1
    mov     qword ptr [rsp + 32],    rdx
    
    lea     rdx,    [rsp + 32]
    mov     qword ptr [rsp + 40],    rax
    call    NtFreeVirtualMemory
    
    add     rsp,    56
    ret

.branch:

    ret

.data

align   8
directory_searches  dq  0
