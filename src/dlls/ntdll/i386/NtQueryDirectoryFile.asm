;******************************************************************************
; @file             NtQueryDirectoryFile.asm
;******************************************************************************
.option     segment:use32
.386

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
; @function        _NtQueryDirectoryFile@44
;******************************************************************************
global      _NtQueryDirectoryFile@44
_NtQueryDirectoryFile@44:

    push    ebp
    mov     ebp,    esp
    
    push    edi
    push    esi
    push    ebx
    
    sub     esp,    76
    
    mov     eax,    dword ptr [ebp + 48]
    mov     dword ptr [ebp - 48],    eax
    mov     al,    byte ptr [ebp + 40]
    mov     byte ptr [ebp - 69],    al
    
    cmp     dword ptr [ebp + 24],    0
    je      .validate_io
    
    mov     eax,    dword ptr [ebp + 24]
    xor     ebx,    ebx
    
    mov     dword ptr [eax + 4],    ebx
    mov     eax,    dword ptr [ebp + 20]
    
    or      eax,    dword ptr [ebp + 16]
    or      eax,    dword ptr [ebp + 12]
    
    mov     dword ptr [ebp - 64],    eax
    je      .check_class
    
    mov     eax,    dword ptr [ebp + 24]
    mov     dword ptr [eax],    STATUS_NOT_SUPPORTED
    
    mov     esi,    STATUS_NOT_SUPPORTED
    jmp     .done_2

.check_class:

    cmp     dword ptr [ebp + 36],    12
    je      .check_length
    
    mov     eax,    dword ptr [ebp + 24]
    mov     dword ptr [eax],    STATUS_INVALID_INFO_CLASS
    
    mov     esi,    STATUS_INVALID_INFO_CLASS
    jmp     .done_2

.check_length:

    cmp     dword ptr [ebp + 28],    0
    je      .check_length_2
    
    cmp     dword ptr [ebp + 32],    11
    ja      .find_search

.check_length_2:

    mov     eax,    dword ptr [ebp + 24]
    mov     dword ptr [eax],    STATUS_INFO_LENGTH_MISMATCH
    
    mov     esi,    STATUS_INFO_LENGTH_MISMATCH
    jmp     .done_2

.find_search:

    mov     eax,    dword ptr directory_searches
    mov     dword ptr [ebp - 44],    eax
    
    cmp     dword ptr [ebp + 8],    0
    jns     .find_search_3
    
    mov     eax,    dword ptr [ebp + 24]
    mov     dword ptr [eax],    STATUS_INVALID_HANDLE
    
    mov     esi,    STATUS_INVALID_HANDLE
    jmp     .done_2

.find_search_2:

    mov     eax,    dword ptr [ebp - 44]
    mov     edi,    dword ptr [ebp + 8]
    
    cmp     dword ptr [eax + 4],    edi
    je      .branch
    
    mov     eax,    dword ptr [ebp - 44]
    mov     eax,    dword ptr [eax]
    
    mov     dword ptr [ebp - 44],    eax

.find_search_3:

    cmp     dword ptr [ebp - 44],    0
    jne     .find_search_2
    
    jmp     .check_pattern

.branch:

    mov     edi,    eax
    jmp     .rewind

.check_pattern:

    cmp     dword ptr [ebp + 44],    0
    je      .branch_2
    
    mov     eax,    dword ptr [ebp + 44]
    mov     ebx,    dword ptr [eax]
    
    test    bl,    1
    jne     .check_pattern_2
    
    cmp     word ptr [eax + 2],    bx
    jb      .check_pattern_2
    
    test    bx,    bx
    je      .check_pattern_3
    
    cmp     dword ptr [eax + 4],    0
    jne     .check_pattern_3

.check_pattern_2:

    mov     eax,    dword ptr [ebp + 24]
    mov     dword ptr [eax],    STATUS_INVALID_PARAMETER

.validate_io:

    mov     esi,    STATUS_INVALID_PARAMETER
    jmp     .done_2

.check_pattern_3:

    shr     bx
    
    movzx   ebx,    bx
    jmp     .branch_3

.branch_2:

    xor     ebx,    ebx

