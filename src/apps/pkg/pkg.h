/******************************************************************************
 * @file            pkg.h
 *****************************************************************************/
#ifndef     _PKG_H
#define     _PKG_H

#include    <stdint.h>

struct pkg_file {

    char *source, *dest;
    
    uint64_t size, offset;
    uint32_t crc32;

};

struct pkg_manifest {

    char *name, *arch;
    char *desc, *version;
    
    struct pkg_file *files;
    uint64_t file_count, file_capacity;

};

struct pkg_header {

    char magic[4];
    uint32_t version;
    
    uint64_t metadata_size;
    uint64_t file_table_size;
    
    uint64_t payload_size;
    uint64_t file_count;
    
    uint32_t control_compression;
    uint64_t control_size;
    
    uint32_t payload_compression;
    uint64_t unpacked_payload_size;

};

#include    <stdio.h>

struct pkg_state {

    const char *ifile, *ofile;
    
    const char **args;
    long nb_args;
    
    struct pkg_manifest manifest;
    FILE *ofp;
    
    int install;

};

#define     PKG_MAGIC                   "CPKG"
#define     PKG_VERSION                 3

extern struct pkg_state *state;
extern const char *program_name;

#define     PKG_COMPRESS_NONE           0
#define     PKG_COMPRESS_CHC            1

#define     CHC_TAG_LITERAL             0x00
#define     CHC_TAG_RLE                 0x01
#define     CHC_TAG_MATCH               0x02
#define     CHC_TAG_END                 0xff

#define     CHC_MIN_MATCH               4
#define     CHC_WINDOW                  4096

struct pkg_reader {

    FILE *fp;
    
    uint64_t stored, remaining, produced;
    uint32_t compression;
    
    unsigned int tag, count, distance, value;
    unsigned char window[CHC_WINDOW];

};

void pkg_reader_initialize (struct pkg_reader *r, FILE *fp, uint32_t compression, uint64_t stored, uint64_t size);
int pkg_read_header (FILE *fp, struct pkg_header *h);

int pkg_reader_read (struct pkg_reader *r, unsigned char *out, size_t size);
int pkg_reader_finish (struct pkg_reader *r);

typedef void (*pkg_progress_callback) (uint64_t completed, uint64_t total, void *context);

int pkg_install_package (const char *package, const char *directory);
int pkg_install_package_with_progress (const char *package, const char *directory, pkg_progress_callback progress, void *context);

#endif      /* _PKG_H */
