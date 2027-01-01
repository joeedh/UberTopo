# 04 — Identity, Versions and the Journal

Part of the [core data model design](README.md). Research basis:
[brep-topology/06 §5–8](../../research/brep-topology/06-memory-layout-performance.md),
[procedural-systems/determinism-and-identity](../../research/procedural-systems/determinism-and-identity.md),
[attributes-and-queries/recommendations §5](../../research/attributes-and-queries/recommendations.md).
The journal follows Sculptcore's meshlog pattern.

## 1. Three kinds of identity

| Kind | Type | Stable across | Used for |
|---|---|---|---|
| **Storage index** | `Ref<D>` (u32, distinct type per domain) | Edits that don't free the slot. Changed by compaction or freeze | All internal links and hot loops |
| **Generational handle** | `Handle<D>{u32 index, u32 gen}` | Detects use-after-free and use-after-compaction | References held *outside* the complex (UI selection, query results, caches) |
| **Persistent ID** | `PersistentId` (u128) | Re-evaluation, compaction, snapshots, LOD changes (by lineage) | Procedural overrides, cache keys, simulation ground truth, cross-tile references, provenance |

- **Generation counters** are a `u32` column per domain. They are bumped when a slot is
  freed, and bumped for all slots when a compaction permutes a domain.
- **Handle resolution** is `index < capacity && gen[index] == handle.gen && live`. On
  failure, the holder re-resolves through the persistent ID (§3).

## 2. Typed references

```cpp
template <Domain D> struct Ref {             // like Sculptcore's ElemRef<>
  uint32_t i = NONE;
  explicit constexpr Ref(uint32_t i_) : i(i_) {}
  constexpr explicit operator bool() const { return i != NONE; }
};
template <typename T> concept ElementRef = requires { T::domain; } && std::same_as<T, Ref<T::domain>>;
```

`Ref<Edge>` and `Ref<Face>` don't convert into each other, which catches whole classes of
index bugs at compile time. Columns store raw `u32`. Accessors return `Ref<D>`.