.branch_3:

    xor     esi,    esi
    
    mov     dword ptr [ebp - 28],    esi
    lea     eax,    [ebx + ebx]
    
    add     eax,    1052
    mov     dword ptr [ebp - 32],    eax
    
    push    edi
    push    edi
    push    4
    push    12288
    lea     eax,    [ebp - 32]
    push    eax
    push    0
    lea     eax,    [ebp - 28]
    push    eax
    push    -1
    call    _NtAllocateVirtualMemory@24
    
    mov     edx,    eax
    pop     eax
    pop     ecx
    
    test    edx,    edx
    je      .branch_4
    
    mov     eax,    dword ptr [ebp + 24]
    mov     dword ptr [eax],    STATUS_NO_MEMORY
    
    mov     esi,    STATUS_NO_MEMORY
    jmp     .done_2

.branch_4:

    mov     eax,    dword ptr [ebp - 28]
    mov     ecx,    dword ptr [ebp - 32]
    
    mov     dword ptr [eax],    ecx
    lea     edi,    [eax + 4]
    
    mov     ecx,    dword ptr [ebp + 8]
    mov     dword ptr [eax + 8],    ecx
    
    xor     ecx,    ecx
    
    mov     dword ptr [eax + 12],    ecx
    mov     dword ptr [eax + 16],    ecx
    mov     dword ptr [eax + 20],    ebx
    
    xor     esi,    esi
    
    test    ebx,    ebx
    je      .init_search
    
    lea     ecx,    [eax + 1052]
    mov     esi,    ecx

.init_search:

    mov     dword ptr [eax + 24],    esi

.copy_pattern:

    cmp     ebx,    edx
    je      .link_search
    
    mov     ecx,    dword ptr [ebp + 44]
    mov     ecx,    dword ptr [ecx + 4]
    
    mov     cx,    word ptr [ecx + edx*2]
    mov     word ptr [esi + edx*2],    cx
    
    inc     edx
    jmp     .copy_pattern

.link_search:

    mov     edx,    dword ptr directory_searches
    mov     dword ptr [eax + 4],    edx
    mov     dword ptr directory_searches,    edi

.rewind:

    cmp     dword ptr [ebp - 44],    0
    je      .rewind_2
    
    cmp     byte ptr [ebp - 48],    0
    je      .skip_record

.rewind_2:

    mov     esi,    HEX (13)

.rewind_3:

    mov     eax,    esi
    
    mov     ebx,    dword ptr [ebp + 8]
    xor     ecx,    ecx
    
    mov     edx,    ecx
    int     HEX (80)
    
    cmp     eax,    -4
    je      .rewind_3
    
    test    eax,    eax
    jns     .reset_search
    
    call    directory_status
    mov     esi,    eax
    
    cmp     dword ptr [ebp - 44],    0
    jne     .done
    
    sub     esp,    12
    
    push    dword ptr [ebp + 8]
    call    ___directory_close@4
    
    add     esp,    12
    jmp     .done

.reset_search:

    xor     esi,    esi
    mov     dword ptr [edi + 8],    esi
    mov     dword ptr [edi + 12],    esi

.skip_record:

    xor     esi,    esi
    xor     ebx,    ebx
    mov     dword ptr [ebp - 60],    ebx

.next_record:

    mov     eax,    dword ptr [edi + 8]
    mov     dword ptr [ebp - 48],    eax
    mov     eax,    dword ptr [edi + 12]
    
    cmp     dword ptr [ebp - 48],    eax
    jne     .check_record
    
    lea     ecx,    [edi + 24]

.read_entries:

    mov     ebx,    dword ptr [edi + 4]
    mov     edx,    1024
    mov     eax,    HEX (DC)
    int     HEX (80)
    
    cmp     eax,    -4
    je      .read_entries
    
    test    eax,    eax
    jg      .reset_buffer
    
    test    esi,    esi
    jne     .return_entries
    
    test    eax,    eax
    je      .read_result
    
    call    directory_status
    
    mov     dword ptr [ebp - 64],    eax
    jmp     .cleanup

.read_result:

    mov     esi,    STATUS_NO_SUCH_FILE
    
    cmp     dword ptr [ebp - 44],    0
    je      .done
    
    mov     esi,    STATUS_NO_MORE_FILES
    jmp     .done

.reset_buffer:

    cmp     eax,    1024
    jbe     .reset_buffer_3

.reset_buffer_2:

    mov     dword ptr [ebp - 64],    STATUS_IO_DEVICE_ERROR
    jmp     .cleanup

