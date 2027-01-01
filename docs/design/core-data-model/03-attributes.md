# 03 — The Open Attribute System

Part of the [core data model design](README.md). Decisions: DEC-007 makes the attribute
system open, with no central switch over all types. DEC-003 puts the general-purpose
pieces in litestl. Research basis:
[attributes-and-queries/recommendations](../../research/attributes-and-queries/recommendations.md),
[attribute-propagation](../../research/attributes-and-queries/attribute-propagation.md),
[Sculptcore reference](../../research/sculptcore-brep-reference.md).

> **Realised in P1 (2026-11-18).** The litestl `attr/` module implements this design.
> The authoritative API reference is litestl
> [`documentation/attributes.md`](../../../source/litestl/documentation/attributes.md).
> Where it differs from the sketches below, the implementation (and DEC-010) wins:
> - **Page size:** a **runtime** per-store setting, default 4096 elements, chosen by
>   benchmark (OI-3).
> - **Equality:** **bitwise** everywhere.
> - **Defaults:** each column's default is fixed when it is constructed.
> - **Tail page:** the last page has partial capacity.
> - **Builtin columns** are declared as compile-time **schemas** (`attr::AttrDef`,
>   `attr::Schema`, `attr::TypedGroup`) and accessed by name, as
>   `verts.get<"pos">()`, resolved at compile time. Unknown names, duplicates and
>   type mismatches are compile errors. The underlying mechanism is the slot index
>   (`builtin<Col>(slot)`). The `BuiltinColumn` members sketched in §5 are not used.
>   See DEC-012.
> - **Generic mixing** is `MixBatch`/`ValidatedMixBatch` with **simultaneous**
>   (gather-then-scatter) semantics, plus `mix_from`, `Custom` with a pre-call snapshot,
>   and claimed slots. The topology-event `PropagationEvent` of §6 is built *on top of*
>   it in P3.
> - Code **registers types explicitly, and the registry then locks.** The design has **no static registrars** (§5).
> - **No page-hash cache.** Content hashes are computed on demand over the element
>   stream, independent of page size.
> - **Serialisation:** run-encoded and canonical, with a builtin layout check and a
>   trailing hash.
> - **`BoolColumn`** uses one byte per element.
> - **Value pools** (`InternPool`, `PoolStore`, `Column<PoolRef>`) were delivered in
>   **P1b**, with mark-and-sweep liveness rather than refcounts (DEC-015; see
>   [05](05-geometry-pools.md) and litestl `documentation/attributes.md`).

## 1. Goals and the change from Sculptcore

Sculptcore's attributes come from a closed `AttrType` bitmask (float/int vectors, bool,
byte, short, weights). They are dispatched by `type_dispatch` switches and
specialisation trampolines to avoid virtual calls. UberTopo needs:

- **Open extension:** new column classes such as per-frequency-band spectra, material
  handles, geometry references, persistent IDs and variable-length lists, added
  **without editing core code**.
- **Schema metadata** per attribute: unit, role, frame, quantity kind and policies.
- **Copy-on-write pages** for versioned snapshots ([04](04-identity-versions-journal.md)).
- **Per-element hot loops that stay non-virtual.**

What carries over from Sculptcore:
- **Paged storage** with **lazily materialised** pages.
- **Builtin typed member columns** (`BuiltinAttr<T, "name", Flags>`).
- **Packed bools.**
- The **flag** vocabulary (`TOPO`, `DERIVED`, `TEMP`, `NOCOPY`, `NOINTERP`).
- **Merge policies** at topology operations.
- The interned **side-table pool** pattern ([05](05-geometry-pools.md)).

## 2. Layering

```
litestl::attr  (generic, reusable; DEC-003)
  ColumnBase            virtual per-column interface
  Column<T, Policy>     paged COW storage for a value type T
  BoolColumn            bit-packed bools
  ColumnTypeRegistry    type key -> factory + binding descriptor
  AttrGroup             named set of columns for one domain (+ builtin members)
  InternPool<T>         interned side table in a PoolStore (P1b; mark-and-sweep)

ubertopo::attr  (domain-specific)
  Domain enum           Vertex, Edge, Coedge, Loop, Face, FaceSide, Shell, Region, Complex
  SchemaRegistry        "acoustic.absorption@2" -> column type, unit, role, kind, policies
  Propagator            applies schema policies to topology events (§6)
  column classes        Spectrum<N>, MaterialRef, GeomRef, PersistentId, ContainerRef, ...
```

