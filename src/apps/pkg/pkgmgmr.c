/******************************************************************************
 * @file            pkgmgmr.c
 *****************************************************************************/
#include    <sys/mount.h>
#include    <sys/stat.h>

#include    <ctype.h>
#include    <dirent.h>
#include    <errno.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <unistd.h>

#include    "pkg.h"

static int package_name (const char *name) {

    size_t length = strlen (name);
    
    if (length < 4) {
        return 0;
    }
    
    name += length - 4;
    return name[0] == '.' && tolower ((unsigned char) name[1]) == 'p' && tolower ((unsigned char) name[2]) == 'k' && tolower ((unsigned char) name[3]) == 'g';

}

static int list_package (const char *path, uint64_t file_size) {

    struct pkg_header h;
    struct pkg_reader r;
    
    char *metadata = 0, *p, *line, *value;
    const char *name = 0, *version = 0, *arch = 0, *desc = 0;
    
    uint64_t size;
    FILE *fp;
    
    int ret = -1;
    
    if (!(fp = fopen (path, "rb"))) {
        return -1;
    }
    
    if (pkg_read_header (fp, &h) || !h.metadata_size || h.metadata_size >= (size_t) -1 || h.file_table_size > UINT64_MAX - h.metadata_size) {
        goto done;
    }
    
    if (file_size < 64 || h.control_size > file_size - 64 || h.payload_size != file_size - 64 - h.control_size) {
        goto done;
    }
    
    size = h.metadata_size + h.file_table_size;
    
    if ((h.control_compression == PKG_COMPRESS_NONE && h.control_size != size) || (h.control_compression == PKG_COMPRESS_CHC && size / 85 > h.control_size)) {
        goto done;
    }
    
    if (!(metadata = malloc ((size_t) h.metadata_size + 1))) {
        goto done;
    }
    
    pkg_reader_initialize (&r, fp, h.control_compression, h.control_size, size);
    
    if (pkg_reader_read (&r, (unsigned char *) metadata, (size_t) h.metadata_size) || memchr (metadata, '\0', (size_t) h.metadata_size)) {
        goto done;
    }
    
    metadata[h.metadata_size] = '\0';
    p = metadata;
    
    while (*p) {
    
        if (!(line = strchr (p, '\n'))) {
            goto done;
        }
        
        *line = '\0';
        
        if (!(value = strchr (p, '='))) {
            goto done;
        }
        
        *value++ = '\0';
        
        if (!strcmp (p, "name")) {
            if (name) { goto done; }
            name = value;
        } else if (!strcmp (p, "version")) {
            if (version) { goto done; }
            version = value;
        } else if (!strcmp (p, "arch")) {
            if (arch) { goto done; }
            arch = value;
        } else if (!strcmp (p, "description")) {
            if (desc) { goto done; }
            desc = value;
        }
        
        for (; *value; value++) {
        
            if ((unsigned char) *value < ' ' || *value == 0x7f) {
                goto done;
            }
        
        }
        
        p = line + 1;
    
    }
    
    if (!name || !*name || !version || !*version || !arch || !*arch) {
        goto done;
    }
    
    printf ("%s  %s  %s  %s\n", name, version, arch, desc ? desc : "");
    ret = 0;

done:

    free (metadata);
    fclose (fp);
    
    return ret;

}

int main (int argc, char **argv) {

    const char *source = argc > 1 ? argv[1] : "/dev/disk01", *directory = source;
    size_t prefix = strlen (directory), length;
    
    struct stat st;
    int found = 0, ret = EXIT_SUCCESS;
    
    struct dirent *entry;
    DIR *dir;
    
    char target[sizeof ("/pkgmgmr-") + 3 * sizeof (pid_t)];
    int mounted = 0;
    
    char *path;
    
    if (argc > 2 || !prefix) {
    
        fprintf (stderr, "Usage: %s [directory|device]\n", argv[0]);
        return EXIT_FAILURE;
    
    }
    
    if (stat (source, &st)) {
    
        fprintf (stderr, "Failed to stat '%s'\n", source);
        return EXIT_FAILURE;
    
    }
    
    if (S_ISBLK (st.st_mode)) {
    
        snprintf (target, sizeof (target), "/pkgmgmr-%d", getpid ());
        
        if (mkdir (target, 0700)) {
        
            fprintf (stderr, "Failed to create '%s': %s\n", target, strerror (errno));
            return EXIT_FAILURE;
        
        }
        
        if (mount (source, target, "msdos", MS_RDONLY, 0)) {
        
            fprintf (stderr, "Failed to mount '%s': %s\n", source, strerror (errno));
            
            if (rmdir (target)) {
                fprintf (stderr, "Failed to remove '%s': %s\n", target, strerror (errno));
            }
            
            return EXIT_FAILURE;
        
        }
        
        mounted = 1;
        
        directory = target;
        prefix = strlen (directory);
    
    }
    
    if (!(dir = opendir (directory))) {
    
        fprintf (stderr, "Failed to open '%s'\n", directory);
        
        ret = EXIT_FAILURE;
        goto done;
    
    }
    
    printf ("Packages on %s:\n\n", source);
    
    for (;;) {
    
        errno = 0;
        
        if (!(entry = readdir (dir))) {
        
            if (errno) {
            
                fprintf (stderr, "Failed to read '%s'\n", directory);
                ret = EXIT_FAILURE;
            
            }
            
            break;
        
        }
        
        if (!package_name (entry->d_name)) {
            continue;
        }
        
        length = strlen (entry->d_name);
        
        if (prefix > (size_t) -1 - length - 2 || !(path = malloc (prefix + length + 2))) {
        
            fprintf (stderr, "memory full\n");
            
            ret = EXIT_FAILURE;
            break;
        
        }
        
        strcpy (path, directory);
        
        if (path[prefix - 1] != '/') {
            strcat (path, "/");
        }
        
        strcat (path, entry->d_name);
        
        if (stat (path, &st)) {
        
            fprintf (stderr, "Failed to stat '%s'\n", path);
            ret = EXIT_FAILURE;
        
        } else if (S_ISREG (st.st_mode)) {
        
            if (st.st_size < 0 || list_package (path, (uint64_t) st.st_size)) {
            
                fprintf (stderr, "Failed to read package '%s'\n", path);
                ret = EXIT_FAILURE;
            
            } else {
                found = 1;
            }
        
        }
        
        free (path);
    
    }
    
    if (closedir (dir)) {
    
        fprintf (stderr, "Failed to close '%s'\n", directory);
        ret = EXIT_FAILURE;
    
    }
    
    if (!found && ret == EXIT_SUCCESS) {
        printf ("No packages found.\n");
    }
    
done:
    
    if (mounted) {
    
        if (umount (target)) {
        
            fprintf (stderr, "Failed to unmount '%s': %s\n", target, strerror (errno));
            ret = EXIT_FAILURE;
        
        } else if (rmdir (target)) {
        
            fprintf (stderr, "Failed to remove '%s': %s\n", target, strerror (errno));
            ret = EXIT_FAILURE;
        
        }
    
    }
    
    return ret;

}
