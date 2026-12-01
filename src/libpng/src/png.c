/******************************************************************************
 * @file            png.c
 *****************************************************************************/
#include    <stdint.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <string.h>
#include    <image.h>

struct png_bits {

    const uint8_t *data;
    
    size_t size, offset;
    uint32_t bits, count;
    
    int error;

};

struct png_tree {

    uint16_t counts[16];
    uint16_t symbols[288];

};

static uint32_t png_read32 (const uint8_t *p) {
    return ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | p[3];
}

static uint32_t png_crc (uint32_t crc, const uint8_t *p, size_t size) {

    uint32_t i;
    
    while (size--) {
    
        crc ^= *p++;
        
        for (i = 0; i < 8; i++) {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320U : 0);
        }
    
    }
    
    return crc;

}

static uint32_t png_bits_read (struct png_bits *bits, uint32_t count) {

    uint32_t value;
    
    while (bits->count < count) {
    
        if (bits->offset == bits->size) {
        
            bits->error = 1;
            return 0;
        
        }
        
        bits->bits |= (uint32_t) bits->data[bits->offset++] << bits->count;
        bits->count += 8;
    
    }
    
    value = bits->bits & ((1U << count) - 1);
    
    bits->bits >>= count;
    bits->count -= count;
    
    return value;

}

static int png_tree_build (struct png_tree *tree, const uint8_t *lengths, uint32_t count, int allow_empty) {

    uint32_t offsets[16], i;
    int left = 1;
    
    memset (tree, 0, sizeof (*tree));
    
    for (i = 0; i < count; i++) {
    
        if (lengths[i] > 15) {
            return 1;
        }
        
        tree->counts[lengths[i]]++;
    
    }
    
    if (tree->counts[0] == count) {
        return !allow_empty;
    }
    
    for (i = 1; i <= 15; i++) {
    
        left = (left << 1) - tree->counts[i];
        
        if (left < 0) {
            return 1;
        }
    
    }
    
    if (left && !(tree->counts[1] == 1 && tree->counts[0] == count - 1)) {
        return 1;
    }
    
    offsets[1] = 0;
    
    for (i = 1; i < 15; i++) {
        offsets[i + 1] = offsets[i] + tree->counts[i];
    }
    
    for (i = 0; i < count; i++) {
    
        if (lengths[i]) {
        
            tree->symbols[offsets[lengths[i]]] = (uint16_t) i;
            offsets[lengths[i]]++;
        
        }
    
    }
    
    return 0;

}

static int png_tree_read (struct png_bits *bits, const struct png_tree *tree) {

    uint32_t code = 0, first = 0, index = 0, count, length;
    
    for (length = 1; length <= 15; length++) {
    
        code = (code << 1) | png_bits_read (bits, 1);
        
        if (bits->error) {
            return -1;
        }
        
        count = tree->counts[length];
        
        if (code >= first && code - first < count) {
            return tree->symbols[index + code - first];
        }
        
        index += count;
        first = (first + count) << 1;
    
    }
    
    return -1;

}

static int png_dynamic_trees (struct png_bits *bits, struct png_tree *literal, struct png_tree *distance) {

    static const uint8_t order[] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    
    struct png_tree code;
    uint8_t lengths[320], code_lengths[19] = { 0 };
    
    uint32_t nl, nd, nc, i, repeat, value;
    int symbol;
    
    nl = png_bits_read (bits, 5) + 257;
    nd = png_bits_read (bits, 5) + 1;
    nc = png_bits_read (bits, 4) + 4;
    
    if (bits->error || nl > 286) {
        return 1;
    }
    
    for (i = 0; i < nc; i++) {
        code_lengths[order[i]] = (uint8_t) png_bits_read (bits, 3);
    }
    
    if (bits->error || png_tree_build (&code, code_lengths, 19, 0)) {
        return 1;
    }
    
    for (i = 0; i < nl + nd;) {
    
        symbol = png_tree_read (bits, &code);
        
        if (symbol < 0) {
            return 1;
        }
        
        if (symbol < 16) {
        
            lengths[i++] = (uint8_t) symbol;
            continue;
        
        }
        
        value = 0;
        
        if (symbol == 16) {
        
            if (!i) {
                return 1;
            }
            
            value = lengths[i - 1];
            repeat = png_bits_read (bits, 2) + 3;
        
        } else if (symbol == 17) {
            repeat = png_bits_read (bits, 3) + 3;
        } else {
            repeat = png_bits_read (bits, 7) + 11;
        }
        
        if (bits->error || repeat > nl + nd - i) {
            return 1;
        }
        
        while (repeat--) {
            lengths[i++] = (uint8_t) value;
        }
    
    }
    
    return !lengths[256] || png_tree_build (literal, lengths, nl, 0) || png_tree_build (distance, lengths + nl, nd, 1);

}