.reset_buffer_3:

    xor     edx,    edx
    
    mov     dword ptr [edi + 8],    edx
    mov     dword ptr [edi + 12],    eax
    
    xor     ecx,    ecx
    mov     dword ptr [ebp - 48],    ecx

.check_record:

    mov     ebx,    dword ptr [ebp - 48]
    sub     eax,    ebx
    
    cmp     eax,    19
    jbe     .reset_buffer_2
    
    lea     ebx,    [edi + 24 + ebx]
    
    mov     dword ptr [ebp - 52],    ebx
    movzx   edx,    word ptr [ebx + 16]
    
    mov     dword ptr [ebp - 56],    edx
    
    cmp     eax,    edx
    jb      .reset_buffer_2
    
    cmp     edx,    19
    jbe     .reset_buffer_2
    
    mov     eax,    edx
    sub     eax,    19
    
    xor     ebx,    ebx

.name_length:

    mov     edx,    dword ptr [ebp - 52]
    
    cmp     byte ptr [edx + 19 + ebx],    0
    je      .name_length_2
    
    inc     ebx
    
    cmp     ebx,    eax
    jb      .name_length

.name_length_2:

    cmp     eax,    ebx
    je      .reset_buffer_2
    
    test    ebx,    ebx
    je      .reset_buffer_2
    
    mov     edx,    dword ptr [edi + 20]
    
    test    edx,    edx
    je      .check_buffer
    
    mov     eax,    dword ptr [ebp - 52]
    add     eax,    19
    
    mov     dword ptr [ebp - 68],    eax
    mov     ecx,    dword ptr [edi + 16]
    mov     dword ptr [ebp - 80],    ecx
    mov     dword ptr [ebp - 76],    edx
    call    directory_match
    
    test    eax,    eax
    jne     .check_buffer
    
    mov     ecx,    dword ptr [ebp - 80]
    
    cmp     ecx,    1
    jbe     .skip_record_2
    
    lea     eax,    [ecx + 2147483646]
    add     eax,    eax
    
    mov     edx,    dword ptr [ebp - 76]
    
    cmp     word ptr [edx + eax],    46
    jne     .skip_record_2
    
    cmp     word ptr [edx + 2 + eax],    42
    jne     .skip_record_2
    
    sub     ecx,    2
    
    mov     eax,    dword ptr [ebp - 68]
    call    directory_match
    
    test    eax,    eax
    je      .skip_record_2

.check_buffer:

    lea     eax,    [ebx + 6]
    add     eax,    eax
    
    mov     dword ptr [ebp - 48],    eax
    
    lea     eax,    [esi + 7]
    and     eax,    -8
    
    cmp     dword ptr [ebp + 32],    eax
    jnb     .check_buffer_2
    
    jmp     .return_entries

.skip_record_2:

    mov     ebx,    dword ptr [ebp - 48]
    mov     eax,    dword ptr [ebp - 56]
    add     ebx,    eax
    mov     dword ptr [edi + 8],    ebx
    mov     edx,    dword ptr [ebp - 60]

.branch_5:

    mov     dword ptr [ebp - 60],    edx
    jmp     .next_record

.check_buffer_2:

    mov     edx,    dword ptr [ebp + 32]
    sub     edx,    eax
    
    mov     ecx,    dword ptr [ebp - 48]
    
    cmp     edx,    ecx
    jnb     .align_entries
    
    test    esi,    esi
    jne     .return_entries
    
    cmp     dword ptr [ebp - 44],    0
    jne     .done
    
    mov     eax,    dword ptr [ebp + 28]
    xor     edi,    edi
    
    mov     dword ptr [eax],    edi
    mov     dword ptr [eax + 4],    edi
    
    lea     edi,    [ebx + ebx]
    
    mov     dword ptr [eax + 8],    edi
    mov     eax,    dword ptr [ebp + 32]
    
    shr     eax
    lea     edx,    [eax - 6]

.copy_partial_name:

    cmp     esi,    edx
    jnb     .buffer_overflow
    
    mov     edi,    dword ptr [ebp - 52]
    movzx   ecx,    byte ptr [edi + 19 + esi]
    mov     edi,    dword ptr [ebp + 28]
    mov     word ptr [edi + 12 + esi*2],    cx
    
    inc     esi
    jmp     .copy_partial_name

