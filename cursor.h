#ifndef CURSOR_H
#define CURSOR_H

#include <stdbool.h>
#include "btree.h"

typedef struct Cursor Cursor;

Cursor* cursor_table_start(BTree*);
Cursor* cursor_table_find(BTree*, uint32_t key);
bool    cursor_at_end(Cursor*);
Row*    cursor_get_row(Cursor*);
void    cursor_advance(Cursor*);
void    cursor_previous(Cursor*);
void    cursor_insert(Cursor*, Row*);
void    cursor_delete(Cursor*);
void    cursor_close(Cursor*);
BTree*  cursor_get_btree(Cursor* cursor);

#endif