## 3. Paged copy-on-write storage

```cpp
namespace litestl::attr {

template <typename T> struct Page {
  enum class State : uint8_t { Absent, Constant, Dense };
  State state = State::Absent;     // Absent: the column default
  T constant;                      // valid when State::Constant
  util::shared_ptr<T[]> data;      // valid when Dense; shared between snapshots
};

template <typename T> class PagedStore {
  util::Vector<Page<T>> pages_;    // page p holds elements [p*kPage, (p+1)*kPage)
  T default_;
public:
  const T &get(uint32_t i) const;            // never allocates
  T *mutable_page(uint32_t p);               // materialise; copy if shared (COW)
  util::Span<const T> page_span(uint32_t p); // read-only span (materialises a view of Constant/Absent lazily)
  void share_from(const PagedStore &other);  // O(pages) refcount bumps
  uint64_t page_hash(uint32_t p) const;      // content hash, cached per page
};

}  // namespace litestl::attr
```

**How it behaves:**
- **Page states.** Three page states, extending Sculptcore's `exists` flag:
  - An **absent** column reads as the column default and uses no storage.
  - A **constant** column stores a piecewise-constant attribute at no cost. An example is
    the material of a generated building that uses one material throughout.
  - **Dense** means shared and refcounted.
- **Copy-on-write** happens at page granularity. Any write through `mutable_page` makes
  the page unique first, so a snapshot copy of a `Complex` costs O(total pages) refcount
  increments.
- **Page size** (OI-3) is `kPage = 4096` initially, matching Sculptcore, and is a
  compile-time constant. Measure 1K–16K in Spike 1: smaller pages mean cheaper
  copy-on-write for scattered edits, larger pages mean less overhead.
- **Page-size measurement (P1, clang Release, median of 5 runs):** shift 10 copies the
  fewest bytes per scattered copy-on-write edit (3.6 KB) but reads about 30% slower.
  Shifts 12 and 14 read equally fast (0.67 and 0.69 ns per element sequential, 4.3 ns
  per element random gather). Shift 12 copies 10.4 KB per scattered edit, against 16.5 KB
  for shift 14, so the default is 4096 elements (shift 12), per DEC-010.
- **Page hashes** are cached and invalidated on write. They give the procedural cache
  content keys and cheap version diffs.
