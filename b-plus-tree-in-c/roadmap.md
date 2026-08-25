# B-Tree (from scratch, in C)

A standalone B-tree implementation in C, following the structure of the cstack db_tutorial (Part 7 onward) but isolated from its SQLite-clone scaffolding. Stores fixed-size records (id + username + email) in a paged memory model. Goal: understand B-tree internals — node layout, splitting, and recursive search — by building each layer from scratch.

**Stack:** C (C11), test harness in C (assert-based, no external deps)
**Started:** 2025-07

## Status

| Stage | Name | Status |
|---|---|---|
| 0 | Scaffolding + Test Setup | ✅ |
| 1 | Leaf Node: Insert & Sequential Scan | ✅ |
| 2 | Binary Search on Leaf | ✅ |
| 3 | Leaf Node Split | ✅ |
| 4 | Internal Node Search | ✅ |
| 5 | Full Ordered Scan (Multi-Leaf) | ✅ |
| 6 | Parent Update After Split | ✅ |
| 7 | Internal Node Split | ✅ |
| 8 | Simple Leaf Deletion (No Underflow) | ✅ |
| 9 | Leaf Underflow — Redistribute from Sibling | ✅ |
| 10 | Leaf Merge | ✅ |
| 11 | Internal Node Underflow — Recursive Fixup | ✅ |

---

## Stage 0: Scaffolding + Test Setup

**Goal:** Establish the pager (fixed-size page pool), node type definitions, page layout constants, and a working compile + test pipeline.

**Concepts introduced:** Page-based storage abstraction; separating the storage layer (pager) from tree logic; fixed-size binary layout for rows.

**Checkpoint:** `make test` compiles and runs `test_btree.c`; the scaffolding test passes (tree initializes, pager allocates a page, page pointer is non-null).

**Status:** ✅

**Notes:**

---

## Stage 1: Leaf Node: Insert & Sequential Scan

**Goal:** Encode fixed-size records into a leaf page and implement `insert()` and `scan()` over a single leaf node.

**Concepts introduced:** Leaf node binary layout (header + cell array); slot-based record encoding; in-order sequential scan.

**Checkpoint:** Insert 3 records; scan returns all 3 in insertion order. Test in `test_btree.c`.

**Status:** ✅

**Notes:**

---

## Stage 2: Binary Search on Leaf

**Goal:** Implement `find()` by key using binary search within a single leaf page.

**Concepts introduced:** Binary search on a sorted cell array; returning insertion point for missing keys (used later for split logic).

**Checkpoint:** `find(key)` returns the correct slot index for present keys; returns the correct insertion point for a missing key.

**Status:** ✅

**Notes:**

---

## Stage 3: Leaf Node Split

**Goal:** When a leaf page is full, split it into two leaves and create a new internal root node above them.

**Concepts introduced:** Node splitting; internal node structure (keys + child page numbers); promoting a key to a new root.

**Checkpoint:** Insert records until the leaf is full; one more insert triggers a split. Tree now has a root internal node with 2 leaf children. Assert on node type and child count.

**Status:** ✅

**Notes:**

---

## Stage 4: Internal Node Search

**Goal:** Implement recursive descent through internal nodes to find the correct leaf for any given key.

**Concepts introduced:** Internal node key comparison; child pointer selection; recursive (or iterative) tree traversal.

**Checkpoint:** `find(key)` returns the correct record on a 2-level tree (root internal + 2 leaves), including keys on both sides of the split boundary.

**Status:** ✅

**Notes:**

---

## Stage 5: Full Ordered Scan (Multi-Leaf)

**Goal:** Traverse all leaf nodes in key order using sibling (next-leaf) pointers, supporting a full table scan across multiple leaves.

**Concepts introduced:** Leaf-level linked list; cursor-based traversal; ordered output across page boundaries.

**Checkpoint:** After triggering at least one split, a full scan returns all records in sorted key order.

**Status:** ✅

**Notes:**

---

## Stage 6: Parent Update After Split

**Goal:** After a leaf split, correctly insert the new separator key and child pointer into the parent internal node.

**Concepts introduced:** Internal node insertion (shifting cells); maintaining the invariant that internal keys separate children correctly.

**Checkpoint:** Insert enough records to trigger multiple leaf splits. All keys remain findable; a scan returns all records in order.

**Status:** ✅

**Notes:**

---

## Stage 7: Internal Node Split

**Goal:** When an internal node is full, split it and push the median key up to the parent (or create a new root if the internal node is the root).

**Concepts introduced:** Internal node split; median key promotion; tree height growth.

**Checkpoint:** Insert enough records to force an internal node split. Tree height becomes 3 (verified via `test_uniform_leaf_depth`, not just `btree_height`). All keys remain findable; full scan still returns sorted order.

**Status:** ✅

**Notes:**

---

## Stage 8: Simple Leaf Deletion (No Underflow)

**Goal:** Remove a record from a leaf node when the leaf remains at or above minimum occupancy after deletion.

**Concepts introduced:** Minimum occupancy invariant (`ceil(PAGE_MAX_CELL_COUNT / 2)`); in-place cell compaction (shift remaining cells left to fill the gap); `btree_delete` API.

**Checkpoint:** Insert `PAGE_MAX_CELL_COUNT` records, delete one from the middle. Scan returns `PAGE_MAX_CELL_COUNT - 1` records in sorted order; `btree_lookup` returns false for the deleted key and true for all remaining keys.

**Status:** ✅

**Notes:**

---

## Stage 9: Leaf Underflow — Redistribute from Sibling

**Goal:** When deletion causes a leaf to fall below minimum occupancy, borrow a record from an adjacent sibling and update the separator key in the parent.

**Concepts introduced:** Rotation (left and right); separator key update in parent without structural change; sibling access via parent's child pointers rather than the leaf chain.

**Checkpoint:** Engineer a deletion that triggers a borrow from the left sibling and one from the right sibling. After each, scan returns sorted order, the parent separator key reflects the new boundary, and `verify_tree_structure` passes.

**Status:** ✅

**Notes:**

---

## Stage 10: Leaf Merge

**Goal:** When no adjacent sibling can lend a record, merge the underflowing leaf with a sibling, pull the separator key down from the parent, and update the leaf chain pointer.

**Concepts introduced:** Merge (inverse of split); separator key removal from parent; leaf chain pointer fixup on merge; parent key count may now drop below minimum, triggering Stage 11.

**Checkpoint:** Engineer a deletion that forces a merge. Parent loses one key. Scan returns all remaining records in sorted order. If the parent is the root and drops to zero keys, the surviving child becomes the new root and tree height decreases by one.

**Status:** ✅

**Notes:**

---

## Stage 11: Internal Node Underflow — Recursive Fixup

**Goal:** When a separator key is removed from an internal node (due to Stage 10) and it drops below minimum occupancy, apply the same borrow-or-merge logic to internal nodes, propagating up until the invariant is restored or the root is reached.

**Concepts introduced:** Internal node rotation; internal node merge; root collapse (tree shrinks in height); symmetry between leaf and internal fixup as a recursive pattern mirroring the split path.

**Checkpoint:** Insert enough records to reach height 3, then delete enough to force an internal node merge cascade. Tree height decreases to 2. All remaining keys findable. `test_uniform_leaf_depth` passes throughout.

**Status:** ✅

**Notes:**
