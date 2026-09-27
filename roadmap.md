# Storage Engine — Extension Roadmap

Extends the completed B+ tree (Stages 0–11) toward the full scope in SCOPE.md.
Structured as two iterations: the first learns the implementation (allowed to be messy),
the second is a clean rewrite that ships as the resume artifact.

**Stack:** C11, no external deps
**Iteration 1 started:** —
**Iteration 2 started:** —

---

## Iteration 1 — Learning (extend current codebase)

Goal: understand every component by building it. Code quality is secondary.
Each stage introduces one new concept. Messy is fine; wrong is not.

### Status

| Stage | Name | Status |
|---|---|---|
| 0 | Layer Refactor | done |
| 1 | Disk Persistence (pread/pwrite) | done |
| 2 | Buffer Pool — Basic (clock eviction) | done |
| 3 | Buffer Pool — LRU-k Eviction | done |
| 4 | WAL — Write Path | done |
| 5 | WAL — Crash Recovery | done |
| 6 | Page Free List | done |
| 7 | Slotted Page Layout | deferred |
| 8 | Schema Catalog | revisiting now |
| 9 | Multiple Tables | done |
| 10 | Cursor / Iterator API | done |
| 11 | SQL Tokenizer | done |
| 12 | SQL Parser | not started |
| 13 | SQL Executor + REPL | not started |
| 14 | Doubly-Linked Leaf Chain + Reverse Scan | done |
| 15 | Page-Level Reader-Writer Latching | not started |

---

## Stage 0: Layer Refactor

**Goal:** Reorganize the existing codebase into clean layers with no upward dependencies
before adding anything new.

**Concept introduced:** Layered architecture; header-only interfaces; `static inline`
for accessor functions.

**Target file structure:**
```
src/
  pager.h / pager.c          # raw page I/O (currently: static page array → will become file I/O)
  buffer_pool.h / buffer_pool.c   # (stub for now, wire up in Stage 2)
  btree.h / btree.c          # B+ tree logic, calls pager only
  cursor.h / cursor.c        # (stub)
  catalog.h / catalog.c      # (stub)
  sql/
    tokenizer.h / tokenizer.c
    parser.h / parser.c
    executor.h / executor.c
  db.h / db.c                # top-level public API
test/
  test_btree.c               # existing tests, must still pass
Makefile
```

All existing accessor one-liners (`leaf_page_get_cell_count`, etc.) become `static inline`
in their respective headers. No behavioral change — this stage is pure reorganization.

**Checkpoint:** `make test` still passes with zero changes to test logic. `make` produces
no warnings with `-Wall -Wextra -Wpedantic`. No `#include` cycle exists (verify with
`make include-graph` or manual inspection).

**Status:** skipped, done

**Notes:**

---

## Stage 1: Disk Persistence (pread/pwrite)

**Goal:** Replace the in-memory page array in `pager.c` with a file-backed store.
Pages are read from and written to a `.db` file at fixed offsets (`page_no * PAGE_SIZE`).

**Concept introduced:** `open`/`pread`/`pwrite`/`fsync`; fixed-offset page addressing;
separating in-memory state from on-disk state.

**Checkpoint:** Insert 500 rows, call `db_close()` (which flushes all pages and closes
the file), reopen with `db_open()`, scan — all 500 rows present in sorted order.
The `.db` file is a real file on disk (verify with `ls -lh`).

**Status:** done

**Notes:**

---

## Stage 2: Buffer Pool — Basic (Clock Eviction)

**Goal:** Introduce a fixed-size frame array sitting between the B+ tree and the pager.
Pages are pinned into frames on access and evicted when the pool is full. Use clock
(second-chance) eviction for simplicity.

**Concept introduced:** Buffer pool architecture; pin/unpin protocol; dirty-page tracking;
clock eviction; the invariant that a pinned frame is never evicted.

**Implementation notes:**
- Frame array: `Frame frames[POOL_SIZE]`, each with `page_no`, `pin_count`,
  `dirty`, `referenced` (for clock).
- Page table: `uint32_t page_table[MAX_PAGES]` mapping `page_no → frame_id`
  (or a hash map if MAX_PAGES is large).
- `bp_pin(page_no)`: if in pool, increment pin and return; else evict a victim frame
  (clock), read page from disk, return frame_id.
- `bp_unpin(frame_id, dirty)`: decrement pin; mark dirty if requested.
- On evict: if dirty, `pager_write(page_no, page_data)`.

**Checkpoint:** With pool size = 4 and 500 rows across many pages, all rows are still
findable after random access patterns (reads trigger eviction and re-read). Verify that
the total number of `pager_write` calls is less than the total number of `bp_pin` calls
(i.e., caching is actually working).

