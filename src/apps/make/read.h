/******************************************************************************
 * @file            read.h
 *****************************************************************************/
#ifndef     _READ_H
#define     _READ_H

void read_memory_makefile (const char *filename, unsigned long line_no, char *memory);
int read_makefile (const char *filename);

struct nameseq {

    char *name;
    struct nameseq *next;

};

void record_files (const char *filename, unsigned long line_no, struct nameseq *filenames, char *commands, size_t commands_idx, char *depstr);
void *parse_nameseq (char *line, size_t size);

#endif      /* _READ_H */
