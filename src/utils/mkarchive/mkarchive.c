/******************************************************************************
 * @file            mkarchive.c
 *****************************************************************************/
#ifndef     _WIN32
# define        _POSIX_C_SOURCE         200809L
# define        _FILE_OFFSET_BITS       64
#endif

#include    <stdint.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <fcntl.h>
#include    <sys/stat.h>

#if     defined (_WIN32)
# include       <windows.h>
# include       <io.h>
# include       <wchar.h>

typedef wchar_t host_char;
# define        HOST_TEXT(s)            L ## s
# define        host_strlen             wcslen
# define        host_fopen              _wfopen
# define        host_unlink             _wunlink
#else
# include       <dirent.h>
# include       <errno.h>
# include       <unistd.h>

typedef char host_char;
# define        HOST_TEXT(s)            s
# define        host_strlen             strlen
# define        host_fopen              fopen
# define        host_unlink             unlink
#endif

#define     BLOCK_SIZE                  32768
#define     WINDOW_SIZE                 4096
#define     HASH_SIZE                   4096
#define     MIN_MATCH                   3
#define     MAX_MATCH                   18

#define     RECORD_END                  0
#define     RECORD_DIRECTORY            1
#define     RECORD_FILE                 2

struct entry {

    host_char *source;
    char *path;
    
    uint32_t size;
    int type;

};

static struct entry *entries = 0;
static size_t entry_count = 0, entry_capacity = 0;

static unsigned char input[BLOCK_SIZE];
static unsigned char encoded[BLOCK_SIZE + BLOCK_SIZE / 8];

static int heads[HASH_SIZE], previous[BLOCK_SIZE];

static int fail (const char *message, const char *path) {

    fprintf (stderr, "mkarchive: %s%s%s\n", message, path ? ": " : "", path ? path : "");
    return 0;

}

static host_char *join_source (const host_char *path, const host_char *name) {

    size_t length = host_strlen (path), name_length = host_strlen (name);
    
    host_char *result;
    int slash = length && path[length - 1] != HOST_TEXT ('/');
    
#if     defined (_WIN32)
    if (length && path[length - 1] == HOST_TEXT ('\\')) {
        slash = 0;
    }
#endif
    
    if (name_length > SIZE_MAX / sizeof (*result) - 2 || length > SIZE_MAX / sizeof (*result) - name_length - 2) {
        return 0;
    }
    
    if (!(result = malloc ((length + name_length + slash + 1) * sizeof (*result)))) {
        return 0;
    }
    
    memcpy (result, path, length * sizeof (*result));
    
    if (slash) {
#if     defined (_WIN32)
        result[length++] = L'\\';
#else
        result[length++] = '/';
#endif
    }
    
    memcpy (result + length, name, (name_length + 1) * sizeof (*result));
    return result;

}

static char *join_path (const char *path, const host_char *name) {

    size_t length = strlen (path), name_length;
    char *result;
    
#if     defined (_WIN32)
    int bytes = WideCharToMultiByte (CP_UTF8, WC_ERR_INVALID_CHARS, name, -1, 0, 0, 0, 0);
    
    if (!bytes) {
        return 0;
    }
    
    name_length = (size_t) bytes - 1;
#else
    name_length = strlen (name);
#endif
    
    if (!name_length || name_length > 65535 || length + (length != 0) > 65535 - name_length) {
        return 0;
    }
    
    if (!(result = malloc (length + (length != 0) + name_length + 1))) {
        return 0;
    }
    
    memcpy (result, path, length);
    
    if (length) {
        result[length++] = '/';
    }
    
#if     defined (_WIN32)
    if (!WideCharToMultiByte (CP_UTF8, WC_ERR_INVALID_CHARS, name, -1, result + length, bytes, 0, 0)) {
    
        free (result);
        return 0;
    
    }
#else
    memcpy (result + length, name, name_length + 1);
#endif
    
    if (strchr (result + length, '\\') || strchr (result + length, ':')) {
    
        free (result);
        return 0;
    
    }
    
    return result;

}

