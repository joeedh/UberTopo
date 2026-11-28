# Plan: the face BVH, Stage B — treelets and incremental updates

Status: **v3**, after a review of v1 (§8) and of v2's changes (§10); the changes are in
§9 and §11. **Implemented: W10a, W10, W11a and W11b, then a closing pass** (§12: the rest of the mutations, and a review with a fresh context). Details W10 and W11
of `2026-11-24-bvh.md` (§4.12 there is the outline). **Owner decisions (2026-11-26/28):**
incremental rebuilding is wanted (D2), and it is built on treelets, revised after the
review, rather than the review's overlay alternative.

## 1. Why and scope

- **Goal:** after an edit, bring the face BVH up to date in time proportional to what
  changed, not to the model. Today a rebuild takes 547 ms at 10⁶ faces and 54 ms at
  1.1·10⁵ (`bench_bvh`, default band count), and moving one sensor vertex makes the whole
  tree `Stale` (false staleness, plan §4.10).
- **Why treelets:** the flat tree is two shared arrays that are never written once
  published. Changing one block in place would break copies, and copying the arrays costs
  as much as half a rebuild. Treelets cut the tree into contiguous pieces that are
  replaced one at a time, the new ones in new buffers.
- **Side effect:** a treelet keeps a subtree's nodes and blocks together, which should
  cut TLB and L3 misses (W9: 193 STLB and 1745 L3 misses per segment across the 10⁶-face
  city; memory about a quarter of the time).
- **In scope:** W10a (order-independent statuses); W10 (treelet layout, queries over it);
  W11a (`FaceBvh::update`); W11b (`EditBvh` in the editor).
- **Not in scope:** instances, a scene tree, quantised nodes, `FaceGrid` changes, the
  incremental-regions diff as the source of changed faces (§3.3).

## 2. Requirements

- **R1 — results:** every query on an updated tree returns what it returns on a tree
  built fresh from the same complex: statuses, hits in order with their fields, regions,
  spans, `lo()`/`hi()`, `bad_faces()`. `crossings` is compared as a set, when `Ok`. The
  tree's shape may differ.
- **R2 — copies:** a copy of a `FaceBvh` taken before an update keeps answering for the
  old complex. No buffer is written after it is published; all mutable bookkeeping lives
  in the tree object and is copied with it.