- **Determinism.** Hashes use the stable 128-bit hash ([04 §3](04-identity-versions-journal.md#3-persistent-ids))
  over a **canonical byte encoding** supplied by the column class, not raw struct bytes,
  so padding never leaks into hashes.

## 4. The column interface

```cpp
namespace litestl::attr {

struct ColumnType;                         // registry entry (name, factory, binding, size)

class ColumnBase {
public:
  virtual ~ColumnBase() = default;
  virtual const ColumnType &type() const = 0;

  // structure (called once per column per bulk operation, not per element)
  virtual void resize(uint32_t n) = 0;
  virtual void swap(uint32_t a, uint32_t b) = 0;
  virtual void permute(util::Span<const uint32_t> old_to_new) = 0;
  virtual void set_default(uint32_t i) = 0;
  virtual void copy_elem(const ColumnBase &src, uint32_t from, uint32_t to) = 0;

  // propagation: batch interface (see section 6)
  virtual void apply(const PropagationBatch &batch, const Policy &policy) = 0;

  // versions
  virtual util::UniquePtr<ColumnBase> share() const = 0;   // COW clone
  virtual uint64_t page_hash(uint32_t page) const = 0;

  // io
  virtual void write(io::Writer &w) const = 0;
  virtual bool read(io::Reader &r, int format_version) = 0;
};

template <typename T, typename Ops = ValueOps<T>>
class Column final : public ColumnBase {
public:
  PagedStore<T> store;
  // typed, non-virtual accessors used by hot loops:
  const T &operator[](uint32_t i) const { return store.get(i); }
  T &write(uint32_t i);                    // mutable_page + index
  template <typename F> void for_each_page(F &&f);         // f(Span<T>, base_index)
  template <typename F> void parallel_for_each(F &&f);     // litestl::task
  /* ...ColumnBase overrides implemented via Ops... */
};

}  // namespace litestl::attr
```

- **`ValueOps<T>`** is the per-type behaviour bundle: default, interpolate, merge and
  canonical encode. The compiler selects the bundle **by concept**, so the code needs no switch:

```cpp
template <typename T> concept Lerpable = requires(T a, T b, float t) { { a + (b - a) * t } -> std::convertible_to<T>; };
template <typename T> concept TriviallyEncodable = std::is_trivially_copyable_v<T> && /* no padding */ ...;

template <typename T> struct ValueOps;                 // primary: must be specialised or match below
template <Lerpable T> struct ValueOps<T> { /* lerp-based interpolate, weighted-mean merge */ };
template <typename T> requires (!Lerpable<T>) struct ValueOps<T> { /* copy-src0 interpolate */ };
```

- **Custom column classes** subclass `ColumnBase` directly when paged-`T` storage
  doesn't fit. Examples: variable-length lists (offsets plus values), and
  struct-of-sub-columns (`name.field` addressing).
- **Dispatch cost.** Virtual calls happen per column per operation. A topology operation
  touching *k* columns makes *k* virtual calls, not *k × elements*. Element loops use the
  typed `Column<T>` they obtained once (§5).

## 5. Groups, registries and typed access

```cpp
class AttrGroup {
  util::Map<util::string, util::UniquePtr<ColumnBase>> by_name_;
  util::Vector<ColumnBase *> ordered_;          // deterministic iteration order (insertion)
public:
  template <typename Col> Col *find(const util::string &name);      // checked downcast
  template <typename Col> Col &ensure(const util::string &name, const ColumnType &t = Col::static_type());
  ColumnBase *find_any(const util::string &name);
  // structural ops forward to every column (resize, swap, permute, share...)
};
```

- **Checked downcast.** `find<Col>` compares `&col->type() == &Col::static_type()`. This
  is a pointer comparison against a registry singleton, with no RTTI dependency (litestl
  doesn't rely on RTTI). It returns `nullptr` on a type mismatch.
- **Builtin columns** use Sculptcore's pattern as typed members registered into the
  group: `BuiltinColumn<uint32_t, ".c.next", Flag::TOPO> next;`. Topology code accesses
  them as plain members, with no lookup.
- **`ColumnTypeRegistry`** maps a stable type key (e.g. `"f32x8"`,
  `"ubertopo.MaterialRef"`) to a factory and the litestl binding descriptor
  `Bind<T>()`. That gives serialisation (by type key) and TS/Python exposure without a
  central type switch. New column classes self-register with a static registrar object
  in their `.cc` file.
- **Iteration order** is insertion order (`ordered_`), never hash order, so
  serialisation and hashing are deterministic.

## 6. Propagation

Topology primitives ([01 §7](01-cell-complex.md#7-primitive-operations)) do not touch
user attributes. They emit **events**, buffered into batches per operation:

```cpp
struct PropagationEvent {
  enum Kind : uint8_t { Create, Split, Merge, Reverse, Delete } kind;
  Domain domain;
  uint32_t target;                      // new or surviving element
  util::Span<const uint32_t> sources;   // parents
  util::Span<const float> weights;      // interpolation weights or measures (area/length)
};
```

`ubertopo::attr::Propagator` walks the batch once per column and calls
`col->apply(batch, policy)`. The **policy comes from the column's schema**, with the
operator able to override it per column. Policies:

| Policy | Meaning | Default for |
|---|---|---|
| `interp` | Weighted interpolation (lerp, barycentric) | Lerpable intensive quantities (UV, temperature) |
| `copy_src0` | Copy the first parent | Non-lerpable: enums, references, IDs (IDs are handled by the identity service) |
| `area_weighted_mean` / `length_weighted_mean` | Merge by measure | **Acoustic, optical and RF coefficients** (a plain mean silently corrupts reverberation) |
| `sum` / `split_by_measure` | Extensive quantities | Mass, emission power |
| `swap_sides` | On `Reverse`, swap the FRONT and BACK values | All FaceSide columns |
| `none` | Leave the default | `TEMP` and `DERIVED` columns (derived ones are recomputed) |
| `custom` | Column-class hook | Spectra with special merge rules, weights |

Measures (areas and lengths) are computed by the operator, which has the geometry, and
passed in `weights`. The propagator never touches geometry.

**As realised in P3a** (`topo/edit/propagate.h`):
- **Mechanism.** Events become one simultaneous `AttrGroup::mix` per (group, event),
  with a policy function; there is no separate `Propagator`.
- **Event kinds:** `Split`, `Merge`, `Interp` (new elements on a segment) and
  `Reverse`. `Create` and `Delete` need no mix, because rows start and end at their
  defaults.
- **Default policies:**
  - `Split`: copy;
  - `Merge`: a measure-weighted mean for floats, a copy otherwise, and a copy whenever
    all sources are bitwise equal;
  - `Interp`: the column default;
  - `Reverse`: copy (the swap).
- **Fixed policies.** `pos` is never mixed; Temp and Derived columns reset.
- **Overrides.** `PropagationRules` overrides per column and event. A
  split-by-measure rule is allowed only on float columns.
- **Corners.** Coedge columns are corners (the data at the start vertex) and follow
  loop edits.

## 7. Domains

| Domain | Size | Notes |
|---|---|---|
| Vertex, Edge, Coedge, Loop, Face, Shell, Region | Element capacity | Topology plus user columns |
| **FaceSide** | `2 × face capacity` | Index `2f+s`. Per-side material, absorption, region-facing annotations. Resized and permuted *with* the Face domain: face permutation π induces `2π(f)+s` |
| Complex | 1 | Global metadata, generator parameters, tile frame |

## 8. Schemas (UberTopo level)

```cpp
struct Schema {
  util::string name;          // "acoustic.absorption"
  uint16_t version;           // 2
  const ColumnType *type;     // f32x8 (octave bands 63 Hz..8 kHz)
  Unit unit;                  // dimensionless
  Role role;                  // none | position | normal | direction | color | id ...
  Kind kind;                  // intensive | extensive | categorical | identity | derived
  DomainMask domain_hint;     // FaceSide
  PolicySet policies;         // interp / split / merge / lod / reverse
  DefaultSource default_src;  // literal | via material table | computed
  util::Vector<Migration> migrations;
};
```

- **Namespaces** follow the research: `geom.*`, `topo.*`, `sem.*`, `mat.*`,
  `acoustic.*`, `optical.*`, `ir.*`, `rf.*`, `medium.*`, `road.*`, `proc.*`, `survey.*`,
  `src.*`.
  - *Built in `medium.*`:* `medium.occupancy`, a `uint8` column on regions: 0 unknown,
    1 solid, 2 empty ([01 §6](01-cell-complex.md#6-shells-and-regions-maintenance-model)).
    A later medium goes beside it: air means empty, any other medium solid, and a region
    without one keeps its occupancy.
  - *Built for the bodies of procedural graphs* (`shape/body/body.h`), all on faces: `sem.class` and `mat.name`, `uint32`
    numbers in the body's sorted lists of names, `mat.thickness`, a `double` in metres (0: not stated), and `proc.draw`,
    the draw key.
- **Material lookup.** A **material table** holds the material properties, and the
  material table uses columnar storage like other tables. Elements carry a `MaterialRef` on the FaceSide or Region.
  Per-element spectra are overrides only. The schema's `default_src` resolves
  element → material → default.
- **Units** live in the schema, never per value. They are checked when procedural
  graphs connect columns, in a later design.
- **Computed attributes** (area, normal, dihedral angle, wedge angle for diffraction)
  are registered with a compute function and dependency versions. They live in the
  same page store and are invalidated by the topology or geometry version.

## 9. Bindings

- **Binding descriptors.** Every column type registers its binding descriptor, so the
  TS layer can enumerate a domain's columns and get typed-array views of dense pages.
  This is Sculptcore's `napi_vector_bridge` idea, applied to pages.
- **Absent and constant pages** are exposed as `{state, constant}` and are not
  materialised for a read.
- **Writes from TS** go through `write(i)`/`mutable_page`, so copy-on-write is
  preserved.
- **Timing.** The N-API work is deferred (DEC-006). This section sets the requirement
  the column interface must meet; the binding work itself comes later.

## 10. Testing

- **Propagation invariants** (from the research): extensive conservation; intensive
  integral conservation under splits; `swap_sides` involution; identity stability under
  identical regeneration.
- **Copy-on-write:** a snapshot is unchanged after any sequence of writes to the
  original; page sharing counts are as expected; page hashes are equal for equal
  content and independent of padding.
- **Open extension:** a test-only custom column class registered from a test
  translation unit round-trips through serialise, permute, propagate and share without
  any change to core code. This guards DEC-007.

## 11. Value pools (P1b, as built)

Code: litestl `attr/pool_ref.h`, `pool_slots.h`, `pool.h`, `pool_store.{h,cc}`. Guide: litestl
`documentation/attributes.md` ("Value pools"). Decision: [DEC-015](../../decisions.md).

### Liveness and roots

- A slot is live iff it holds a node. Only `collect` and `canonicalize` free slots. Unreachable
  entries stay live until the next collect, and `intern` may resurrect one (it is equal and immutable).
- `collect(roots)` marks from the ref columns of the root groups (Temp and Derived included), then
  the extra `RefRoot`s (the P3 journal is one), then the inner refs of marked entries. It sweeps each
  pool in ascending slot order.
- Marking validates every ref. A dangling ref, a malformed one (`{0, s != 0}`), a ref refused by
  `Roots::accept`, or a column default other than `kNoRef` fails the call and changes nothing.
- **Rooting rule:** a `PoolRef` held outside a root must not survive a collect. Owners collect only at
  operation boundaries and at deterministic points.
- A `const T &` from `get` is valid until the next collect, canonicalize, read, assignment or
  destruction of that store.
- A ref embedded in a user struct inside `Column<UserStruct>` is invisible to mark. Arrays of refs
  (`Column<std::array<PoolRef, N>>`) are a `static_assert`: use a custom column with the ref hooks.
- Custom columns that store refs override the ref hooks (per-column virtual dispatch, DEC-007).
- **Free-list order:** LIFO. `collect` pushes freed slots in descending index order, so the lowest
  index is reused first. Slot reuse is deterministic if collect points are.
- **Test quarantine:** `set_reuse_freed(false)` keeps freed slots unused, so a forgotten root still
  shows up in `audit`. It is a runtime option, not tied to `LITESTL_ATTR_CHECKS`, so slot numbering
  does not differ between build configurations.

### Snapshots and memory

- `PoolStore` is a value type. Copying it costs O(slot pages). Entry nodes are shared through an
  atomic `holders` count, the number of slot pages that point at the node. A node is freed at 0.
- Slot pages are atomically refcounted and copy-on-write. Freeing a slot in a shared page copies the
  page first.
- **Dedup index:** a base table plus a small delta, both copy-on-write. While the base is shared,
  removals are lazy. Lookups verify each candidate against the current slot word, the node's full
  hash and `equal`, so the index layout never changes a result.
- The delta is materialised when it exceeds `max(1024, base_live / 8)`.
- **Slot page size: 2^10 slots (8 KB).** See the benchmark below.

### Entry values

- `PoolTraits<T>` must define `has_refs`. Raw-byte traits exist only for arithmetic types,
  `math::Vec`, `std::array` of arithmetic, and `util::string`. Every other type supplies
  `hash_into`, `equal`, `write` and `read`.
- `equal` must compare floats bitwise. `operator==` disagrees with the hash on -0.0 and NaN.
- Entry hashes use the domain tag `litestl.attr.pool.v1`.
- Every add interns. Ref equality is value equality within a pool.

### Canonical form and I/O

- `canonicalize` renumbers slots by first reference in three phases, each with its own inner-ref
  closure: hashed columns (groups in the given order, columns in `canonical_column_order()`), then
  Temp and Derived columns, then extra roots. It drops unreachable slots, so it implies collect.
- Bytes and hashes cover only the hashed closure. Temp, Derived and extra-root data never reach them.
- `write` and `hash_into` require `canonical(roots)`: the store stamp and every root group's
  `version()` are unchanged since `canonicalize`.
- **Owner write:** copy the owner (O(pages)), canonicalize the copy, then write the store and the
  groups. The original is untouched.
- **Owner read:** read into a fresh owner, `audit(require_reachable)`, then move-assign. Strict
  mode rejects any stream that canonicalize would change, so read then write is byte-identical.
- A group hash alone hashes slot numbers. It is not a content identity.

### Cross-store rule

- A raw `PoolRef` copied between stores resolves silently to the wrong entry, and the column layer
  cannot detect it. Move entries with `import` (deep re-intern by key, memoised) or `import_rows`.
  Cross-owner `mix_from` must go through `import_rows`.

### Threading

- Distinct snapshots may be used from different threads at once.
- One writer per store. `intern`, `collect` and `canonicalize` are writes.

### Benchmark (`bench_attr_pool`, clang 19 Release, WSL, `uint64` entries, slot page 2^10)

| Entries | Intern miss (ns) | Intern hit (ns) | Find miss (ns) | Copy owner (µs) | Copy, then 1% edits: slot pages / index (KB) | Collect, 10% garbage (ms) | Canonicalize (ms) |
|---|---|---|---|---|---|---|---|
| 10³ | 110 | 31 | 34 | 0.2 | 8.0 / 0.5 | 0.01 | 0.04 |
| 10⁴ | 104 | 33 | 37 | 0.3 | 8.0 / 2.5 | 0.14 | 0.78 |
| 10⁵ | 144 | 37 | 41 | 2.3 | 16.0 / 42.5 | 1.40 | 4.8 |
| 10⁶ | 200 | 120 | 84 | 47 | 88 / 170 | 20.5 | 73 |

- Acceptance: intern hit at 10⁵ is 1.2× the 10³ time (bound 3×), met. `collect` at 10⁶ is 20.5 ms
  (bound 50 ms), met. Index bytes copied stay within the bound at every size, met.
- We **missed** the bound on copy time. The bound allowed a copy at 10⁶ to take 15× as long as a copy at 10⁵, but we measured 17–20×. Copying is linear in pages (977
  slot pages and 245 column pages at 10⁶), and at that size each page-header touch is a cache or TLB
  miss. An O(1) copy needs a shared page directory, deferred (see todos.md).

### Page-size decision

- Kept 2^10. The planned rule (within 10% of the best intern hit, then least copy-on-write) would
  pick 2^8. But 2^8 makes the snapshot copy 3–7× slower (16.7 µs against 2.3 µs at 10⁵), to save about
  6 KB per 1% edit. Intern-hit timings across sizes fall within run-to-run noise.

### Rejected alternative

- **Refcounts with a column-to-store binding** (the design 05 funnel). Per-snapshot counts plus
  binding caused blockers in review: reading into an owner, group assignment, snapshots inheriting
  journal counts, unbound columns, and parallel permute races. The owner chose mark-and-sweep.

### Tests

- `test_attr_pool` (unit, with structural fuzz that re-signs the hash), `test_attr_pool_model`
  (long, reference model across page shifts 2 and 10), `test_attr_pool_threads` (TSan, with a
  `getMemorySize` baseline), `test_attr_pool_digest` (pinned `{0x73283dc9b10b45d0, 0x7a0914cd7544d6fa}`,
  identical at both slot page shifts).
- Owner pattern: `test_smoke_pools` in UberTopo. The owner contract for P4 is in
  [07 §13](07-topology-api.md#13-pool-owner-contract-for-p4).