static int get_info (const host_char *source, int *type, uint32_t *size) {

#if     defined (_WIN32)
    WIN32_FILE_ATTRIBUTE_DATA info;
    
    if (!GetFileAttributesExW (source, GetFileExInfoStandard, &info) || (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE))) {
        return 0;
    }
    
    if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
    
        *type = RECORD_DIRECTORY;
        *size = 0;
        return 1;
    
    }
    
    if (info.nFileSizeHigh) {
        return 0;
    }
    
    *size = info.nFileSizeLow;
#else
    struct stat st;
    
    if (lstat (source, &st)) {
        return 0;
    }
    
    if (S_ISDIR (st.st_mode)) {
    
        *type = RECORD_DIRECTORY;
        *size = 0;
        
        return 1;
    
    }
    
    if (!S_ISREG (st.st_mode) || st.st_size < 0 || (uint64_t) st.st_size > UINT32_MAX) {
        return 0;
    }
    
    *size = (uint32_t) st.st_size;
#endif
    
    *type = RECORD_FILE;
    return 1;

}

static int scan_directory (const host_char *source, const char *path);

static int add_entry (const host_char *directory, const char *path, const host_char *name) {

    host_char *source;
    char *relative;
    
    struct entry *temp;
    size_t capacity;
    
    uint32_t size;
    int type;
    
    if (!(source = join_source (directory, name))) {
        return fail ("cannot allocate source path", path);
    }
    
    if (!(relative = join_path (path, name))) {
    
        free (source);
        return fail ("invalid, too long or unallocatable archive path", path);
    
    }
    
    if (!get_info (source, &type, &size)) {
    
        fail ("cannot read entry, unsupported file type or file too large", relative);
        
        free (relative);
        free (source);
        
        return 0;
    
    }
    
    if (entry_count == entry_capacity) {
    
        capacity = entry_capacity ? entry_capacity * 2 : 64;
        
        if (capacity < entry_capacity || capacity > SIZE_MAX / sizeof (*entries) || !(temp = realloc (entries, capacity * sizeof (*entries)))) {
        
            free (relative);
            free (source);
            
            return fail ("out of memory", path);
        
        }
        
        entries = temp;
        entry_capacity = capacity;
    
    }
    
    entries[entry_count].source = source;
    entries[entry_count].path = relative;
    entries[entry_count].size = size;
    entries[entry_count].type = type;
    
    entry_count++;
    return type != RECORD_DIRECTORY || scan_directory (source, relative);

}

static int scan_directory (const host_char *source, const char *path) {

    int ret = 1;
    
#if     defined (_WIN32)
    WIN32_FIND_DATAW data;
    HANDLE handle;
    
    host_char *pattern;
    DWORD error;
    
    if (!(pattern = join_source (source, L"*"))) {
        return fail ("out of memory", path);
    }
    
    handle = FindFirstFileW (pattern, &data);
    error = GetLastError ();
    
    free (pattern);
    
    if (handle == INVALID_HANDLE_VALUE) {
        return error == ERROR_FILE_NOT_FOUND ? 1 : fail ("cannot open directory", path);
    }
    
    do {
    
        if (!wcscmp (data.cFileName, L".") || !wcscmp (data.cFileName, L"..")) {
            continue;
        }
        
        if (!add_entry (source, path, data.cFileName)) {
        
            ret = 0;
            break;
        
        }
    
    } while (FindNextFileW (handle, &data));
    
    if (ret && GetLastError () != ERROR_NO_MORE_FILES) {
        ret = fail ("cannot read directory", path);
    }
    
    if (!FindClose (handle) && ret) {
        ret = fail ("cannot close directory", path);
    }
#else
    struct dirent *de;
    DIR *dir;
    
    if (!(dir = opendir (source))) {
        return fail ("cannot open directory", path);
    }
    
    for (;;) {
    
        errno = 0;
        
        if (!(de = readdir (dir))) {
        
            if (errno) {
                ret = fail ("cannot read directory", path);
            }
            
            break;
        
        }
        
        if (!strcmp (de->d_name, ".") || !strcmp (de->d_name, "..")) {
            continue;
        }
        
        if (!add_entry (source, path, de->d_name)) {
        
            ret = 0;
            break;
        
        }
    
    }
    
    if (closedir (dir) && ret) {
        ret = fail ("cannot close directory", path);
    }
#endif
    
    return ret;

}