.buffer_overflow:

    add     eax,    eax
    
    mov     edi,    dword ptr [ebp + 24]
    mov     dword ptr [edi + 4],    eax
    
    mov     esi,    STATUS_BUFFER_OVERFLOW
    jmp     .done

.align_entries:

    cmp     esi,    eax
    jnb     .link_record
    
    mov     edx,    dword ptr [ebp + 28]
    mov     byte ptr [edx + esi],    0
    
    inc     esi
    jmp     .align_entries

.link_record:

    mov     edx,    dword ptr [ebp + 28]
    add     edx,    eax
    
    cmp     dword ptr [ebp - 60],    0
    je      .write_record
    
    mov     ecx,    edx
    mov     esi,    dword ptr [ebp - 60]
    
    sub     ecx,    esi
    mov     dword ptr [esi],    ecx

.write_record:

    xor     ecx,    ecx
    
    mov     dword ptr [edx],    ecx
    mov     dword ptr [edx + 4],    ecx
    mov     ecx,    dword ptr [ebp - 48]
    
    sub     ecx,    12
    
    mov     dword ptr [edx + 8],    ecx
    xor     ecx,    ecx

.copy_name:

    mov     esi,    dword ptr [ebp - 52]
    
    movzx   esi,    byte ptr [esi + 19 + ecx]
    mov     word ptr [edx + 12 + ecx*2],    si
    
    inc     ecx
    
    cmp     ecx,    ebx
    jb      .copy_name
    
    mov     ebx,    dword ptr [ebp - 56]
    add     dword ptr [edi + 8],    ebx
    
    mov     esi,    dword ptr [ebp - 48]
    add     esi,    eax
    
    cmp     byte ptr [ebp - 69],    0
    je      .branch_5

.return_entries:

    mov     eax,    dword ptr [ebp + 24]
    mov     dword ptr [eax + 4],    esi

.copy_name_2:

    mov     esi,    dword ptr [ebp - 64]

.done:

    mov     eax,    dword ptr [ebp + 24]
    
    mov     dword ptr [eax],    esi
    jmp     .done_2

.cleanup:

    cmp     dword ptr [ebp - 44],    0
    jne     .copy_name_2
    
    sub     esp,    12
    
    push    dword ptr [ebp + 8]
    call    ___directory_close@4
    
    add     esp,    12
    jmp     .copy_name_2

.done_2:

    mov     eax,    esi
    lea     esp,    [ebp - 12]
    pop     ebx
    pop     esi
    pop     edi
    pop     ebp
    ret     44

;******************************************************************************
; @function        directory_status
;******************************************************************************
directory_status:

    mov     edx,    eax
    
    cmp     eax,    -14
    je      .map_error_5
    jl      .map_error_3
    
    mov     eax,    STATUS_INVALID_HANDLE
    
    cmp     edx,    -9
    je      .map_error_6
    jl      .map_error
    
    mov     eax,    STATUS_OBJECT_NAME_NOT_FOUND
    
    cmp     edx,    -2
    je      .map_error_6
    
    mov     eax,    STATUS_IO_DEVICE_ERROR
    
    cmp     edx,    -5
    je      .map_error_6
    
    mov     eax,    STATUS_UNSUCCESSFUL
    inc     edx
    
    jmp     .map_error_2

.map_error:

    mov     eax,    STATUS_NO_MEMORY
    
    cmp     edx,    -12
    je      .map_error_6
    
    mov     eax,    STATUS_UNSUCCESSFUL
    cmp     edx,    -13

.map_error_2:

    jne     .map_error_6
    
    mov     eax,    STATUS_ACCESS_DENIED
    ret

.map_error_3:

    mov     eax,    STATUS_TOO_MANY_OPENED_FILES
    
    cmp     edx,    -24
    je      .map_error_6
    jl      .map_error_4
    
    mov     eax,    STATUS_NOT_A_DIRECTORY
    
    cmp     edx,    -20
    je      .map_error_6
    
    mov     eax,    STATUS_UNSUCCESSFUL
    
    cmp     edx,    -22
    jne     .map_error_6
    
    mov     eax,    STATUS_INVALID_PARAMETER
    ret

.map_error_4:

    mov     eax,    STATUS_NAME_TOO_LONG
    
    cmp     edx,    -36
    je      .map_error_6
    
    mov     eax,    STATUS_UNSUCCESSFUL
    
    cmp     edx,    -38
    jne     .map_error_6
    
    mov     eax,    STATUS_NOT_IMPLEMENTED
    ret