**Implementation note (P2a).** The domain enum is `ident::ElemKind`. The name avoids a
clash with `topo::Domain<Schema>`. See [07 §4](07-topology-api.md#4-identity-ident).

## 3. Persistent IDs

**Storage.** A `.id` column of type `PersistentId` exists on Vertex, Edge, Face, Loop
(for openings) and Region. Coedges and shells don't need one: their identity is
derivable from (edge, face) and from region and face-side membership respectively.

**Derivation.** Generators and kernel operators share the following scheme, which comes from
the procedural research:

```
generator-emitted:   id = H128(parent_id, op_site_id, discriminator)
operator-derived:    id = H128(parent_id, op_kind, role)
     split_face f by curve c  -> children: H128(f.id, SPLIT, side_of(c) ∈ {L,R})
     split_edge e at t        -> H128(e.id, SPLIT, {lo, hi}),  new vertex H128(e.id, SPLIT_V, 0)
     merge a,b                -> survivor keeps min(a.id, b.id); lineage records both
     flip_face                -> id unchanged (sides swap; FaceSide identity = (face id, side))
     imprint e on f           -> e.id unchanged; face children as split_face
```

- **Discriminators** are chosen per operation, from most to least stable:
  1. external ID (OSM, cadastral);
  2. semantic key relative to stable anchors;
  3. world-lattice cell;
  4. quantised local position;
  5. index, flagged as unstable.
- **Geometric roles.** `side_of(c)`, lo/hi and similar roles are defined by **geometry and
  orientation relative to the operating entity**, never by storage order. This makes IDs
  independent of thread scheduling.
- **Collisions.** At 128 bits they are statistically negligible. `freeze()` still checks
  ID uniqueness within a complex in debug builds.
- **Lookup.** The map `PersistentId → Ref` is a derived cache per frozen version, built
  lazily.

**Hash function (OI-4, resolved by DEC-009).** SipHash-2-4 with 128-bit output, in
`litestl::hash::Hasher128`. Every hash begins with a **`DomainTag`**, so that generator
IDs, operator-derived IDs and content hashes never share a space. Every field is
**type-tagged**, so tuples can't collide structurally. `H128(...)` in this document means
a `Hasher128` over the listed fields in order. Identity uses `f64_canonical`; content
hashes use `f64_bits`. Golden values are pinned in litestl tests.

## 4. Keyed randomness

This lives at the procedural level, but the kernel relies on it, so it is specified here:

```
bits = Philox4x32-10( key = fold64(H128(world_seed, op_site_id, stream_name)),
               counter = {elem_lo32, elem_hi32, draw, block} )   // DEC-009 layout
```

- **Counter-based and stateless.** It is order-independent and thread-count-independent.
  We propose Philox4x32-10 (well studied, simple) and keep Squares as the alternative.
  litestl re-implements the generator (`litestl::rng`, DEC-009). The weak LCG in `util/rand.h`
  is left in place for existing users.
- Because the generator uses **named streams**, adding a new random attribute never shifts the values of existing attributes.

## 5. Versions: editable and frozen

**A `Complex` is a value type.** Copying it makes a **snapshot**: every column calls
`share()` ([03 §4](03-attributes.md#4-the-column-interface)), at a cost of O(pages)
refcount increments.

- **The procedural cache** stores snapshots as node outputs. A downstream node copies its
  input and edits the copy, touching only the pages it writes.
- **Undo** keeps snapshots and/or the journal (§6).
- **Concurrent readers** hold a snapshot. Readers never block writers, because writers
  copy pages on write.
- **Version stamps.** Each complex carries
  `topology_version`, `geometry_version` and `attr_version[column]`, which are `u64`
  counters bumped on mutation. Derived caches (CSR adjacency, inclusion lists, BVH,
  computed attributes) record the versions they were built from.

**Freeze** ([01 §9](01-cell-complex.md#9-editable-and-frozen-modes)) runs these steps:
1. Compact live slots and remove tombstones.
2. Compute the Morton order of element centroids within the tile.
3. Make coedges of the same loop contiguous.
4. Build the `old → new` remap.
5. `permute` every column in parallel.
6. Bump generations.
7. Build the frozen caches.

Freezing always produces a **new** snapshot; old readers are unaffected.

To **thaw** a frozen snapshot, copy the snapshot and edit the copy. Columns are the same, so there
is no conversion. Freelists start empty.

## 6. Journal

An optional journal per editable complex records the **primitive operations**
([01 §7](01-cell-complex.md#7-primitive-operations)) as they execute. The journal follows the
Sculptcore `MeshCallbacks` → meshlog pattern.

```cpp
struct JournalEntry {
  PrimitiveOp op;                       // make_edge, split_face, ...
  util::Vector<uint32_t> refs;          // touched element indices (pre/post)
  util::Vector<PersistentId> lineage;   // created-from / split-from / merged-from
  ColumnDelta deltas;                   // sparse prior values for touched rows (undo)
};
```

**Uses:**
- **Fine-grained undo/redo** by applying inverse primitives.
- **Lineage**, which lets external references resolve forward across versions. For
  example, "face X was split into X.L and X.R; the reference policy is follow both, or
  pick the larger".
- **Incremental validation** (check only touched elements).
- **Diffing** between versions, for incremental re-tessellation and simulation
  re-export of dirty tiles.
- **Deterministic replay** of a failing run.

**Pool refs in the journal (P1b, DEC-015).** A journal is a `PoolStore` root (a
`RefRoot`). It visits and remaps the refs inside its captured bytes through the
column's `visit_elem_refs` / `remap_elem_refs` hooks, so captured entries survive
`collect` and follow `canonicalize`.

**As realised in P3a** ([07 §14](07-topology-api.md#14-editing-topoedit-p3a)):
- **Undo is physical, not by inverse primitives.** Each transaction captures the
  pre-image of every row it writes (all columns), its allocator events and its group
  sizes. Undo replays them in reverse and is exact.
- **Redo re-executes** the recorded operations.
- **Barriers** (`rebuild_regions`) keep a copy-on-write snapshot instead.
- **Lineage** is per transaction (`forward` / `backward`).
- **Incremental validation** uses the rows a primitive touched (`validate_local`).

**When it's off.** Bulk builders and procedural evaluation usually run with the journal
**off**, relying on snapshots for undo and caching. Lineage for procedurally generated
elements comes from the ID derivation itself. The journal is mainly for interactive
editing and debugging.

## 7. Compaction

Compaction runs at freeze, or when tombstones exceed about 25% of a domain:

- **Links:** produce `old → new` per domain and rewrite internal links in one parallel
  pass.
- **Attribute columns:** permute.
- **FaceSide:** permuted by the induced map.
- **Handles:** invalidated by the generation bump.
- **Persistent IDs:** unaffected.

**Status:**
- Freeze compacts (P2). Since P3a, `Domain::alloc` takes the lowest free slot, so
  allocation after `read` matches continuing in memory.
- Since P3b (DEC-017), `compact()` is a journaled barrier, and each domain keeps a
  **generation floor**: a slot dropped by compaction, freeze or a region rebuild
  re-allocates at or above it, so no old handle revives. The floors are serialised
  (UTCX format 2; [07 §15](07-topology-api.md#15-editing-additions-p3b)).
- Rollback and undo restore generations exactly, so a handle taken inside undone work
  can resolve again once its slot is reused. Check such handles by persistent ID.

## 8. Determinism contract

These are testable requirements for every operation in the core:

1. **Same inputs, same outputs.** The same inputs (including seeds and parameters) give
   bit-identical topology columns, IDs, attribute pages and serialised bytes. This holds
   for any thread count and on any supported platform, for `Lattice`, and for `double`
   *decisions*.
2. **Free-slot reuse is deterministic.** It is LIFO within single-threaded editing.
   Parallel builders never use freelists: they allocate dense ranges, then **sort by
   canonical keys** (persistent ID, then lexicographic position) before assigning
   indices.
3. **Parallel reductions affecting output use fixed-chunk ordering.** This means a
   deterministic `parallel_reduce` added to `litestl::task` with chunking that doesn't
   depend on worker count.
4. **Interned pools assign slots in canonical order.** (P1b: `PoolStore::canonicalize`
   renumbers by first reference before every owner write; DEC-015.) They do this either
   single-threaded or with a renumbering pass before freeze or serialise. This
   addresses Sculptcore's sharded-pool nondeterminism ([05](05-geometry-pools.md)).
5. **Serialisation is canonical:** insertion-ordered columns, canonical encodings and
   sorted maps.
6. **Floating-point discipline:** no `-ffast-math`, `-ffp-contract=off` in geometry
   translation units, and no `std::` transcendental functions on decision paths. The
   curve library uses litestl's `math/detmath.h` (P4a, DEC-018): sin, cos, exp, log,
   sinh, cosh and asinh with fixed range reduction and polynomials, no FMA, the same
   bits under every supported compiler, and a stated ulp bound per function
   ([05](05-geometry-pools.md)).

CI runs determinism tests at 1, 2 and N threads and compares hashes across the compilers
in use.
