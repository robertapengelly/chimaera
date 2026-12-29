/******************************************************************************
 * @file            File.c
 *****************************************************************************/
#include    <stddef.h>
#include    <stdint.h>

#define     MEM_COMMIT                  0x1000
#define     MEM_RESERVE                 0x2000
#define     MEM_RELEASE                 0x8000
#define     PAGE_READWRITE              0x04

#define     ERROR_FILE_NOT_FOUND        2
#define     ERROR_PATH_NOT_FOUND        3
#define     ERROR_TOO_MANY_OPEN_FILES   4
#define     ERROR_ACCESS_DENIED         5
#define     ERROR_INVALID_HANDLE        6
#define     ERROR_NOT_ENOUGH_MEMORY     8
#define     ERROR_INVALID_DATA          13
#define     ERROR_NO_MORE_FILES         18
#define     ERROR_GEN_FAILURE           31
#define     ERROR_NOT_SUPPORTED         50
#define     ERROR_INVALID_PARAMETER     87
#define     ERROR_FILENAME_EXCED_RANGE  206

#define     INVALID_HANDLE_VALUE        ((void *) (uintptr_t) -1)

#define     STATUS_SUCCESS                      0x00000000U
#define     STATUS_BUFFER_OVERFLOW              0x80000005U
#define     STATUS_NO_MORE_FILES                0x80000006U
#define     STATUS_UNSUCCESSFUL                 0xC0000001U
#define     STATUS_NOT_IMPLEMENTED              0xC0000002U
#define     STATUS_INVALID_INFO_CLASS           0xC0000003U
#define     STATUS_INFO_LENGTH_MISMATCH         0xC0000004U
#define     STATUS_ACCESS_VIOLATION             0xC0000005U
#define     STATUS_INVALID_HANDLE               0xC0000008U
#define     STATUS_INVALID_PARAMETER            0xC000000DU
#define     STATUS_NO_SUCH_FILE                 0xC000000FU
#define     STATUS_NO_MEMORY                    0xC0000017U
#define     STATUS_ACCESS_DENIED                0xC0000022U
#define     STATUS_OBJECT_NAME_INVALID          0xC0000033U
#define     STATUS_OBJECT_NAME_NOT_FOUND        0xC0000034U
#define     STATUS_OBJECT_PATH_NOT_FOUND        0xC000003AU
#define     STATUS_INTEGER_OVERFLOW             0xC0000095U
#define     STATUS_NOT_SUPPORTED                0xC00000BBU
#define     STATUS_NOT_A_DIRECTORY              0xC0000103U
#define     STATUS_NAME_TOO_LONG                0xC0000106U
#define     STATUS_TOO_MANY_OPENED_FILES        0xC000011FU
#define     STATUS_IO_DEVICE_ERROR              0xC0000185U

#define     FILE_LIST_DIRECTORY                 0x0001
#define     FILE_SHARE_READ                     0x0001
#define     FILE_SHARE_WRITE                    0x0002
#define     FILE_SHARE_DELETE                   0x0004
#define     FILE_DIRECTORY_FILE                 0x0001
#define     FILE_SYNCHRONOUS_IO_NONALERT        0x0020
#define     OBJ_CASE_INSENSITIVE                0x0040

#define     FILE_ATTRIBUTE_READONLY     0x01
#define     FILE_ATTRIBUTE_DIRECTORY    0x10
#define     FILE_ATTRIBUTE_NORMAL       0x80

#define     FileNamesInformation        12
#define     UNICODE_STRING_MAX_CHARS    (0xFFFF / sizeof (uint16_t))

typedef struct {

    uint16_t Length;
    uint16_t MaximumLength;
    uint16_t *Buffer;

} UNICODE_STRING;

typedef struct {

    uint32_t Length;
    void *RootDirectory;
    UNICODE_STRING *ObjectName;
    uint32_t Attributes;
    void *SecurityDescriptor;
    void *SecurityQualityOfService;

} OBJECT_ATTRIBUTES;

typedef struct {

    uintptr_t Status;
    uintptr_t Information;

} IO_STATUS_BLOCK;