static int png_inflate (const uint8_t *data, size_t size, uint8_t *output, size_t capacity) {

    static const uint16_t length_base[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const uint8_t length_extra[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const uint16_t distance_base[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    
    struct png_bits bits;
    struct png_tree literal, distance;
    
    uint8_t lengths[288];
    
    uint32_t final, type, length, offset, i, inverse, window;
    uint32_t a = 1, b = 0;
    
    size_t used = 0, j;
    int symbol;
    
    if (size < 6 || (data[0] & 15) != 8 || (data[0] >> 4) > 7 || (data[1] & 32) || (((uint32_t) data[0] << 8) | data[1]) % 31) {
        return 1;
    }
    
    window = 1U << ((data[0] >> 4) + 8);
    memset (&bits, 0, sizeof (bits));
    
    bits.data = data + 2;
    bits.size = size - 6;
    
    do {
    
        final = png_bits_read (&bits, 1);
        type = png_bits_read (&bits, 2);
        
        if (bits.error || type == 3) {
            return 1;
        }
        
        if (!type) {
        
            bits.bits = bits.count = 0;
            
            length = png_bits_read (&bits, 16);
            inverse = png_bits_read (&bits, 16);
            
            if (bits.error || (length ^ inverse) != 65535U || length > capacity - used) {
                return 1;
            }
            
            while (length--) {
                output[used++] = (uint8_t) png_bits_read (&bits, 8);
            }
            
            if (bits.error) {
                return 1;
            }
            
            continue;
        
        }
        
        if (type == 1) {
        
            for (i = 0; i < 288; i++) {
                lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            }
            
            if (png_tree_build (&literal, lengths, 288, 0)) {
                return 1;
            }
            
            memset (lengths, 5, 32);
            
            if (png_tree_build (&distance, lengths, 32, 0)) {
                return 1;
            }
        
        } else if (png_dynamic_trees (&bits, &literal, &distance)) {
            return 1;
        }
        
        for (;;) {
        
            symbol = png_tree_read (&bits, &literal);
            
            if (symbol < 0 || symbol > 285) {
                return 1;
            }
            
            if (symbol == 256) {
                break;
            }
            
            if (symbol < 256) {
            
                if (used == capacity) {
                    return 1;
                }
                
                output[used++] = (uint8_t) symbol;
                continue;
            
            }
            
            symbol -= 257;
            
            length = length_base[symbol] + png_bits_read (&bits, length_extra[symbol]);
            symbol = png_tree_read (&bits, &distance);
            
            if (symbol < 0 || symbol > 29) {
                return 1;
            }
            
            offset = distance_base[symbol] + png_bits_read (&bits, symbol < 4 ? 0 : (uint32_t) (symbol / 2 - 1));
            
            if (bits.error || offset > window || offset > used || length > capacity - used) {
                return 1;
            }
            
            while (length--) {
            
                output[used] = output[used - offset];
                used++;
            
            }
        
        }
    
    } while (!final);
    
    if (used != capacity || bits.offset != bits.size) {
        return 1;
    }
    
    for (j = 0; j < used; j++) {
    
        a = (a + output[j]) % 65521U;
        b = (b + a) % 65521U;
    
    }
    
    return ((b << 16) | a) != png_read32 (data + size - 4);

}

static uint32_t png_paeth (uint32_t a, uint32_t b, uint32_t c) {

    int p = (int) a + (int) b - (int) c;
    int pa = p - (int) a, pb = p - (int) b, pc = p - (int) c;
    
    pa = pa < 0 ? -pa : pa;
    pb = pb < 0 ? -pb : pb;
    pc = pc < 0 ? -pc : pc;
    
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;

}

uint8_t *image_load_png (const char *path, uint32_t *width, uint32_t *height) {

    static const uint8_t signature[] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    FILE *fp;
    
    uint8_t header[8], ihdr[13], check[4], chunk[256];
    uint8_t *compressed = 0, *temp, *raw = 0, *pixels = 0, *row, *previous;
    
    uint32_t w = 0, h = 0, length, remaining, crc;
    size_t used = 0, channels = 0, stride, raw_size, i, j, n;
    
    uint32_t filter, a, b, c;
    int seen_header = 0, seen_data = 0, ended_data = 0;
    
    if (!path || !width || !height || !(fp = fopen (path, "rb"))) {
        return 0;
    }
    
    if (fread (header, 1, sizeof (header), fp) != sizeof (header) || memcmp (header, signature, sizeof (signature))) {
        goto finish;
    }
    
    for (;;) {
    
        if (fread (header, 1, sizeof (header), fp) != sizeof (header)) {
            goto finish;
        }
        
        length = png_read32 (header);
        crc = png_crc (0xFFFFFFFFU, header + 4, 4);
        
        if (length > 0x7FFFFFFFU || (!seen_header && memcmp (header + 4, "IHDR", 4))) {
            goto finish;
        }
        
        if (!memcmp (header + 4, "IHDR", 4)) {
        
            if (seen_header || length != sizeof (ihdr) || fread (ihdr, 1, sizeof (ihdr), fp) != sizeof (ihdr)) {
                goto finish;
            }
            
            crc = png_crc (crc, ihdr, sizeof (ihdr));
            w = png_read32 (ihdr);
            h = png_read32 (ihdr + 4);
            
            if (!w || !h || w > 0x7FFFFFFFU || h > 0x7FFFFFFFU || ihdr[8] != 8 || ihdr[10] || ihdr[11] || ihdr[12]) {
                goto finish;
            }
            
            switch (ihdr[9]) {
            
                case 0:
                
                    channels = 1;
                    break;
                
                case 2:
                
                    channels = 3;
                    break;
                
                case 4:
                
                    channels = 2;
                    break;
                
                case 6:
                
                    channels = 4;
                    break;
                
                default:
                
                    goto finish;
            
            }
            
            if (w > (SIZE_MAX - 1) / channels || h > SIZE_MAX / ((size_t) w * channels + 1) || w > SIZE_MAX / 4 / h) {
                goto finish;
            }
            
            seen_header = 1;
        
        } else if (!memcmp (header + 4, "IDAT", 4)) {
        
            if (ended_data || length > SIZE_MAX - used) {
                goto finish;
            }
            
            if (length) {
            
                if (!(temp = realloc (compressed, used + length))) {
                    goto finish;
                }
                
                compressed = temp;
                
                if (fread (compressed + used, 1, length, fp) != length) {
                    goto finish;
                }
                
                crc = png_crc (crc, compressed + used, length);
                used += length;
            
            }
            
            seen_data = 1;
        
        } else if (!memcmp (header + 4, "IEND", 4)) {
        
            if (length || !seen_data || fread (check, 1, 4, fp) != 4 || (crc ^ 0xFFFFFFFFU) != png_read32 (check)) {
                goto finish;
            }
            
            break;
        
        } else {
        
            if ((!(header[4] & 32) && memcmp (header + 4, "PLTE", 4)) || !memcmp (header + 4, "tRNS", 4)) {
                goto finish;
            }
            
            if (seen_data) {
                ended_data = 1;
            }
            
            remaining = length;
            
            while (remaining) {
            
                n = remaining < sizeof (chunk) ? remaining : sizeof (chunk);
                
                if (fread (chunk, 1, n, fp) != n) {
                    goto finish;
                }
                
                crc = png_crc (crc, chunk, n);
                remaining -= (uint32_t) n;
            
            }
        
        }
        
        if (fread (check, 1, 4, fp) != 4 || (crc ^ 0xFFFFFFFFU) != png_read32 (check)) {
            goto finish;
        }
    
    }
    
    stride = (size_t) w * channels + 1;
    raw_size = stride * h;
    
    if (!(raw = malloc (raw_size)) || png_inflate (compressed, used, raw, raw_size)) {
        goto finish;
    }
    
    for (i = 0; i < h; i++) {
    
        row = raw + i * stride + 1;
        
        previous = i ? row - stride : 0;
        filter = row[-1];
        
        if (filter > 4) {
            goto finish;
        }
        
        for (j = 0; j < stride - 1; j++) {
        
            a = j >= channels ? row[j - channels] : 0;
            
            b = previous ? previous[j] : 0;
            c = previous && j >= channels ? previous[j - channels] : 0;
            
            switch (filter) {
            
                case 1:
                
                    row[j] = (uint8_t) (row[j] + a);
                    break;
                
                case 2:
                
                    row[j] = (uint8_t) (row[j] + b);
                    break;
                
                case 3:
                
                    row[j] = (uint8_t) (row[j] + (a + b) / 2);
                    break;
                
                case 4:
                
                    row[j] = (uint8_t) (row[j] + png_paeth (a, b, c));
                    break;
            
            }
        
        }
    
    }
    
    if (!(pixels = malloc ((size_t) w * h * 4))) {
        goto finish;
    }
    
    for (i = 0; i < h; i++) {
    
        row = raw + i * stride + 1;
        temp = pixels + i * (size_t) w * 4;
        
        for (j = 0; j < w; j++, row += channels, temp += 4) {
        
            temp[0] = row[0];
            
            temp[1] = channels < 3 ? row[0] : row[1];
            temp[2] = channels < 3 ? row[0] : row[2];
            
            temp[3] = channels == 2 || channels == 4 ? row[channels - 1] : 255;
        
        }
    
    }
    
    *width = w;
    *height = h;

finish:
    
    free (raw);
    free (compressed);
    
    fclose (fp);
    return pixels;

}