**Status:** done

**Notes:**

---

## Stage 3: Buffer Pool — LRU-k Eviction

**Goal:** Replace clock eviction with LRU-k (k=2). Track the last 2 access timestamps
per frame; evict the frame whose 2nd-most-recent access is oldest.

**Concept introduced:** LRU-k vs plain LRU; why k=2 resists sequential scan pollution
(a page accessed once has a -∞ second timestamp and is evicted before frequently-used
pages even if recently touched).

**Implementation notes:**
- Add `uint64_t access_history[2]` to each frame (ring buffer of last-2 timestamps).
- Global monotonic timestamp counter, incremented on each `bp_pin`.
- Eviction candidate: frame with minimum `access_history[1]` (older k-th access),
  among unpinned frames.

**Checkpoint:** Sequential scan of a table larger than the buffer pool does not evict
pages that were recently accessed by a point lookup running concurrently. Demonstrate
with a test: pin frame A (frequent), scan 10x pool-size pages sequentially, assert
frame A was not evicted.

**Status:** done

**Notes:**

---

## Stage 4: WAL — Write Path

**Goal:** Before any page is modified, write a log record to an append-only `.wal` file
and `fsync` it. Track LSNs on pages and in the WAL.

**Concept introduced:** Write-ahead logging; LSN (log sequence number); the WAL rule
(a dirty page may not be flushed to disk until its log record is flushed); `fsync`
semantics.

**Log record format:**
```c
typedef struct {
    uint64_t lsn;
    uint32_t page_no;
    uint64_t page_lsn_before;
    uint32_t checksum;           // CRC32 of the above fields
    uint8_t  page_image[PAGE_SIZE];
} WalRecord;
```

**Integration:** Add a `page_lsn` field to the page header (8 bytes). The buffer pool's
eviction path checks: if `frame.page_lsn > wal_flushed_lsn`, flush the WAL before
flushing the page (enforces the WAL rule).

Expose `wal_begin_write(page_no) → lsn` and `wal_flush()` in `wal.h`.

**Checkpoint:** After inserting 100 rows with WAL enabled, the `.wal` file exists and
contains the correct number of records (one per page modified). A hexdump of the WAL
shows valid LSNs in ascending order. The `.db` file may be stale — that is expected
and correct until recovery is implemented.

**Status:** done

**Notes:**

---

## Stage 5: WAL — Crash Recovery

**Goal:** On startup, if a `.wal` file exists, replay it: for each log record whose
`page_lsn > on-disk page_lsn`, write the page image to the `.db` file. Detect torn
(partial) writes via checksum.

**Concept introduced:** Redo recovery; idempotency of redo; torn-write detection;
the recovery guarantee: all committed writes survive, no partial writes appear.

**Recovery algorithm:**
1. Open `.db` file read-write.
2. Open `.wal` file read-only.
3. Read records sequentially. For each record:
   a. Verify checksum; if invalid, stop (torn write — recovery ends here).
   b. Read page `page_no` from `.db`. If `page.page_lsn < record.lsn`, write
      `record.page_image` to `.db` at `page_no * PAGE_SIZE`. `fsync`.
4. Delete the `.wal` file (clean checkpoint).
5. Open normally.

**Checkpoint (crash recovery test):**
1. Insert 200 rows. Mid-insert, call `raise(SIGKILL)` from a subprocess.
2. On restart, assert: all rows inserted before the kill are present; no assertion
   failures from `verify_tree_structure`; no partial/corrupt rows.
   Run this test 10 times with different kill points.

**Status:** done

**Notes:**

---

## Stage 6: Page Free List

**Goal:** When pages are freed (due to tree merge or `DROP TABLE`), add them to a
free list stored in the page-0 header. `pager_alloc()` consults the free list before
extending the file.

**Concept introduced:** Space reclamation; free list as a linked list of page numbers;
the interaction between the free list and WAL (freeing a page must also be logged).

**Page 0 header layout:**
```
[ magic (4B) | version (2B) | free_list_head (4B) | ... ]
```
Freed pages store their `next_free` pointer in their first 4 bytes.

**Checkpoint:** Insert 1000 rows (causing splits, allocating many pages). Delete 900
rows (triggering merges, freeing pages). Insert 900 new rows. Assert that the file
size is not larger than after the initial 1000 inserts (freed pages were reused, not
new pages allocated). Verify with `stat`.

**Status:** done

---

## Stage 7: Slotted Page Layout

**Goal:** Replace the fixed-size cell array with a slotted page layout supporting
variable-length records.

