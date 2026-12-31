/******************************************************************************
 * @file            install.c
 *****************************************************************************/
#include    <sys/stat.h>

#include    <errno.h>
#include    <fcntl.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <unistd.h>

#include    "pkg.h"
#include    "lib.h"
#include    "report.h"

static int parse_number (char *p, unsigned int base, uint64_t *value) {

    unsigned int digit;
    *value = 0;
    
    if (!*p) {
        return -1;
    }
    
    while (*p) {
    
        if (*p >= '0' && *p <= '9') {
            digit = *p - '0';
        } else if (*p >= 'A' && *p <= 'F') {
            digit = *p - 'A' + 10;
        } else if (*p >= 'a' && *p <= 'f') {
            digit = *p - 'a' + 10;
        } else {
            return -1;
        }
        
        if (digit >= base || *value > (UINT64_MAX - digit) / base) {
            return -1;
        }
        
        *value = *value * base + digit;
        p++;
    
    }
    
    return 0;

}

static int valid_path (const char *path) {

    const char *p = path, *start = path;
    unsigned char ch;
    
    for (;;) {
    
        ch = (unsigned char) *p;
        
        if (!ch || ch == '/') {
        
            if (p == start || p[-1] == '.' || p[-1] == ' ') {
                return 0;
            }
            
            if (!ch) {
                return 1;
            }
            
            start = p + 1;
        
        } else if (ch < ' ' || ch == 0x7f || strchr ("\\:\"*<>?|", ch)) {
            return 0;
        }
        
        p++;
    
    }

}

static int read_file_table (struct pkg_file *files, struct pkg_header *h, char *p) {

    uint64_t i, offset = 0, crc;
    char *line, *dest, *off, *size, *checksum;
    
    for (i = 0; i < h->file_count; i++) {
    
        if (!(line = strchr (p, '\n'))) {
            return -1;
        }
        
        *line = '\0';
        
        dest = p;
        p = line + 1;
        
        if (!(off = strchr (dest, '\t'))) {
            return -1;
        }
        
        *off++ = '\0';
        
        if (!(size = strchr (off, '\t'))) {
            return -1;
        }
        
        *size++ = '\0';
        
        if (!(checksum = strchr (size, '\t'))) {
            return -1;
        }
        
        *checksum++ = '\0';
        
        while (*dest == '/') {
            dest++;
        }
        
        if (!valid_path (dest) || parse_number (off, 10, &files[i].offset) || parse_number (size, 10, &files[i].size) || parse_number (checksum, 16, &crc) || crc > UINT32_MAX) {
            return -1;
        }
        
        if (files[i].offset != offset || files[i].size > h->unpacked_payload_size - offset) {
            return -1;
        }
        
        files[i].dest = dest;
        files[i].crc32 = (uint32_t) crc;
        
        offset += files[i].size;
    
    }
    
    return *p || offset != h->unpacked_payload_size ? -1 : 0;

}

static int ensure_directory (const char *path) {

    struct stat st;
    
    if (mkdir (path, 0755) && errno != EEXIST) {
        return -1;
    }
    
    return lstat (path, &st) || !S_ISDIR (st.st_mode) ? -1 : 0;

}

static int create_directory_tree (char *path) {

    const char *separators = "/";
    struct stat st;
    
    char *p, *end;
    char separator;
    
    int ret;
    
    if (!stat (path, &st)) {
        return S_ISDIR (st.st_mode) ? 0 : -1;
    }
    
    if (errno != ENOENT || !*path) {
        return -1;
    }
    
    end = path + strlen (path);
    
    while (end > path && strchr (separators, end[-1])) {
        end--;
    }
    
    if (end == path) {
        return -1;
    }
    
    p = end;
    
    while (p > path && !strchr (separators, p[-1])) {
        p--;
    }
    
    while (p > path && strchr (separators, p[-1])) {
        p--;
    }
    
    if (p > path) {
    
        separator = *p;
        *p = '\0';
        
        ret = create_directory_tree (path);
        *p = separator;
        
        if (ret) {
            return -1;
        }
    
    }
    
    separator = *end;
    *end = '\0';
    
    ret = ensure_directory (path);
    *end = separator;
    
    return ret;

}

static uint32_t update_crc (uint32_t crc, const unsigned char *data, size_t size) {

    int bit;
    
    while (size--) {
    
        crc ^= *data++;
        
        for (bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320UL : 0);
        }
    
    }
    
    return crc;

}