static int compare_entries (const void *a, const void *b) {

    const struct entry *left = a, *right = b;
    return strcmp (left->path, right->path);

}

static int write_bytes (FILE *fp, const void *data, size_t size) {
    return fwrite (data, 1, size, fp) == size;
}

static int write_number (FILE *fp, uint32_t value, size_t size) {

    unsigned char data[4];
    size_t i;
    
    for (i = 0; i < size; i++) {
    
        data[i] = (unsigned char) value;
        value >>= 8;
    
    }
    
    return write_bytes (fp, data, size);

}

static unsigned hash_at (size_t pos) {
    return (((unsigned) input[pos] * 251 + input[pos + 1]) * 251 + input[pos + 2]) & (HASH_SIZE - 1);
}

static size_t compress_block (size_t size) {

    size_t pos = 0, out = 0, flag_pos, length, best, distance, limit, i;
    
    unsigned hash, bit, token;
    int candidate;
    
    for (i = 0; i < HASH_SIZE; i++) {
        heads[i] = -1;
    }
    
    while (pos < size) {
    
        flag_pos = out++;
        encoded[flag_pos] = 0;
        
        for (bit = 0; bit < 8 && pos < size; bit++) {
        
            best = 0;
            distance = 0;
            
            limit = size - pos;
            
            if (limit > MAX_MATCH) {
                limit = MAX_MATCH;
            }
            
            if (limit >= MIN_MATCH) {
            
                hash = hash_at (pos);
                
                for (candidate = heads[hash]; candidate >= 0 && pos - (size_t) candidate <= WINDOW_SIZE; candidate = previous[candidate]) {
                
                    for (length = 0; length < limit && input[candidate + length] == input[pos + length]; length++) {}
                    
                    if (length >= MIN_MATCH && length > best) {
                    
                        best = length;
                        distance = pos - (size_t) candidate;
                        
                        if (best == limit) {
                            break;
                        }
                    
                    }
                
                }
            
            }
            
            if (best >= MIN_MATCH) {
            
                token = (unsigned) (((distance - 1) << 4) | (best - MIN_MATCH));
                
                encoded[out++] = (unsigned char) token;
                encoded[out++] = (unsigned char) (token >> 8);
            
            } else {
            
                best = 1;
                
                encoded[flag_pos] |= 1U << bit;
                encoded[out++] = input[pos];
            
            }
            
            for (i = 0; i < best; i++, pos++) {
            
                if (size - pos >= MIN_MATCH) {
                
                    hash = hash_at (pos);
                    
                    previous[pos] = heads[hash];
                    heads[hash] = (int) pos;
                
                }
            
            }
        
        }
    
    }
    
    return out;

}

static uint32_t update_crc (uint32_t crc, const unsigned char *data, size_t size) {

    size_t i;
    int bit;
    
    for (i = 0; i < size; i++) {
    
        crc ^= data[i];
        
        for (bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320UL : 0);
        }
    
    }
    
    return crc;

}

static int write_file (FILE *archive, const struct entry *entry) {

    uint32_t remaining = entry->size, crc = 0xFFFFFFFFUL, actual;
    
    size_t size, compressed;
    int type, ret = 0;
    
    FILE *fp;
    
    if (!get_info (entry->source, &type, &actual) || type != RECORD_FILE || actual != entry->size || !(fp = host_fopen (entry->source, HOST_TEXT ("rb")))) {
        return fail ("cannot open file or file changed", entry->path);
    }
    
    if (!write_number (archive, remaining, 4)) {
        goto done;
    }
    
    while (remaining) {
    
        size = remaining > BLOCK_SIZE ? BLOCK_SIZE : (size_t) remaining;
        
        if (fread (input, 1, size, fp) != size) {
        
            fail ("cannot read file or file changed", entry->path);
            goto done;
        
        }
        
        crc = update_crc (crc, input, size);
        compressed = compress_block (size);
        
        if (compressed < size) {
        
            if (!write_number (archive, (uint32_t) compressed, 2) || !write_bytes (archive, encoded, compressed)) {
                goto done;
            }
        
        } else if (!write_number (archive, 0, 2) || !write_bytes (archive, input, size)) {
            goto done;
        }
        
        remaining -= (uint32_t) size;
    
    }
    
    if (fgetc (fp) != EOF || ferror (fp)) {
    
        fail ("cannot read file or file changed", entry->path);
        goto done;
    
    }
    
    ret = write_number (archive, crc ^ 0xFFFFFFFFUL, 4);

done:

    if (fclose (fp)) {
        ret = 0;
    }
    
    return ret;

}