.map_error_5:

    mov     eax,    STATUS_ACCESS_VIOLATION

.map_error_6:

    ret

;******************************************************************************
; @function        directory_match
;******************************************************************************
directory_match:

    push    ebp
    mov     ebp,    esp
    
    push    edi
    push    esi
    push    ebx
    
    sub     esp,    16
    
    mov     dword ptr [ebp - 28],    eax
    mov     dword ptr [ebp - 24],    edx
    mov     dword ptr [ebp - 20],    ecx
    
    or      edi,    -1
    xor     eax,    eax
    
    mov     dword ptr [ebp - 16],    eax
    xor     eax,    eax
    xor     ecx,    ecx

.match_star:

    mov     ebx,    dword ptr [ebp - 28]
    movzx   edx,    byte ptr [ebx + ecx]
    
    test    dl,    dl
    je      .trailing_star_2
    
    mov     ebx,    dword ptr [ebp - 20]
    
    cmp     eax,    ebx
    jnb     .retry_match
    
    mov     ebx,    dword ptr [ebp - 24]
    mov     bx,    word ptr [ebx + eax*2]
    
    cmp     bx,    42
    jne     .match_character
    
    mov     edi,    eax
    mov     dword ptr [ebp - 16],    ecx
    
    inc     eax
    jmp     .match_star

.match_character:

    cmp     bx,    63
    je      .match_character_3
    
    lea     esi,    [ebx - 97]
    
    cmp     si,    25
    ja      .uppercase
    
    sub     ebx,    32

.uppercase:

    lea     esi,    [edx - 97]
    
    cmp     si,    25
    ja      .match_character_2
    
    sub     edx,    32

.match_character_2:

    cmp     dx,    bx
    jne     .retry_match

.match_character_3:

    inc     eax
    inc     ecx
    jmp     .match_star

.retry_match:

    cmp     edi,    -1
    je      .retry_match_2
    
    lea     eax,    [edi + 1]
    
    mov     ecx,    dword ptr [ebp - 16]
    inc     ecx
    
    mov     dword ptr [ebp - 16],    ecx
    jmp     .match_star

.trailing_star:

    mov     edi,    dword ptr [ebp - 24]
    
    cmp     word ptr [edi + eax*2],    42
    jne     .match_result
    
    inc     eax

.trailing_star_2:

    mov     edi,    dword ptr [ebp - 20]
    
    cmp     eax,    edi
    jb      .trailing_star

.match_result:

    mov     edi,    dword ptr [ebp - 20]
    
    cmp     eax,    edi
    sete    al
    
    movzx   eax,    al
    jmp     .match_result_2

.retry_match_2:

    xor     eax,    eax

.match_result_2:

    add     esp,    16
    pop     ebx
    pop     esi
    pop     edi
    pop     ebp
    ret

;******************************************************************************
; @function        ___directory_close@4
;******************************************************************************
global      ___directory_close@4
___directory_close@4:

    mov     eax,    dword ptr directory_searches
    lea     edx,    directory_searches
    
    test    eax,    eax
    jne     .find_handle
    
    ret     4

.find_handle:

    push    ebp
    mov     ebp,    esp
    
    push    ebx
    sub     esp,    20

.find_handle_2:

    mov     ecx,    dword ptr [edx]
    mov     ebx,    dword ptr [ebp + 8]
    
    cmp     dword ptr [ecx + 4],    ebx
    je      .release_search
    
    mov     edx,    ecx
    mov     eax,    dword ptr [ecx]
    
    test    eax,    eax
    jne     .find_handle_2
    
    jmp     .release_search_2

.release_search:

    mov     ecx,    dword ptr [eax]
    mov     dword ptr [edx],    ecx
    
    lea     edx,    [eax - 4]
    
    mov     dword ptr [ebp - 16],    edx
    mov     eax,    dword ptr [eax - 4]
    mov     dword ptr [ebp - 12],    eax
    
    push    16384
    lea     eax,    [ebp - 12]
    
    push    eax
    lea     eax,    [ebp - 16]
    
    push    eax
    push    -1
    call    _NtFreeVirtualMemory@16

.release_search_2:

    mov     ebx,    dword ptr [ebp - 4]
    
    leave
    ret     4

.data

align   4
directory_searches  dd  0