**Concept introduced:** Slotted page; slot directory; heap-style allocation within a
page; compaction; the separation of key (fixed-size, in slot) and value (variable-length,
in page body).

**Page layout:**
```
[header: node_type, is_root, parent, slot_count, free_space_ptr]
[slot[0]: key(8B), offset(2B), length(2B)]
[slot[1]: ...]
...       ← free space →
[record[n-1]]
...
[record[0]]
```

For this stage, keep keys fixed-size (`int64_t`); only values become variable-length.
The B+ tree binary search operates on `slot[i].key` — no change to search logic.

**Checkpoint:** Insert rows with variable-length string fields. Scan returns all rows
correctly. Delete a middle row; the slot is marked as a tombstone (length=0); a
subsequent `page_compact()` call reclaims the space; `verify_tree_structure` passes.

**Status:** deferred to Iteration 2+

**Notes:** Slotted pages require a near-complete rewrite of leaf insertion, scan,
deletion, split, and merge logic. Doing it correctly from the start in Iteration 2
is cleaner than bolting it onto existing leaf code. Fixed-size rows continue through
Stages 8–13. Drop "slotted-page" from the resume bullet until Iteration 2 ships.

---

## Stage 8: Schema Catalog

**Goal:** Reserve page 0 for a schema catalog that stores table definitions (name,
root page, column descriptors). Implement `CREATE TABLE` and `DROP TABLE` as catalog
operations.

**Concept introduced:** Catalog as a special reserved page; column type descriptors;
schema-driven record serialization.

**Checkpoint:** `CREATE TABLE users (id INTEGER PRIMARY KEY, name VARCHAR(64), age INTEGER NOT NULL)`.
Reopen the database. The table definition is restored from page 0. `CREATE TABLE` with
a duplicate name returns an error. `DROP TABLE` removes the entry and adds root page
to the free list.

**Status:** revisiting now.

**Notes:** Width is bounded, but we can do flexible schema. Without it the frontend downstream is useless. Revisiting it to adapt flexible schema.

---

## Stage 9: Multiple Tables

**Goal:** Each table in the catalog maps to its own B+ tree rooted at a distinct page.
All existing tree operations work per-table, identified by table name.

**Concept introduced:** Table handle as a (catalog entry + tree root) pair; isolating
trees per table; the buffer pool is shared across all tables.

**Checkpoint:** Create 3 tables. Insert rows into each. Scan each table — rows are
correctly isolated. Drop one table; the other two are unaffected.

**Status:** done

**Notes:**

---

## Stage 10: Cursor / Iterator API

**Goal:** Introduce the cursor abstraction as the only interface between the executor
(and tests) and the B+ tree. The cursor owns the pin on the current leaf page.

**Concept introduced:** Iterator pattern; cursor ownership of page pins; separating
traversal state from tree structure.

```c
Cursor* cursor_table_start(Table*);
Cursor* cursor_table_find(Table*, int64_t key);
bool    cursor_at_end(Cursor*);
Row*    cursor_get_row(Cursor*);
void    cursor_advance(Cursor*);
void    cursor_insert(Cursor*, Row*);
void    cursor_delete(Cursor*);
void    cursor_close(Cursor*);
```

Also implement doubly-linked leaf chain (add `prev_leaf` pointer alongside `next_leaf`)
and `cursor_prev()` for reverse scan.

**Checkpoint:** Full forward scan matches backward scan in reverse order. Insert via
cursor; lookup via `cursor_table_find`; delete via cursor; lookup again returns miss.
All tests from the B+ tree project still pass, now going through the cursor API.

**Status:** done

**Notes:** check commit body of 396e10e

---

## Stage 11: SQL Tokenizer

**Goal:** Implement a hand-written tokenizer that converts a SQL string into a flat
token array.

**Concept introduced:** Tokenization; keyword vs identifier distinction; literal types.

**Token types:** `TOK_KEYWORD`, `TOK_IDENT`, `TOK_INT`, `TOK_REAL`, `TOK_STRING`,
`TOK_LPAREN`, `TOK_RPAREN`, `TOK_COMMA`, `TOK_SEMI`, `TOK_STAR`, `TOK_OP`, `TOK_EOF`.

**Checkpoint:** Unit test: tokenize 10 representative SQL strings (CREATE, INSERT,
SELECT with WHERE, etc.). Assert exact token type and value sequences. Tokenizing
invalid input (unclosed string, invalid character) returns `TOK_ERROR` at the right
position.

**Status:** done

**Notes:** check handoff notes

---

## Stage 12: SQL Parser

**Goal:** Recursive descent parser consuming the token array and producing a statement
union (one struct per statement type).

**Concept introduced:** Recursive descent parsing; AST-lite (flat statement structs,
not a full AST); error reporting with position.