typedef struct {

    uint32_t NextEntryOffset;
    uint32_t FileIndex;
    uint32_t FileNameLength;
    uint16_t FileName[1];

} FILE_NAMES_INFORMATION;

typedef struct {

    int64_t CreationTime;
    int64_t LastAccessTime;
    int64_t LastWriteTime;
    int64_t ChangeTime;
    int64_t AllocationSize;
    int64_t EndOfFile;
    uint32_t FileAttributes;

} FILE_NETWORK_OPEN_INFORMATION;

typedef struct {

    uint32_t dwLowDateTime;
    uint32_t dwHighDateTime;

} FILETIME;

typedef struct {

    uint32_t dwFileAttributes;
    
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    
    uint32_t nFileSizeHigh;
    uint32_t nFileSizeLow;
    uint32_t dwReserved0;
    uint32_t dwReserved1;
    
    char cFileName[260];
    char cAlternateFileName[14];

} WIN32_FIND_DATA;

struct find_search {

    struct find_search *next;
    
    void *directory;
    uint16_t *path;
    
    UNICODE_STRING pattern;
    size_t prefix;

};

__attribute__ ((dllimport)) uint32_t __stdcall ZwAllocateVirtualMemory (void *process, void **address, uintptr_t zero_bits, size_t *size, uint32_t type, uint32_t protect);
__attribute__ ((dllimport)) uint32_t __stdcall ZwFreeVirtualMemory (void *process, void **address, size_t *size, uint32_t type);
__attribute__ ((dllimport)) uint32_t __stdcall ZwClose (void *handle);
__attribute__ ((dllimport)) uint32_t __stdcall ZwOpenFile (void **handle, uint32_t access, OBJECT_ATTRIBUTES *attributes, IO_STATUS_BLOCK *io, uint32_t share, uint32_t options);
__attribute__ ((dllimport)) uint32_t __stdcall ZwQueryDirectoryFile (void *handle, void *event, void *apc_routine, void *apc_context, IO_STATUS_BLOCK *io, void *buffer, uint32_t size, uint32_t info_class, uint8_t single, UNICODE_STRING *name, uint8_t restart);
__attribute__ ((dllimport)) uint32_t __stdcall ZwQueryFullAttributesFile (OBJECT_ATTRIBUTES *attributes, FILE_NETWORK_OPEN_INFORMATION *info);
__attribute__ ((dllimport)) uint32_t __stdcall RtlGetCurrentDirectory_U (uint32_t maximum_length, uint16_t *buffer);

static struct find_search *find_searches = 0;

static void *find_allocate (size_t size) {

    void *memory = 0;
    
    if (ZwAllocateVirtualMemory ((void *) (uintptr_t) -1, &memory, 0, &size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE) != STATUS_SUCCESS) {
        return 0;
    }
    
    return memory;

}

static void find_free (void *memory) {

    size_t size = 0;
    
    if (memory) {
        ZwFreeVirtualMemory ((void *) (uintptr_t) -1, &memory, &size, MEM_RELEASE);
    }

}

static uint32_t find_status (uint32_t status, int directory) {

    switch (status) {
    
        case STATUS_OBJECT_NAME_NOT_FOUND:
        case STATUS_NO_SUCH_FILE:
        
            return directory ? ERROR_PATH_NOT_FOUND : ERROR_FILE_NOT_FOUND;
        
        case STATUS_OBJECT_PATH_NOT_FOUND:
        case STATUS_NOT_A_DIRECTORY:
        
            return ERROR_PATH_NOT_FOUND;
        
        case STATUS_ACCESS_DENIED:
        
            return ERROR_ACCESS_DENIED;
        
        case STATUS_INVALID_HANDLE:
        
            return ERROR_INVALID_HANDLE;
        
        case STATUS_NO_MEMORY:
        
            return ERROR_NOT_ENOUGH_MEMORY;
        
        case STATUS_TOO_MANY_OPENED_FILES:
        
            return ERROR_TOO_MANY_OPEN_FILES;
        
        case STATUS_INVALID_PARAMETER:
        case STATUS_OBJECT_NAME_INVALID:
        
            return ERROR_INVALID_PARAMETER;
        
        case STATUS_NAME_TOO_LONG:
        
            return ERROR_FILENAME_EXCED_RANGE;
        
        case STATUS_NOT_IMPLEMENTED:
        case STATUS_NOT_SUPPORTED:
        case STATUS_INVALID_INFO_CLASS:
        
            return ERROR_NOT_SUPPORTED;
        
        case STATUS_NO_MORE_FILES:
        
            return ERROR_NO_MORE_FILES;
    
    }
    
    return ERROR_GEN_FAILURE;

}