static int install_file (struct pkg_reader *r, struct pkg_file *f, const char *directory, int last, uint64_t total, pkg_progress_callback progress, void *context) {

    size_t prefix = strlen (directory), length = strlen (f->dest), count;
    
    uint64_t remaining = f->size;
    uint32_t crc = 0xFFFFFFFFUL;
    
    unsigned char buf[4096];
    char *path, *p;
    
    FILE *fp;
    int fd, ret = -1;
    
    if (prefix > (size_t) -1 - length - 2 || !(path = malloc (prefix + length + 2))) {
        return -1;
    }
    
    memcpy (path, directory, prefix);
    
    if (prefix && path[prefix - 1] != '/') {
        path[prefix++] = '/';
    }
    
    strcpy (path + prefix, f->dest);
    
    for (p = path + prefix; *p; p++) {
    
        if (*p == '/') {
        
            *p = '\0';
            
            if (ensure_directory (path)) {
                goto done;
            }
            
            *p = '/';
        
        }
    
    }
    
    fd = open (path, O_WRONLY | O_CREAT | O_TRUNC, 0755);
    
    if (fd < 0) {
        goto done;
    }
    
    fp = fdopen (fd, "wb");
    
    if (!fp) {
    
        close (fd);
        
        remove (path);
        goto done;
    
    }
    
    while (remaining) {
    
        count = remaining > sizeof (buf) ? sizeof (buf) : (size_t) remaining;
        
        if (pkg_reader_read (r, buf, count) || fwrite (buf, 1, count, fp) != count) {
            break;
        }
        
        crc = update_crc (crc, buf, count);
        remaining -= count;
        
        if (progress && r->remaining) {
            progress (total - r->remaining, total, context);
        }
    
    }
    
    if (!remaining && (crc ^ 0xFFFFFFFFUL) == f->crc32 && (!last || (!pkg_reader_finish (r) && fgetc (r->fp) == EOF && !ferror (r->fp)))) {
        ret = 0;
    }
    
    if (fclose (fp) || ret) {
    
        ret = -1;
        remove (path);
    
    }
    
done:
    
    free (path);
    return ret;

}

int pkg_install_package_with_progress (const char *package, const char *directory, pkg_progress_callback progress, void *context) {

    struct pkg_header h;
    struct pkg_reader r;
    struct pkg_file *files = 0;
    
    FILE *fp;
    int ret = -1;
    
    char *control = 0, *root;
    uint64_t size, i;
    
    if (!(root = malloc (strlen (directory) + 1))) {
    
        report_at (program_name, 0, REPORT_ERROR, "memory full");
        return -1;
    
    }
    
    strcpy (root, directory);
    
    ret = create_directory_tree (root);
    free (root);
    
    if (ret) {
    
        report_at (program_name, 0, REPORT_ERROR, "failed to create installation directory '%s'", directory);
        return -1;
    
    }
    
    ret = 1;
    
    if (!(fp = fopen (package, "rb"))) {
    
        report_at (program_name, 0, REPORT_ERROR, "failed to open '%s' for reading", package);
        return -1;
    
    }
    
    if (pkg_read_header (fp, &h) || h.metadata_size >= (size_t) -1 || h.file_table_size > (size_t) -1 - 1 - h.metadata_size || h.file_count > (size_t) -1 / sizeof (*files)) {
        goto invalid;
    }
    
    size = h.metadata_size + h.file_table_size;
    
    if ((h.control_compression == PKG_COMPRESS_NONE && h.control_size != size) || (h.control_compression == PKG_COMPRESS_CHC && size / 85 > h.control_size)) {
        goto invalid;
    }
    
    if (!(control = malloc ((size_t) size + 1)) || !(files = malloc ((size_t) h.file_count * sizeof (*files)))) {
    
        report_at (program_name, 0, REPORT_ERROR, "memory full");
        goto done;
    
    }
    
    pkg_reader_initialize (&r, fp, h.control_compression, h.control_size, size);
    
    if (pkg_reader_read (&r, (unsigned char *) control, (size_t) size) || pkg_reader_finish (&r) || memchr (control, '\0', (size_t) size)) {
        goto invalid;
    }
    
    control[size] = '\0';
    
    if (read_file_table (files, &h, control + h.metadata_size)) {
        goto invalid;
    }
    
    if ((h.payload_compression == PKG_COMPRESS_NONE && h.payload_size != h.unpacked_payload_size) || (h.payload_compression == PKG_COMPRESS_CHC && h.unpacked_payload_size / 85 > h.payload_size)) {
        goto invalid;
    }
    
    pkg_reader_initialize (&r, fp, h.payload_compression, h.payload_size, h.unpacked_payload_size);
    
    for (i = 0; i < h.file_count; i++) {
    
        if (install_file (&r, &files[i], directory, i == h.file_count - 1, h.unpacked_payload_size, progress, context)) {
        
            report_at (program_name, 0, REPORT_ERROR, "failed to install '%s'", files[i].dest);
            goto done;
        
        }
    
    }
    
    ret = 0;
    goto done;

invalid:

    report_at (program_name, 0, REPORT_ERROR, "invalid package '%s'", package);

done:

    free (control);
    free (files);
    
    fclose (fp);
    
    if (!ret && progress) {
        progress (h.unpacked_payload_size, h.unpacked_payload_size, context);
    }
    
    return ret;

}

int pkg_install_package (const char *package, const char *directory) {
    return pkg_install_package_with_progress (package, directory, 0, 0);
}
