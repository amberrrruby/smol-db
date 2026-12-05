#ifndef PAGER_H
#define PAGER_H

#include <stdint.h>
#include <unistd.h>   // pread, pwrite, lseek, read, write, close
#include <fcntl.h>    // open, O_RDWR, O_CREAT
#include <stdlib.h>   // calloc, free
#include <stdio.h>    // fprintf

#define PAGE_SIZE 4096
#define MAX_PAGES 2048

typedef uint8_t Page;

typedef struct Pager {
    int fd;
    uint32_t num_pages;
} Pager;

Pager* pager_open(const char* filename);
void pager_read_page(Pager* pgr, uint32_t page_num, Page* dest);
void pager_write_page(Pager* pgr, uint32_t page_num, Page* src);
void pager_alloc_page(Pager* pgr, uint32_t* new_page_num);
void pager_free_page(Pager* pgr, uint32_t page_number);
void pager_close(Pager* pgr); // not in charge of flushing anymore

#endif