- **R3 — cost:** an update of k faces costs O(k · treelet size) plus O(T) for T treelets
  (a copy of the top tree's nodes and the treelet table), and O(T log T) when treelets
  are split, merged or dropped. O(n) only in a compaction or a quality rebuild.
- **R4 — staleness:** a tree is current after `update` exactly when it would be after
  `build`. Writes the editor didn't see (direct column writes, `compact`) still make it
  `Stale`, including after a commit.
- **R5 — editor:** `EditBvh` follows `EditGrid`: rows marked by journaled writes, turned
  into faces at a flush, rebuilt where the grid is rebuilt, invalidated when the complex
  changed outside the editor.
- **R6 — no new dependencies;** litestl containers; files under 40 KB.

## 3. Design

### 3.0 Order-independent statuses (W10a, before the layout changes)

- `crossings` no longer stops at a face without T(f): it records it, goes on, and returns
  `Incomplete` at the end. `Stopped` (fn returned false) still stops at once.
- `any_blocking` is then `Blocked` if any crossing blocks, else `Incomplete` if a face
  without T(f) was met, else `Ok`, whatever the block order. `locate` and full ordered
  hits are order-independent once `crossings` doesn't stop early.
- `hit_less` gains the triangle index as a last key, so two crossings of one face side at
  one rounded t keep a fixed order.
- A test with a blocker and a face without T(f) on one segment, in both block orders
  (two trees built from the faces in different orders).

### 3.1 Layout (W10)

- **Treelet:** a subtree with at most `kTreeletBlocks` blocks, stored contiguously as its
  nodes then its blocks, on a 128-byte boundary (a `double` block's size) inside a shared
  buffer. Not padded to 4 KB pages: padding would cost 25–50 % memory (review finding 6),
  and a treelet is contiguous either way.
  - Node references inside a treelet are local: a child node is an index into its nodes,
    a leaf a range of its blocks.
  - Every treelet has a root node; its children are the subtrees (or leaves) it groups,
    at most 4.
- **Size:** `kTreeletBlocks` is chosen in W10 by measurement among 32, 96 and 224 blocks:
  query time, modelled misses, memory, and (in W11a) update time. The default is the
  smallest that loses no query time beyond the noise.
- **Treelet table:** per treelet ID: buffer index, byte offset, node and block counts,
  and the exact `double` box of its blocks. An `RcBuffer` replaced whole by an update
  (O(T); T is about n / (k/2), as cut treelets hold k/4 to k blocks).
- **Top tree:** a `BoxTree` over the treelets' boxes; its leaf positions name treelet IDs.
  It keeps a parent array, so an update can refit it.
- **Bounds:** `lo()`/`hi()` are the exact union of the treelets' exact boxes, recomputed in
  every update (O(T)), so they equal a fresh build's and shrink when an extreme face goes
  (finding 4).
- **Build:** the Stage A builder, then a cut: from the root, a node whose subtree holds at
  most `kTreeletBlocks` blocks becomes a treelet, else its children are cut in turn. Of
  the children of a node that is cut, neighbours that fit together (at most
  `kTreeletBlocks` blocks between them, greedily in child order) share one treelet under a
  root node of up to 4 children, so the cut leaves few small treelets; a leaf child is such
  a subtree too. Each treelet's nodes are copied in
  depth-first order with local indices (the Stage A top levels are breadth-first, so a
  subtree isn't contiguous there). Then the top tree over the treelet boxes. Deterministic
  and independent of the band count.
- **`BoxTree::build_serial`:** the same build without the task pool, for building
  treelets in parallel without nesting it (finding 14). Its result equals `build`'s.
- **Queries:** the top tree, then each treelet met, each with **its own stack** (finding
  8): a treelet's traversal is nested in the top tree's, near-first in both, sharing the
  cutoff. Both trees obey the existing depth bound (48 SAH levels, then halving counts),
  checked by an assertion in the builders. The leaf callback gets block pointers;
  `crossings` sorts and prefetches by address as now.
- **API change:** `FaceBvh::blocks()` goes; `for_each_block(fn)`, `treelet_count()` and a
  test hook `check_invariants()` replace it. `same_as` and `bytes()` cover the treelets,
  for `test_bvh`'s equality across band counts.
- **`FaceQuery`** deletes its constructor from an rvalue `FaceBvh`, so a query can't hold a
  reference to a temporary copy (`Editor::face_bvh()` returns copies, §3.3).

### 3.2 Updates (W11a)

- **`FaceBvh::update(k, faces, map)`**, given the face rows that may have changed and the
  reverse map (§3.3), which carries the generation of the treelet table it describes (a
  counter that grows with every table, not an address that could be reused); a map for
  another table is refused (finding 11).
  1. **new blocks** for each face, from `FaceTess`: the changed faces' edges are flattened
     serially (no `Skeleton::warm()` over the whole complex, finding 5), then T(f) is built
     in parallel, written by index. None for a dead face, which includes a face row at or
     beyond the faces' capacity (an undone append); a bad block for one without T(f). A
     face whose new blocks equal its old ones, compared as multisets sorted by `tri[0]`,
     points and all, is dropped from the update (attribute writes, finding 13);
  2. **removal:** every changed face's old blocks leave every treelet holding them;
  3. **placement:** a live face goes to the treelet among its old ones whose box, with the
     face's new box added, grows least in half area, if that growth is at most `kGrow`
     (2×); otherwise, and for new faces, to the treelet found by descending the top tree
     by least growth (ties by treelet ID). A face's blocks are placed as one group;
  4. **treelet rebuilds:** every treelet that lost or gained blocks is rebuilt with
     `build_serial`, treelets in parallel, written by index. One over `kTreeletBlocks` is
     cut recursively, as in a build; an empty one is dropped;
  4b. **merges,** after the splits: the rebuilt treelets under `kTreeletBlocks / 4`, in
     treelet-ID order and serially, each pick a partner among all treelets not yet merged
     in this update: the one whose union with it grows least in half area, found by
     descending the top tree as in placement, if the two fit. Each chosen pair is rebuilt
     as one more parallel round. A treelet merges at most once per update, so the choices
     can't chain, and the result doesn't depend on the band count;
  5. **one new buffer** holds the rebuilt treelets; a new treelet table is made from the
     old one with the changed entries; per-buffer live byte counts, kept in the tree
     object, are updated;
  6. **top tree:** if no treelet was added, dropped, merged or split, it is copied and
     refit along the changed treelets' paths (O(T) copy, O(k · depth) refit); otherwise it
     is rebuilt over all treelet boxes (O(T log T), a few ms at T = 4·10⁴);
  7. bounds, `bad_faces()` and the stamps are taken again; the tree is current.
- **Above n/8 changed faces,** or after a `Global` mark (a `.g.skeleton_tol` write changes
  every curved face, finding 13), the update is a full build.
- **Treelet IDs** are reused through a free list, lowest first.
- **Compaction:** when dead bytes exceed live ones over all buffers, or there are more
  than 256 buffers, the next update repacks every live treelet into one new buffer (O(n)
  memcpy). Fill is not a trigger: without padding, repacking can't change it (review of
  v2, finding 3); merges handle it. Old buffers live while copies use them.
- **Quality:** C = Σ over top-tree nodes of (half area × blocks below) + Σ over treelets
  of (half area × blocks), and R = C / (blocks × mean block half area), the mean taken as
  1 where every block is flat to a line. R₀ is recorded at each full build; updates keep C
  and the mean up to date. Normalising by blocks rather than by the root box means one far
  face neither hides degradation nor fakes it (review of v2, finding 6), and growth alone
  doesn't trigger it (finding 9). When R > 1.5 R₀, `update` sets `degraded()`; it never
  rebuilds on its own. The caller decides (§3.3).
- **Determinism:** an update's result depends on the tree before it and the face list,
  not on the band count (parallel treelet builds write by index; placement is serial, in
  face-row order).

### 3.3 `EditBvh` (W11b)

- **Lives in `Editor<C>`** next to `EditGrid<C>`, marked from the same four places in
  `editor_impl_txn.h`. A marked face or side row at or beyond the faces' capacity is a face
  that an undo or a rollback removed: it is passed to `update` as dead, so its blocks go
  (review of v2, finding 2). Other groups' rows beyond their capacity are dropped.
- **Rows to faces:** the code in `EditGrid::flush` that turns marked rows into face rows
  moves to a shared function in `topo/edit/`, used by both. A `Global` mark means every
  face. A lone sensor vertex marks no face: the flush only restamps, which removes the
  false staleness of plan §4.10.
- **Why row marks, not the incremental-regions diff** (parent §4.12, finding 10): that
  diff isn't built. `update` takes a face list, so the source can be swapped later.
- **Flush:** `Editor::face_bvh()` calls `check_index_stamp()` first, so a write from
  outside the editor since the last transaction invalidates the tree (finding 2), then
  flushes and returns **a copy** (cheap: shared buffers), so a client's queries never see
  a later flush (finding 11). First use builds.
- **Rebuilds:** where the grid rebuilds (`rebuild_if_used`: compact, its undo and its
  failed rollback), and only there. `rebuild_regions` writes none of the stamped columns,
  so the flush restamps after it (finding 3). A test counts full builds.
- **Quality:** a policy flag, on by default: rebuild at a flush when the tree is
  `degraded()`, and count it, so the pause is visible. Off, the client calls
  `rebuild_face_bvh()` when it chooses.
- **Reverse map:** face row → the treelets holding its blocks: one ID inline, a side map
  for faces in several (terrain tiles, curved faces). Owned by `EditBvh`, tagged with the
  treelet table it describes, filled at a build, kept by `update`. Not copied with the
  tree.
- **Test hook:** `same_as_fresh(k)` compares a structural oracle and query results with a
  fresh build (§4).

## 4. Testing

- **W10a:** `test_batch` gains a blocker and a face without T(f) on one segment, in two
  block orders: two complexes with the face rows permuted, results compared by face ID
  (`FaceBvh::build` has no ordering hook); ties of one face side at one t.
- **`test_treelets` (W10):**
  - every query of `test_spans`, `test_locate` and `test_batch`'s models equal on the
    flat tree and on treelets of each size (field by field), `double`, `float`, `Lattice`;
  - `check_invariants`: every block in exactly one treelet; no treelet over
    `kTreeletBlocks`; boxes contain what is below them; table entries inside their
    buffers, live treelets not overlapping; depth within the bound;
  - one-face and empty complexes, a root that is a leaf, bad blocks, exponentially spaced
    boxes (depth).
- **`test_bvh_update` (W11):**
  - a **structural oracle** after every update: the sorted multiset of blocks (face, tri,
    points) equals a fresh build's; `lo`/`hi` and `bad_faces()` exactly equal;
    `check_invariants`; the reverse map equals one recomputed from the table;
  - random edit sequences through `Editor` on a city and on curved roads (move vertices,
    add and kill faces, split edges, change curves, sensors, wires, attributes), flushing
    after each: random queries and queries through the changed faces' old and new
    triangles, against a fresh tree (R1). `double` and `Lattice`;
  - copies taken before updates answer for their old complex, also after compaction and
    ID reuse; a copy of the tree and of the complex queried on other threads while the
    editor updates the originals (ASan catches use after free there, not races) (R2);
  - add a face, query, undo, query; the same inside a transaction with a rollback;
  - undo, redo, barriers and their undo; a full-build counter across `rebuild_regions`
    and its undo (none) and `compact` (one); an outside write after a commit, then
    `face_bvh()` (R4, R5);
  - placement leaving a treelet, splits, merges, drops, ID reuse, compaction, the quality
    flag; faces gaining and losing T(f); a lone vertex moved; a `Global` mark.
- **Mutations:** placement reversed; a split or merge skipped; the reverse map not kept;
  the top tree not refit; bounds not recomputed; the stamps not retaken; the flush
  skipping the outside-write check; compaction dropping a live treelet; a dead face's
  blocks left in; the barrier rebuild skipped; too few edges flattened; the W10a order
  fix left out.

## 5. Work items

| | item | depends on |
|---|---|---|
| W10a | order-independent `crossings` statuses, `tri` in `hit_less` | W9 |
| W10 | treelet layout, `build_serial`, top tree, nested traversal, `for_each_block`; size measured | W10a |
| W11a | `FaceBvh::update`: placement, splits, merges, refit, compaction, quality | W10 |
| W11b | `EditBvh`, the shared rows-to-faces code, editor wiring | W11a |

Each is a commit with a green gate, its docs (`spatial-queries.md`, DEC-020, the 07 layer
table if a row changes) and its debugging entries.

## 6. Measurements

- `bench_bvh`: build time with the cut; query times as in W6–W9 on the flat tree and on
  treelets of each candidate size; memory.
- `bench_bvh_mem`: modelled STLB and L3 misses per query on treelets.
- An update bench: 1, 10, 100 and 1000 faces at 10⁶ faces (move, add, kill); query time
  and R after 10⁴ single-face updates against a fresh build.

## 7. Risks

- **Quality drift:** placement by least growth degrades the grouping over many edits. R
  bounds it, at the price of a full build the client can schedule.
- **Faces with many blocks** sit in several treelets; an update of one rebuilds all of
  them, and its new blocks are placed as one group, then cut by the treelet builds.
- **Memory:** each update allocates a buffer; many tiny updates leave many small buffers
  until a compaction.
- **The 1 ms target** for a one-face update at 10⁶ faces rests on copying the top tree's
  nodes and the table (about 2–3 MB at T = 4·10⁴). If it misses, path copying of the top
  tree is the next step.

## 8. Review (fresh context, 2026-11-26, of v1)

2 critical, 8 major, 5 minor findings. Those marked *any design* hold whichever way
updates are built.

1. **Critical, any design (and Stage A today):** `crossings` returns `Incomplete` at the
   first bad block in address order, and `any_blocking` maps an early stop to `Blocked`.
   A segment that meets a blocker and a face without T(f) gets either answer, depending on
   block order. *Fix:* record the bad block and go on; `any_blocking` is `Blocked` if any
   crossing blocks, else `Incomplete`. R1 compares `crossings` as a set, and only when Ok.
2. **Critical, any design:** `check_index_stamp` runs only in `begin_internal` and `undo`.
   A direct write after a commit, then a flush with no marks, would restamp over stale
   geometry. *Fix:* outside a transaction, a flush first compares `k.version()` with the
   editor's index stamp and invalidates on a mismatch.
3. **Major, any design:** rebuilding on every barrier includes `rebuild_regions`, which
   writes none of the stamped columns and follows every topology edit. *Fix:* rebuild only
   for `Compact` (renumbers rows), its undo and its failed rollback; restamp otherwise.
4. **Major, any design:** `lo()`/`hi()` feed `locate`'s early return and far point, so
   they must equal a fresh build's exactly, shrinking when an extreme face goes.
5. **Major, any design:** `Skeleton::warm()` walks every edge: warm only the changed
   faces' edges.
6. **Major:** sizes, pages and the 1 ms target are optimistic: T is about twice the
   estimate, nodes take page space too, padding costs 25–50 % memory, and a top-tree
   rebuild per update may use up the 1 ms alone. *Fix:* refit, pack small treelets, report
   memory.
7. **Major:** under-full treelets never merge, so remnants accumulate.
8. **Major:** two stacked trees can overflow the fixed 256-entry traversal stacks silently.
9. **Major:** the C/C₀ quality ratio mistakes growth for degradation, and a triggered full
   build is an unannounced 0.5 s pause.
10. **Major:** parent §4.12 prefers the incremental-regions diff to row marks; the choice
    isn't argued. No editor query entry point exists today.
11. **Minor:** per-buffer live counts must live in the tree object; `update` with an
    external reverse map can corrupt a copy; `FaceQuery` holds `const FaceBvh &`, so
    `Editor::face_bvh()` should hand out copies.
12. **Minor, any design:** `hit_less` is (t, face ID, side) and `std::sort` isn't stable:
    two crossings of one face side at one rounded t keep input order. *Fix:* `tri` last.
13. **Minor, any design:** `Grp::Global` marks are ignored (a `.g.skeleton_tol` write
    changes every curved face); rollback marks rows beyond capacity; attribute writes mark
    faces whose geometry didn't change.
14. **Minor:** `BoxTree::build` always uses the task pool, so building treelets in parallel
    nests it; the cut must renumber breadth-first node indices.
15. **Minor:** `bad_faces()` upkeep, one-leaf treelets without nodes, recursive splits.

- **Alternative (the reviewer's Q5):** an **overlay**. The Stage A tree stays as an
  immutable base; a small second tree holds the changed faces' new blocks; a
  copy-on-write set of face rows marks the base's blocks that are out of date, which
  queries skip. The base is rebuilt when the overlay passes a few percent of the faces.
  No page table, placement, splits, merges, compaction, quality metric or reverse map.
  Costs a set test per block and a second, small traversal; loses treelets' TLB gain
  (W9: at most the quarter of the time that is memory).
- **Tests to add (Q6):** a structural oracle (the multiset of blocks, `lo`/`hi` and
  `bad_faces()` equal a fresh build's); an invariant checker; queries through the changed
  faces' old and new triangles; the cases of findings 1–4, 8; `float`; copies after
  compaction and ID reuse; a copy queried during an update under ASan.

## 9. Changes in v2

- The owner chose treelets over the overlay. All findings except 10 are adopted; 10 is
  answered in §3.3 (the diff isn't built; `update` takes a face list).
- **New W10a** (findings 1, 12): order-independent `crossings` statuses, `tri` in
  `hit_less`.
- **§3.1:** treelets aligned to 128 B in shared buffers, not padded to 4 KB pages (6); a
  root node for one-leaf treelets (15); exact bounds from exact treelet boxes (4);
  `build_serial` (14); depth-first renumbering at the cut (14); one stack per tree,
  nested, with the depth bound asserted (8); `check_invariants`.
- **§3.2:** the map tagged with its table (11); only the changed faces' edges flattened
  (5); unchanged blocks dropped from an update (13); merges under k/4 (7); the top tree
  refit unless the treelet set changed (6); a full build above n/8 faces and on `Global`
  marks (13); compaction also on low fill (7); a scale-free quality ratio that only flags
  (9); bookkeeping in the tree object (11); `bad_faces()` and bounds retaken (4, 15).
- **§3.3:** `check_index_stamp()` before every flush (2); copies handed out (11); rebuilds
  only where the grid rebuilds, not on `rebuild_regions` (3); guards on marked rows (13);
  a visible quality rebuild by policy (9).
- **§4:** the structural oracle, invariants, targeted queries, and the specific cases and
  mutations of the review's Q6.

## 10. Second review (same reviewer, 2026-11-28, of v2's changes)

- **Closed:** findings 1, 2, 3, 4, 5, 8, 12, 14, 15. `sync_index_stamp()` after every
  primitive's commit makes the outside-write check safe inside a user's transaction too;
  the per-tree stack bound holds (about 56 levels for the top tree at T = 4·10⁴).
1. **Critical:** dropping marked rows beyond the capacity leaves an undone face's blocks
   in the tree, and the restamp then calls it current (add, commit, query, undo).
2. **Critical:** compaction on "treelets under half full" fires on every update, as
   repacking without padding can't change fill (about one half right after a cut).
3. **Major:** `FaceQuery` holds `const FaceBvh &`, so built from `face_bvh()`'s returned
   copy it dangles.
4. **Major:** merges were underspecified: order against splits, parallel choices that
   chain, small treelets with no partner in their leaf, and a cut that itself leaves many
   small treelets.
5. **Major:** R normalised by the root box is moved by one far face, divides by zero for
   collinear blocks, and leaves out the top tree, which only refits during drags.
6. **Minor:** the buffer list grows per update and is copied with every tree; an address
   as the map's tag can recur; the copy test races on the complex, and ASan doesn't see
   races; the equal-block comparison needs a fixed order; serial T(f) at n/8 faces is
   about 90 ms.
- **Not blocking W10a or W10.** W10 needs `same_as` and `bytes()` for treelets
  (`test_bvh`), and the W10a test needs permuted face rows.

## 11. Changes in v3

- §3.1: the cut groups small neighbouring subtrees under one root node (4); `same_as` and
  `bytes()` over treelets; `FaceQuery` refuses an rvalue `FaceBvh` (3).
- §3.2: rows beyond capacity are dead faces (1); T(f) in parallel after serial
  flattening, multiset comparison of blocks (6); merges as a serial choice after the
  splits, against any treelet, then one more parallel round (4); compaction on dead bytes
  or more than 256 buffers, not on fill (2, 6); R normalised by blocks and including the
  top tree (5); the map's tag a generation counter (6).
- §3.3 and §4: undone faces passed as dead (1); the copy test with copies of the complex,
  and add–query–undo–query cases (1, 6); W10a's two orders by permuted face rows.

## 12. Implementation notes

**W10a (2026-11-28).** As in §3.0.

- `crossings` records a face without T(f), goes on, and returns `Incomplete` at the end;
  `Stopped` still returns at once. `any_blocking` follows. `hit_less` ends with the
  triangle index.
- **Test:** `test_batch` puts a blocking sheet and a star without T(f) on one segment, in
  all four combinations of which is nearer along it and which face row comes first (two
  blocks in one leaf, so the rows decide their order): `any_blocking` is `Blocked` both
  ways, `crossings` reports the sheet and is `Incomplete`, `first_blocking` follows the
  nearer face. `double` and `Lattice`.
- **Mutations:** stopping at the face without T(f) again is killed. The triangle key in
  `hit_less` reversed survives: two crossings of one face side at one rounded t need a
  folded face crossed twice at a grazing angle, which no test scene has; it fixes an
  order, it doesn't decide a result.

**W10 (2026-11-28).** As in §3.1, with these changes and findings.

- **One treelet per top-tree leaf, and `Ref`s.** The first build read, for each treelet a
  traversal reached, its order slot and its 72-byte table entry, and sorted a top-tree
  leaf's up to 4 treelets by their exact boxes for near-first. That cost 41 % more lines
  than the flat tree for `locate` on the city, and 28 % across it. Now the top tree has
  leaves of one treelet (`BoxTree::build(boxes, leaf_size)`), so its own near order orders
  treelets, and a 16-byte `Ref` (node and block addresses) at each leaf position is all a
  traversal reads between the top tree and a treelet. The table is for building and
  updating only. That brought `locate` to +2 % and across to +10 %.
- **Size: 96 blocks** (`Treelets::kDefaultBlocks`), measured on both cities
  (`spatial-queries.md` §6.2). The rule in §3.1 would give 32, as no size lost time beyond
  the noise (about 30 % on this machine), but 32 costs 13–15 % more modelled L3 misses on
  segments, against 6–7 % at 96. W11a measures update times and may revisit it.
- **What else differs from §3.1:**
  - the top tree has no parent array yet: refit is W11a's;
  - `FaceBvh::treelet_count()` is `treelets().treelet_count()`, and `block_count()` and
    `empty()` are new;
  - `build_serial` numbers nodes depth first throughout, so its tree equals `build`'s but
    for node indices. The treelets copied from either are byte for byte the same, which
    `test_treelets` checks;
  - the builder asserts depth < 64, which the traversal stacks need.
- **A bug found on the way:** `Treelets::traverse` returned only the top tree's node
  count, because the count was initialised from the call whose callback added to it. It
  now starts at 0 and uses `+=`, whose right side C++17 evaluates first.
- **`test_treelets`:**
  - the cut over random boxes (spread, flat, coincident, points, exponentially spaced) at
    sizes from a leaf to everything: `check_invariants`, segment and box queries against an
    exact test, near-first finding every block entered before the cutoff, the same treelets
    at 1 band and from `build_serial`, copies; `BoxTree` leaves of 1 to 3 boxes;
  - every query (`locate`, `ordered_hits`, `first_blocking`, `spans`, `any_blocking`) on
    three models at sizes 4, 32, 96 and 224 against one treelet, field by field, for
    `double`, `float` and `Lattice`. The models are a random city, eight rooms meeting at
    a vertex, and a grid of rooms with windows and projectable faces, rather than the
    other tests' models;
  - `test_bvh` runs its model checks at sizes 4, 32, 96, 224 and one treelet.
- **Comparing `Vec`s:** the first run of `test_treelets` reported every tree's bounds
  unequal. litestl's `Vec` had no `==` and converted to a pointer, so `a != b` compared
  addresses (`debugging.md`). litestl PR #20 added exact `==` and `!=`; an audit found no
  other such comparison.
- **The bench** (`bench_bvh_mem`) replays the treelet traversals' reads, Refs included,
  and has a section 5 for treelet sizes. Its node-layout code moved to
  `tests/support/bvh_layouts.h` to keep the file under 40 KB.

**W11a (2026-11-28).** As in §3.2, with these differences.

- **Where things live:** `Treelets::update(changes, map, max_blocks)` in `spatial/`
  (`treelets_update.cc`) takes each changed owner's new blocks; `FaceBvh::update(k, faces,
  map, opt)` makes them (the changed faces' edges flattened serially, T(f) in parallel)
  and keeps `bad_faces()`. The map is `spatial::OwnerMap`, filled by
  `FaceBvh::build(k, size, map)`; W11b's `EditBvh` will own it.
- **Merges are chosen before the rebuild,** not after it: a working set under k/4 blocks
  joins a partner's set, so every treelet is rebuilt once. The partner is the first that
  fits in a depth-first walk of the top tree, children by least growth, capped at 64
  leaves, rather than a single descent, so a full or merged candidate doesn't end the
  search. Small pieces that a split leaves aren't merged, which matches what a fresh
  build's cut leaves.
- **Refit:** `BoxTree::refit(positions, boxes, bounds)` for trees with one box per leaf.
  Instead of a stored parent array, the links are computed at the first refit and kept
  with the tree (the shape never changes). A refit walks up from each changed leaf.
- **Compaction** happens at the end of the update whose accounting crosses the threshold,
  not at the start of the next.
- **`added`** counts treelets made from nothing, which happens only in an empty tree: a
  face otherwise descends into an existing treelet. New treelets come from splits.
- **With no live faces,** any face given is over the threshold, so the update is a
  full build. That is free on an empty complex, and `BvhUpdateOptions::full_above` can
  move it.
- **The fixed cost per update,** first 1.6 ms on 10⁶ faces at 96 blocks, came from two
  table copies and recomputing the refit's links; now it is one copy, links kept, and
  Refs patched: 0.43 ms. Measured in `spatial-queries.md` §6.3, which also keeps the
  size at 96.
- **Tests:** `test_bvh_update` (44th test):
  - random edits on a city through the Editor at sizes 8 and 96, `double` and `Lattice`,
    with the structural oracle after every update and queries against a fresh tree every
    8th. The faces given are those whose blocks differ from a fresh build's, plus three
    rows that may not have changed;
  - the same edits at 1 band and at the default: the same trees, byte for byte;
  - copies of the tree and the complex queried on another thread during 60 updates,
    through compactions;
  - an empty complex through add, split, drop and reuse of the freed ID; a refused map;
    global and over-threshold full builds; a lone vertex; a face losing and regaining
    T(f); a face moved far; quality under scrambling, with `degraded()`.
  `test_treelets` gains a placement case at the `Treelets` level.
- **Mutations run:** no refit (killed), the map not kept for rebuilt pieces (killed),
  bounds not recomputed (killed), no compaction (killed), placement reversed (survived
  `test_bvh_update`, since placement decides quality, not answers; killed by
  `test_treelets`' placement case). The rest of §4's list is for W11b and W12.
- **The skeleton's point IDs** depend on which edges were flattened first, and an update
  flattens only the changed faces'. T(f) doesn't depend on them: the oracle compares
  blocks byte for byte with a fresh build after arcs are set and split.

**W11b (2026-11-28).** As in §3.3, with these differences.

- **The stamp sync:** `face_bvh()`, `rebuild_face_bvh()` and the test hook call
  `adopt_outside_writes()`, which is `check_index_stamp()` and then `sync_index_stamp()`.
  Without the sync, the first `face_bvh()` after an outside write rebuilt the tree, and
  the next transaction's check, seeing the same old stamp, threw that tree away
  (`debugging.md`).
- **A stale tree with nothing marked** builds in full rather than being trusted, and is
  counted (`face_bvh_stale_rebuilds()`). No editor path leads there, and every test
  requires the count to be 0: otherwise this safety net would hide a missed barrier
  rebuild or a skipped outside-write check from the mutations.
- **`Global` marks** are mapped (every face), but no editor call writes the global
  group, so the test drives `EditBvh` directly. An outside write of `.g.skeleton_tol` is
  caught by the stamp check like any other.
- **Tests:** `test_edit_bvh` (45th test). The random edits moved from `test_bvh_update`
  into `tests/support/bvh_edits.h`, with three more kinds: a face attribute, a wire and a
  side hint.
  - 150 random edits (`double`) and 100 (`Lattice`) through the editor, every kind seen:
    after each, `face_bvh_consistent()` (blocks sorted and byte for byte, bounds, bad
    faces, invariants, the map refilled, current); queries against a fresh tree every 6th;
  - a face added, undone, redone; added inside a transaction, another killed, rolled back;
  - full builds counted across `rebuild_regions` and its undo (none), `compact` (one), its
    undo (one), an outside write after a commit (one), an editor edit and then an outside
    write before the flush (one), and an outside `.g.skeleton_tol` write (one);
  - a sensor made and moved: no face given to the update, no build;
  - copies with copies of the complex, checked after more edits, and one queried on
    another thread during 60 more edits (341 rounds);
  - quality under scrambling, with the policy on (one quality rebuild, never degraded
    when handed out) and off (`degraded()` seen, cleared by `rebuild_face_bvh()`).
- **Mutations run,** all killed by `test_edit_bvh`: the outside-write check skipped; dead
  faces dropped from the list of faces; the BVH's rebuild skipped at `compact` and at the
  undo of a barrier; the BVH's marks dropped in `restore`, and for appended rows that a
  rollback drops. A first version of the dead-face mutation, which skipped dead face rows
  only, survived: a killed face's side rows mark it too.
- **Left for the closing pass:** §4's mutations not yet run: a split or merge skipped,
  the stamps not retaken, compaction dropping a live treelet, too few edges flattened, the
  W10a order fix left out.

**Closing pass (2026-11-28).** The rest of §4's mutations, and a review with a fresh
context.

- **Mutations,** each against `test_treelets`, `test_bvh_update` and `test_edit_bvh` (the
  W10a ones against `test_batch`, `test_spans`, `test_locate` and `test_treelets`):

  | mutation | result |
  |---|---|
  | splits skipped (rebuilt sets cut with no limit) | killed (`test_bvh_update`, `test_edit_bvh`) |
  | merges skipped | killed (`test_bvh_update`'s coverage check) |
  | the stamps not retaken by `update` | killed (both) |
  | compaction dropping a live treelet | killed (all three) |
  | too few edges flattened (the last face's skipped) | killed (both), by `Skeleton::freeze()` |
  | W10a: `Incomplete` at the first face without T(f) | killed (`test_batch`) |
  | W10a: no `tri` in `hit_less` | survived, then killed by a new direct test |

- **`Skeleton::freeze()`** is new. A skipped flattening used to show only as threads
  inserting into the skeleton's map at once: a race that ASan doesn't see, and that never
  happens when the faces fit in one chunk. After `freeze()`, reading an edge not yet
  flattened aborts with its row, so the mutation fails on the first curved face it misses.
  `FaceBvh::build` and `update` freeze after flattening.
- **`hit_less`:** two hits of one face side at one rounded t, on two triangles, need two
  triangles of a face crossed within a rounding of each other. A crossing through a shared
  diagonal is perturbed onto one triangle, so no model in the tests produces it.
  `hit_less` moved from an anonymous namespace to `topo::query_detail` (declared in
  `face_query.h`), and `test_batch` checks that it orders every pair of distinct hits one
  way and that two shuffles sort alike.

- **Review with a fresh context** of W10a–W11b and the closing pass's changes. It found
  no tree that differs from a fresh build while saying it is current, no copy written or
  read after free, no dependence on the band count and no race, and four smaller issues,
  all fixed:
  1. **The 1/8 threshold counted the faces given, not those changed,** against §3.2 and
     finding 13: an attribute write to more than 1/8 of the faces cost a full build and
     reset R₀. Now `Treelets::update(…, max_changed)` counts after step 0 and returns
     `over` with nothing done; `FaceBvh::update` then builds. A full build at once stays
     for more than half the live faces given (`given_above`), so the wasted T(f) work is
     at most about half a build. `test_bvh_update` checks a quarter of the faces given
     unchanged (no build), over half given (a build), and a changed face over a zero
     threshold (a build), on copies so the later cases keep their layout.
  2. **`EditBvh`'s marks grew with every write** between `face_bvh()` calls. They are
     now made unique past a doubling threshold; `test_edit_bvh` makes 20 000 writes to
     one vertex and checks the marks stay under 8192.
  3. **Depth:** `BoxTree`'s depth bound was an `assert`, compiled out in release, while
     the traversal stacks rely on it. It is now checked in every build (an abort), and
     the `check_invariants` comment says its depth check is per treelet.
  4. **`crossings`** sorted leaf pointers from different buffers with `<`, which C++
     leaves unspecified; it uses `std::less`.

  Test gaps it named, and what was done:
  - several edits per flush: `test_edit_bvh` runs the random edits with a check after
    every third as well as after every one;
  - a barrier's redo: `compact`, undo, redo, undo, each one build, each consistent;
  - curved roads: random edits on the road over terrain (`tests/gen/road_terrain.h`),
    checked after every second edit;
  - **a barrier's failed rollback is still untested.** `rebuild_regions` rolls back before
    it touches the tree, and no input found makes `compact` fail after its snapshot. The
    path is the grid's, with one more line;
  - faces in several treelets are exercised at size 8 in `test_bvh_update`, not at the
    editor's 96.
