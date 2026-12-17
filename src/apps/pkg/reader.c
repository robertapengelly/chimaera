/******************************************************************************
 * @file            reader.c
 *****************************************************************************/
#include    <string.h>
#include    "pkg.h"

static uint64_t read_integer (const unsigned char *p, size_t size) {

    uint64_t value = 0;
    
    while (size) {
        value = (value << 8) | p[--size];
    }
    
    return value;

}

int pkg_read_header (FILE *fp, struct pkg_header *h) {

    unsigned char b[64];
    
    if (fread (b, 1, sizeof (b), fp) != sizeof (b) || memcmp (b, PKG_MAGIC, 4) || read_integer (b + 4, 4) != PKG_VERSION) {
        return -1;
    }
    
    h->metadata_size = read_integer (b + 8, 8);
    h->file_table_size = read_integer (b + 16, 8);
    h->payload_size = read_integer (b + 24, 8);
    h->file_count = read_integer (b + 32, 8);
    h->control_compression = (uint32_t) read_integer (b + 40, 4);
    h->control_size = read_integer (b + 44, 8);
    h->payload_compression = (uint32_t) read_integer (b + 52, 4);
    h->unpacked_payload_size = read_integer (b + 56, 8);
    
    if (h->control_compression > PKG_COMPRESS_CHC || h->payload_compression > PKG_COMPRESS_CHC || !h->file_count || h->file_count > h->file_table_size / 8) {
        return -1;
    }
    
    return 0;

}

void pkg_reader_initialize (struct pkg_reader *r, FILE *fp, uint32_t compression, uint64_t stored, uint64_t size) {

    memset (r, 0, sizeof (*r));
    
    r->fp = fp;
    r->compression = compression;
    r->stored = stored;
    r->remaining = size;

}

static int reader_byte (struct pkg_reader *r) {

    int ch;
    
    if (!r->stored || (ch = fgetc (r->fp)) == EOF) {
        return -1;
    }
    
    r->stored--;
    return ch;

}

int pkg_reader_read (struct pkg_reader *r, unsigned char *out, size_t size) {

    int tag, count, low, high, ch;
    
    if (size > r->remaining) {
        return -1;
    }
    
    if (r->compression == PKG_COMPRESS_NONE) {
    
        if (size > r->stored || fread (out, 1, size, r->fp) != size) {
            return -1;
        }
        
        r->stored -= size;
        r->remaining -= size;
        
        return 0;
    
    }
    
    if (r->compression != PKG_COMPRESS_CHC) {
        return -1;
    }
    
    while (size--) {
    
        if (!r->count) {
        
            tag = reader_byte (r);
            
            if (tag == CHC_TAG_MATCH) {
            
                low = reader_byte (r);
                high = reader_byte (r);
                count = reader_byte (r);
                
                if (low < 0 || high < 0 || count < CHC_MIN_MATCH) {
                    return -1;
                }
                
                r->distance = (unsigned int) low | ((unsigned int) high << 8);
                
                if (!r->distance || r->distance > CHC_WINDOW || r->distance > r->produced) {
                    return -1;
                }
            
            } else if (tag == CHC_TAG_LITERAL || tag == CHC_TAG_RLE) {
            
                count = reader_byte (r);
                
                if (count <= 0) {
                    return -1;
                }
                
                if (tag == CHC_TAG_RLE) {
                
                    if ((ch = reader_byte (r)) < 0) {
                        return -1;
                    }
                    
                    r->value = (unsigned int) ch;
                
                }
            
            } else {
                return -1;
            }
            
            if ((uint64_t) count > r->remaining) {
                return -1;
            }
            
            r->tag = (unsigned int) tag;
            r->count = (unsigned int) count;
        
        }
        
        if (r->tag == CHC_TAG_LITERAL) {
        
            if ((ch = reader_byte (r)) < 0) {
                return -1;
            }
        
        } else if (r->tag == CHC_TAG_RLE) {
            ch = (int) r->value;
        } else {
            ch = r->window[(r->produced - r->distance) % CHC_WINDOW];
        }
        
        *out++ = (unsigned char) ch;
        r->window[r->produced % CHC_WINDOW] = (unsigned char) ch;
        
        r->produced++;
        r->remaining--;
        r->count--;
    
    }
    
    return 0;

}

int pkg_reader_finish (struct pkg_reader *r) {

    if (r->remaining || r->count) {
        return -1;
    }
    
    if (r->compression == PKG_COMPRESS_CHC && reader_byte (r) != CHC_TAG_END) {
        return -1;
    }
    
    return r->stored ? -1 : 0;

}