static int find_separator (uint16_t c) {
    return c == '/' || c == '\\';
}

static void find_filetime (FILETIME *time, int64_t ticks) {

    time->dwLowDateTime = (uint32_t) ticks;
    time->dwHighDateTime = (uint32_t) ((uint64_t) ticks >> 32);

}

static void find_attributes (OBJECT_ATTRIBUTES *attributes, UNICODE_STRING *name, uint16_t *path, size_t length) {

    name->Length = (uint16_t) (length * sizeof (uint16_t));
    name->MaximumLength = name->Length;
    name->Buffer = path;
    
    attributes->Length = sizeof (*attributes);
    attributes->RootDirectory = 0;
    attributes->ObjectName = name;
    attributes->Attributes = OBJ_CASE_INSENSITIVE;
    attributes->SecurityDescriptor = 0;
    attributes->SecurityQualityOfService = 0;

}

static uint32_t find_read (struct find_search *search, WIN32_FIND_DATA *data) {

    uint64_t buffer[(offsetof (FILE_NAMES_INFORMATION, FileName) + sizeof (data->cFileName) * sizeof (uint16_t) + 7) / 8];
    FILE_NAMES_INFORMATION *entry = (FILE_NAMES_INFORMATION *) buffer;
    
    FILE_NETWORK_OPEN_INFORMATION info;
    OBJECT_ATTRIBUTES attributes;
    UNICODE_STRING name;
    IO_STATUS_BLOCK io;
    
    size_t i, length;
    uint32_t status;
    
    for (;;) {
    
        status = ZwQueryDirectoryFile (search->directory, 0, 0, 0, &io, buffer, sizeof (buffer), FileNamesInformation, 1, &search->pattern, 0);
        
        if (status != STATUS_SUCCESS) {
        
            if (status == STATUS_NO_SUCH_FILE) {
                return ERROR_NO_MORE_FILES;
            }
            
            return find_status (status, 0);
        
        }
        
        if (io.Information < offsetof (FILE_NAMES_INFORMATION, FileName) || io.Information > sizeof (buffer) || (entry->FileNameLength & 1) || entry->FileNameLength > io.Information - offsetof (FILE_NAMES_INFORMATION, FileName)) {
            return ERROR_INVALID_DATA;
        }
        
        length = entry->FileNameLength / sizeof (uint16_t);
        
        if (!length || length >= sizeof (data->cFileName) || search->prefix + length > UNICODE_STRING_MAX_CHARS) {
            return ERROR_FILENAME_EXCED_RANGE;
        }
        
        for (i = 0; i < length; i++) {
        
            if (!entry->FileName[i] || entry->FileName[i] > 0xFF) {
                return ERROR_INVALID_DATA;
            }
            
            search->path[search->prefix + i] = entry->FileName[i];
        
        }
        
        search->path[search->prefix + length] = 0;
        
        find_attributes (&attributes, &name, search->path, search->prefix + length);
        
        status = ZwQueryFullAttributesFile (&attributes, &info);
        
        if (status == STATUS_OBJECT_NAME_NOT_FOUND) {
            continue;
        }
        
        if (status != STATUS_SUCCESS) {
            return find_status (status, 0);
        }
        
        for (i = 0; i < sizeof (*data); i++) {
            ((uint8_t *) data)[i] = 0;
        }
        
        data->dwFileAttributes = info.FileAttributes;
        data->nFileSizeLow = (uint32_t) info.EndOfFile;
        data->nFileSizeHigh = (uint32_t) ((uint64_t) info.EndOfFile >> 32);
        
        find_filetime (&data->ftCreationTime, info.CreationTime);
        find_filetime (&data->ftLastAccessTime, info.LastAccessTime);
        find_filetime (&data->ftLastWriteTime, info.LastWriteTime);
        
        for (i = 0; i < length; i++) {
            data->cFileName[i] = (char) entry->FileName[i];
        }
        
        return 0;
    
    }

}