**Statement structs:** `CreateTableStmt`, `DropTableStmt`, `InsertStmt`, `SelectStmt`
(with `WhereClause`), `DeleteStmt`, `UpdateStmt`.

**Checkpoint:** Parse 15 representative SQL strings. Assert exact struct field values
for each. Parse intentionally malformed SQL; assert that the error message names the
unexpected token. The parser does not access the catalog (pure syntax, no semantics).

**Status:** not started

**Notes:**

---

## Stage 13: SQL Executor + REPL

**Goal:** Wire the parsed statement structs to catalog + cursor operations.
Add a REPL (`db>` prompt) that reads a line, parses, executes, and prints results.

**Concept introduced:** Executor as a statement dispatcher; type-checking values against
schema; index seek vs full scan decision; output formatting.

**Execution rules:**
- `INSERT`: serialize values per schema types, type-check, `cursor_insert`.
- `SELECT *`: if `WHERE pk = val`, use `cursor_table_find`; else full scan with filter.
  Print rows as `col1 | col2 | ...`.
- `DELETE`: full scan with filter, `cursor_delete` on matches.
- `UPDATE`: scan with filter, `cursor_delete` + `cursor_insert` (delete-reinsert).

**Checkpoint:** End-to-end test: create table, insert 50 rows, select with WHERE on pk
(assert 1 row returned), select with WHERE on non-pk column (assert full scan hits),
delete 10 rows, verify scan count, update 5 rows, verify updated values. All via the
REPL, output compared to expected strings.

**Status:** not started

**Notes:**

---

## Stage 14: Doubly-Linked Leaf Chain + Reverse Scan

**This was folded into Stage 10.** If deferred, implement here:
Add `prev_leaf_page_no` to the leaf node header. Update on every split and merge.
Expose `cursor_prev()`. Test: reverse scan matches forward scan reversed.

**Status:** done

**Notes:** check commit body of 396e10e

---

## Stage 15: Page-Level Reader-Writer Latching

**Goal:** Add a `pthread_rwlock_t` to each buffer pool frame. Readers acquire `rdlock`
on pin; writers acquire `wrlock`. B+ tree traversal holds read locks on internal nodes
and upgrades to write lock on the target leaf (and parent on split).

**Concept introduced:** Reader-writer lock; locking discipline for tree traversal;
lock-coupling (crabbing); deadlock prevention via top-down lock ordering.

**Checkpoint:** N=8 reader threads each performing 1000 random lookups, while 1 writer
thread performs 1000 inserts, all concurrently. Run under ThreadSanitizer (`-fsanitize=thread`).
Assert zero data races. Assert all inserted keys are findable after all threads complete.

**Status:** not started

**Notes:**

---

## Out of scope - noted for future

**MVCC:** Requires a transaction ID system, snapshot semantics, an undo log (not
just redo), a version chain per row, and a vacuum process. Depends on BEGIN / COMMIT /
ROLLBACK being implemented first, which requires a WAL redesign. Not an extension
of this engine - a separate project.

---

## Iteration 2 — Polish (clean rewrite, resume artifact)

Start fresh. Apply everything learned in Iteration 1.

**Rules for Iteration 2:**
- One commit per stage, with a meaningful commit message.
- No TODOs left in code at the end of each stage.
- Each layer's header is the public API — it should be readable without the `.c` file.
- `static inline` all page accessors.
- `DESIGN.md` written before coding begins: one paragraph per component explaining the
  design decision, not the implementation. Written for an interviewer, not yourself.
- `README.md`: build instructions, a 3-paragraph project description, the architecture
  diagram from SCOPE.md, and the test command.
- Test suite: every stage has a corresponding test file. `make test` runs all of them.
  Final suite includes the crash recovery test and the ThreadSanitizer concurrency test.
- No `exit()` inside library code. All errors are return values.
- Compile clean with `-Wall -Wextra -Wpedantic -Werror`.

**Stage order for Iteration 2:** identical to Iteration 1, but each stage is written
correctly the first time (no carry-over debt). Estimated total: 8–10 weeks at
~10 hours/week alongside coursework.

---

## What to write in DESIGN.md (before Iteration 2)

One section per component, answering:
- What is this component responsible for, and what is explicitly outside its responsibility?
- What design decision was made, and what were the alternatives?
- What invariant must always hold, and how is it enforced?

Example prompt for the buffer pool section:
> "Why LRU-k over plain LRU? What happens if a frame is pinned and the pool is full?
> What does the WAL rule mean for eviction?"

Writing this forces you to know the answers before writing the code.
It is also the script for the interview question "walk me through your design."