static int write_archive (FILE *archive) {

    static const unsigned char magic[] = { 'C', 'H', 'L', 'Z', 'S', 'S', 1, 0 };
    
    struct entry *entry;
    size_t i, length;
    
    if (!write_bytes (archive, magic, sizeof (magic))) {
        return 0;
    }
    
    for (i = 0; i < entry_count; i++) {
    
        entry = &entries[i];
        length = strlen (entry->path);
        
        if (!write_number (archive, (uint32_t) entry->type, 1) || !write_number (archive, (uint32_t) length, 2) || !write_bytes (archive, entry->path, length)) {
            return 0;
        }
        
        if (entry->type == RECORD_FILE && !write_file (archive, entry)) {
            return 0;
        }
    
    }
    
    return write_number (archive, RECORD_END, 1);

}

static FILE *create_archive (const host_char *path) {

    FILE *fp;
    int fd;
    
#if     defined (_WIN32)
    fd = _wopen (path, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
#else
    fd = open (path, O_WRONLY | O_CREAT | O_EXCL, 0666);
#endif
    
    if (fd < 0) {
        return 0;
    }
    
#if     defined (_WIN32)
    if (!(fp = _fdopen (fd, "wb"))) {
    
        _close (fd);
        host_unlink (path);
    
    }
#else
    if (!(fp = fdopen (fd, "wb"))) {
    
        close (fd);
        host_unlink (path);
    
    }
#endif
    
    return fp;

}

#if     defined (_WIN32)
int wmain (int argc, wchar_t **argv) {
#else
int main (int argc, char **argv) {
#endif
    
    uint32_t size;
    
    FILE *archive;
    size_t i;
    
    int type, ret = 1;
    
#if     defined (_WIN32)
    host_char *source;
    DWORD length, result;
#else
    const host_char *source;
#endif
    
    if (argc != 3) {
    
        fprintf (stderr, "Usage: mkarchive directory archive\n");
        return 1;
    
    }
    
#if     defined (_WIN32)
    length = GetFullPathNameW (argv[1], 0, 0, 0);
    
    if (!length || !(source = calloc ((size_t) length, sizeof (*source)))) {
    
        fail ("cannot resolve source directory", 0);
        return 1;
    
    }
    
    result = GetFullPathNameW (argv[1], length, source, 0);
    
    if (!result || result >= length) {
    
        free (source);
        
        fail ("cannot resolve source directory", 0);
        return 1;
    
    }
#else
    source = argv[1];
#endif
    
    if (!get_info (source, &type, &size) || type != RECORD_DIRECTORY) {
    
        fail ("source is not a supported directory", 0);
        goto done;
    
    }
    
    if (!scan_directory (source, "")) {
        goto done;
    }
    
    if (entry_count > 1) {
        qsort (entries, entry_count, sizeof (*entries), compare_entries);
    }
    
    if (!(archive = create_archive (argv[2]))) {
    
        fail ("cannot create archive (output must not already exist)", 0);
        goto done;
    
    }
    
    if (write_archive (archive)) {
        ret = 0;
    }
    
    if (fclose (archive)) {
        ret = 1;
    }
    
    if (ret) {
    
        fail ("archive creation failed", 0);
        
        if (host_unlink (argv[2])) {
            fail ("cannot remove incomplete archive", 0);
        }
    
    }

done:

    for (i = 0; i < entry_count; i++) {
    
        free (entries[i].source);
        free (entries[i].path);
    
    }
    
    free (entries);
    
#if     defined (_WIN32)
    free (source);
#endif
    
    return ret;

}