static uint32_t find_current_directory (uint16_t **directory, size_t *length) {

    uint16_t *buffer;
    
    uint32_t size = RtlGetCurrentDirectory_U (0, 0);
    uint32_t ret;
    
    while (size) {
    
        if (!(buffer = find_allocate (size))) {
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        
        ret = RtlGetCurrentDirectory_U (size, buffer);
        
        if (ret && ret < size) {
        
            *directory = buffer;
            *length = ret / sizeof (uint16_t);
            
            return 0;
        
        }
        
        find_free (buffer);
        size = ret;
    
    }
    
    return ERROR_PATH_NOT_FOUND;

}

static void find_error (uint32_t error) {
    *(uint32_t *) (uintptr_t) (0x7FFDE000UL + 0x68) = error;
}

__attribute__ ((dllexport)) __stdcall void *FindFirstFileA (const char *name, WIN32_FIND_DATA *data) {

    struct find_search *search;
    FILE_NETWORK_OPEN_INFORMATION info;
    OBJECT_ATTRIBUTES attributes;
    UNICODE_STRING path;
    IO_STATUS_BLOCK io;
    
    uint16_t *directory = 0;
    
    size_t length, prefix = 0, cwd_length = 0, size, i;
    uint32_t error, status;
    
    if (!name || !*name || !data) {
    
        find_error (ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    
    }
    
    for (length = 0; name[length]; length++) {
    
        if (find_separator ((unsigned char) name[length])) {
            prefix = length + 1;
        }
    
    }
    
    if (length == prefix) {
    
        find_error (ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    
    }
    
    if (!find_separator ((unsigned char) name[0])) {
    
        if ((error = find_current_directory (&directory, &cwd_length))) {
        
            find_error (error);
            return INVALID_HANDLE_VALUE;
        
        }
    
    }
    
    if (length - prefix > UNICODE_STRING_MAX_CHARS || prefix > UNICODE_STRING_MAX_CHARS || cwd_length > UNICODE_STRING_MAX_CHARS - prefix) {
    
        find_free (directory);
        
        find_error (ERROR_FILENAME_EXCED_RANGE);
        return INVALID_HANDLE_VALUE;
    
    }
    
    size = sizeof (*search) + (cwd_length + length + sizeof (data->cFileName) + 2) * sizeof (uint16_t);
    
    if (!(search = find_allocate (size))) {
    
        find_free (directory);
        
        find_error (ERROR_NOT_ENOUGH_MEMORY);
        return INVALID_HANDLE_VALUE;
    
    }
    
    search->path = (uint16_t *) (search + 1);
    search->prefix = 0;
    
    if (directory) {
    
        for (i = 0; i < cwd_length; i++) {
            search->path[i] = find_separator (directory[i]) ? '/' : directory[i];
        }
        
        search->prefix = cwd_length;
        
        if (search->path[cwd_length - 1] != '/') {
        
            search->path[search->prefix] = '/';
            search->prefix++;
        
        }
        
        find_free (directory);
    
    }
    
    for (i = 0; i < prefix; i++) {
    
        search->path[search->prefix] = find_separator ((unsigned char) name[i]) ? '/' : (unsigned char) name[i];
        search->prefix++;
    
    }
    
    if (search->prefix > UNICODE_STRING_MAX_CHARS) {
    
        error = ERROR_FILENAME_EXCED_RANGE;
        goto failed;
    
    }
    
    search->path[search->prefix] = 0;
    
    search->pattern.Buffer = search->path + search->prefix + sizeof (data->cFileName);
    search->pattern.Length = (uint16_t) ((length - prefix) * sizeof (uint16_t));
    search->pattern.MaximumLength = search->pattern.Length;
    
    for (i = prefix; i < length; i++) {
        search->pattern.Buffer[i - prefix] = (unsigned char) name[i];
    }
    
    find_attributes (&attributes, &path, search->path, search->prefix);
    
    status = ZwQueryFullAttributesFile (&attributes, &info);
    
    if (status != STATUS_SUCCESS || !(info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
    
        error = status != STATUS_SUCCESS ? find_status (status, 1) : ERROR_PATH_NOT_FOUND;
        goto failed;
    
    }
    
    status = ZwOpenFile (&search->directory, FILE_LIST_DIRECTORY, &attributes, &io, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    
    if (status != STATUS_SUCCESS) {
    
        error = find_status (status, 1);
        goto failed;
    
    }
    
    if ((error = find_read (search, data))) {
    
        ZwClose (search->directory);
        
        if (error == ERROR_NO_MORE_FILES) {
            error = ERROR_FILE_NOT_FOUND;
        }
        
        goto failed;
    
    }
    
    search->next = find_searches;
    find_searches = search;
    
    return search;

failed:

    find_free (search);
    find_error (error);
    
    return INVALID_HANDLE_VALUE;

}

__attribute__ ((dllexport)) __stdcall int FindNextFileA (void *handle, WIN32_FIND_DATA *data) {

    struct find_search *search;
    uint32_t error;
    
    for (search = find_searches; search && search != handle; search = search->next) {
    }
    
    if (!search) {
    
        find_error (ERROR_INVALID_HANDLE);
        return 0;
    
    }
    
    if (!data) {
    
        find_error (ERROR_INVALID_PARAMETER);
        return 0;
    
    }
    
    if ((error = find_read (search, data))) {
    
        find_error (error);
        return 0;
    
    }
    
    return 1;

}

__attribute__ ((dllexport)) __stdcall int FindClose (void *handle) {

    struct find_search **link, *search;
    uint32_t status;
    
    for (link = &find_searches; *link && *link != handle; link = &(*link)->next) {}
    
    if (!(search = *link)) {
    
        find_error (ERROR_INVALID_HANDLE);
        return 0;
    
    }
    
    status = ZwClose (search->directory);
    
    if (status != STATUS_SUCCESS) {
    
        find_error (find_status (status, 0));
        return 0;
    
    }
    
    *link = search->next;
    find_free (search);
    
    return 1;

}

#define     INVALID_FILE_ATTRIBUTES                         ((uint32_t) -1)

__attribute__ ((dllexport)) uint32_t __stdcall GetFileAttributesA (const char *name) {

    FILE_NETWORK_OPEN_INFORMATION info;
    OBJECT_ATTRIBUTES attributes;
    UNICODE_STRING path;
    
    uint16_t *buffer;
    size_t length, i;
    uint32_t status;
    
    if (!name || !*name) {
    
        find_error (ERROR_INVALID_PARAMETER);
        return INVALID_FILE_ATTRIBUTES;
    
    }
    
    for (length = 0; name[length]; length++) {
    
        if (length == UNICODE_STRING_MAX_CHARS) {
        
            find_error (ERROR_FILENAME_EXCED_RANGE);
            return INVALID_FILE_ATTRIBUTES;
        
        }
    
    }
    
    if (!(buffer = find_allocate (length * sizeof (*buffer)))) {
    
        find_error (ERROR_NOT_ENOUGH_MEMORY);
        return INVALID_FILE_ATTRIBUTES;
    
    }
    
    for (i = 0; i < length; i++) {
        buffer[i] = (unsigned char) name[i];
    }
    
    find_attributes (&attributes, &path, buffer, length);
    status = ZwQueryFullAttributesFile (&attributes, &info);
    
    find_free (buffer);
    
    if (status != STATUS_SUCCESS) {
    
        find_error (find_status (status, 0));
        return INVALID_FILE_ATTRIBUTES;
    
    }
    
    return info.FileAttributes;

}
