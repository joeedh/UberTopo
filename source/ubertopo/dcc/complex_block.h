#pragma once

/** \file
 * The `ubertopo.Complex` block type: a coredcc block whose data is a complex
 * with its editor and journal (plan 2026-11-29-delegated-undo §3.3, OQ-3).
 *
 * - ComplexBlock<C> is the block's data. It never moves while the block exists
 *   (claim 4), so the editor's `Complex&` stays valid.
 * - JournalCell<C> holds the journal and the adapter state. The block data
 *   holds the only strong reference; each EditCommand holds a weak one, so a
 *   command releases its transactions in any block state, and a command that
 *   outlives the block finds nothing to release (OQ-7).
 * - ComplexProvider<C> is the BlockProvider: data, forEachRef (a complex holds
 *   no RefCells), destroy, byteSize, duplicate, and serialize / deserialize
 *   through the complex's own stream (plan 2026-12-03-complex-serialize).
 * - SpatialCache<C> is what the block's Spatial answers from (complex_spatial.h;
 *   plan 2026-12-01-complex-spatial).
 * - The block's one T(f) cache is its editor's (Editor::tess, EditTess; plan
 *   2026-12-02-uv-generation OI-UV-5, W1c), flushed by tess() on the block's
 *   owning thread. Spatial and the render source read const copies of it.
 */

#include "coredcc/base/iface/registry.h"
#include "coredcc/bvh/box.h"
#include "coredcc/lib/block_io.h"
#include "coredcc/lib/library.h"
#include "coredcc/lib/provider.h"
#include "coredcc/lib/registry.h"

#include "ubertopo/curves/curve.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/edit/journal.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/stream_stamp.h"
#include "ubertopo/topo/tess_cache.h"

#include "litestl/io/bytes.h"

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"

#include <array>
#include <map>
#include <span>
#include <memory>
#include <string>
#include <vector>
#include <utility>

namespace ubertopo::dcc {

template <geom::CoordType C> class EditSession;

/** The journal of one complex, and what the adapter keeps beside it. */
template <geom::CoordType C> struct JournalCell {
  topo::Journal<C> journal;
  /** The id of the newest transaction an EditCommand committed or redid, or 0.
   * A top_id() that differs at exec means something committed without a
   * command (the top check, §3.3). */
  uint64_t last_issued = 0;
  /** Set for the whole of an EditCommand's exec: no nesting on one block. */
  bool in_exec = false;
  /** A release dropped transactions; the next exec collects (review 3, 9). */
  bool collect_next = false;
  /** Collect when the store has taken this many slots since the last one. */
  uint64_t collect_threshold = 256;
  /** The write scope (plan 2026-11-30-datapath-undo §3.3.2): open only while an
   * EditCommand's own code is inside a transaction it opened (a txn body, or a
   * live update). Datapath setters write only then, through @c session's
   * editor. @c owner is the EditCommand that opened it, for the handler's
   * check that the running command is that one (§3.3.3, step 2). All three
   * are set and cleared together. */
  uint32_t write_open = 0;
  EditSession<C> *session = nullptr;
  const void *owner = nullptr;
  /** Clears the adapter made, by cause, for reports and tests. */
  struct Clears {
    uint32_t uncommanded = 0; /* the top check */
    uint32_t refused = 0;     /* an undo or redo found its handles not on top */
    uint32_t drag = 0;        /* a cancelled drag that an outside write poisoned */
  } clears;

  JournalCell()
  {
    journal.track_releases(true);
  }
};

template <geom::CoordType C> class ComplexBlock;

/** What the block's Spatial answers from (plan 2026-12-01-complex-spatial §2.3):
 * points in tile-local doubles, filled from the complex alone and kept while
 * the stamps of the columns it read are unchanged. Adapter state, so a const
 * block may refill it; complex_spatial.h fills and reads it. */
/** How Spatial's Face queries find the faces to test (face_rows.h). */
enum class FaceSearch : uint8_t {
  Auto, /* use the tree if its expected speedup outweighs the cost of building it */
  Scan, /* every row: the reference, for tests and the bench */
  Tree, /* always the tree, for tests and the bench */
};

template <geom::CoordType C> struct SpatialCache {
  using d3 = litestl::math::double3;
  /** An edge's chain in `chain`: vs[0], its flattening points, vs[1]. */
  struct Run {
    uint32_t row = 0;
    uint32_t first = 0, count = 0;
    coredcc::Box3d box;
  };
  bool filled = false;
  std::array<uint64_t, 17> stamps{};
  coredcc::Box3d box;
  /** Vertex positions by row (dead rows too, never read). */
  litestl::util::Vector<d3> pts;
  litestl::util::Vector<uint32_t> verts; /* live vertex rows, ascending */
  litestl::util::Vector<Run> edges;      /* live edges, ascending; firsts index chain */
  litestl::util::Vector<d3> chain;

  /* Flattening is what an edge refill costs, so it is kept per edge across
   * refills while what it is made from is unchanged (§2.3). Pool entries are
   * immutable, so a ref names one value until a collect frees its slot; every
   * entry is dropped when `k.geom`'s version or `.g.skeleton_tol` moves.
   * Faces keep nothing of their own: they read `tess`. */

  /** One edge's flattening points, kept while its curve ref, range and end
   * positions are (flattening drops points that round onto the ends). */
  struct EdgeEntry {
    bool live = false;
    litestl::attr::PoolRef curve;
    double range[2] = {0, 0};
    geom::Point<C> ends[2] = {};
    litestl::util::Vector<d3> interior; /* vs[0] -> vs[1] */
  };
  litestl::util::Vector<EdgeEntry> edge_entries; /* by edge row */

  /** A const copy of the block's editor's TessCache (W1c), taken at the last
   * refill: a face is T(f) from its entry, or its loop segments when T(f)
   * fails (its stored positions and loop_off). Never updated here. */
  topo::TessCache<C> tess;
  /** The editor's face BVH over the same faces as `tess` (DEC-023), taken by
   * a Face query when it wants one (face_rows.h) and dropped by a refill. */
  topo::FaceBvh<C> faces;
  bool has_faces = false;
  /** Face queries scanned since the last refill, and since the block was
   * made: what decides when the tree is worth taking, and worth building. */
  uint32_t face_scans = 0;
  uint64_t all_face_scans = 0;
  /** The triangles of `tess`. */
  uint64_t tris = 0;
  FaceSearch face_search = FaceSearch::Auto;
  uint64_t geom_stamp = 0, tol_stamp = 0;
  /** The refill's Skeleton, for its tolerance: the edges whose key changed
   * are flattened with it in parallel (flatten_edge_points). */
  std::unique_ptr<topo::Skeleton<C>> sk;
  /** Refills and edges flattened so far, for tests and the bench. */
  uint64_t fills = 0, edge_flattens = 0;

  void drop_faces()
  {
    faces = topo::FaceBvh<C>();
    has_faces = false;
    face_scans = 0;
  }
  void drop()
  {
    filled = false;
    drop_faces();
    edge_entries.clear();
    tess = topo::TessCache<C>();
    sk.reset();
  }
};

/** The datapath struct of a face (complex_api.h registers it). */
inline constexpr const char *kFaceStruct = "ubertopo.Face";
/** Names the face column that the datapath exposes as `faces[k].weight`. Create it before the editor runs. */
inline constexpr const char *kFaceWeightColumn = "weight";

/* ---- keys ---- */

/** A persistent ID as its key: 32 lowercase hex digits, hi word first. */
inline std::string id_key(ident::PersistentId id)
{
  static const char *digits = "0123456789abcdef";
  std::string s(32, '0');
  for (int i = 0; i < 16; i++) {
    s[15 - i] = digits[(id.hi >> (4 * i)) & 15];
    s[31 - i] = digits[(id.lo >> (4 * i)) & 15];
  }
  return s;
}

/** Parses a key spelled exactly as id_key spells it; false for any other
 * spelling (uppercase, a 0x prefix, fewer or more digits). */
inline bool parse_id_key(std::string_view s, ident::PersistentId *out)
{
  if (s.size() != 32) {
    return false;
  }
  ident::PersistentId id;
  for (int i = 0; i < 32; i++) {
    const char c = s[size_t(i)];
    uint64_t d;
    if (c >= '0' && c <= '9') {
      d = uint64_t(c - '0');
    }
    else if (c >= 'a' && c <= 'f') {
      d = uint64_t(c - 'a' + 10);
    }
    else {
      return false;
    }
    uint64_t &w = i < 16 ? id.hi : id.lo;
    w = (w << 4) | d;
  }
  *out = id;
  return true;
}

/** A datapath collection item: an element of a held complex, by persistent ID
 * (plan 2026-11-30-datapath-undo §3.3.1). The block keeps one per element the
 * datapath has reached (ComplexBlock::item), so a PointerRef to it stays valid
 * while the block exists; the row is looked up again on every access. */
template <geom::CoordType C> struct ElementItem {
  const ComplexBlock<C> *block = nullptr;
  topo::Grp g = topo::Grp::Verts;
  ident::PersistentId id;
};

/** What the last repeated save wrote of a complex, and its stamp then. */
struct KeptStream {
  topo::StreamStamp stamp{};
  std::vector<uint8_t> bytes;
};

/** The data of an `ubertopo.Complex` block. Neither copyable nor movable. */
template <geom::CoordType C, class Self> class EditCommand;
template <geom::CoordType C> struct ComplexProvider;
namespace test_access {
struct Access; /* defined only in tests (tests/dcc/dcc_test_access.h) */
}

/** A complex held by a coredcc block, with its editor and journal.
 *
 * Nothing outside the adapter can change the complex (plan
 * 2026-11-30-datapath-undo §3.3.8): the complex, the editor and the journal
 * cell are private, and only EditCommand, EditSession and the block provider
 * reach them. Everyone else gets const views. In builds with
 * LITESTL_WRITE_GUARD a write guard also locks the complex's stores, so a write
 * that gets past the access rules (a const_cast, a stale span) aborts at the
 * write instead of clearing the undo history later. */
template <geom::CoordType C> class ComplexBlock {
public:
  ComplexBlock() : cell(std::make_shared<JournalCell<C>>()), ed(k, &cell->journal)
  {
    hold();
  }
  explicit ComplexBlock(topo::Complex<C> &&from)
      : k(std::move(from)), cell(std::make_shared<JournalCell<C>>()), ed(k, &cell->journal)
  {
    hold();
  }
  ComplexBlock(const ComplexBlock &) = delete;
  ComplexBlock &operator=(const ComplexBlock &) = delete;
  ComplexBlock(ComplexBlock &&) = delete;
  ComplexBlock &operator=(ComplexBlock &&) = delete;

  const topo::Complex<C> &complex() const
  {
    return k;
  }
  const topo::Editor<C> &editor() const
  {
    return ed;
  }
  const JournalCell<C> &journal_cell() const
  {
    return *cell;
  }
  /** The datapath item for the element of group @p g with ID @p id. Items
   * are adapter state, not complex data: they hold no row. */
  ElementItem<C> *item(topo::Grp g, ident::PersistentId id) const
  {
    ElementItem<C> &it = items[{uint8_t(g), id}];
    it.block = this;
    it.g = g;
    it.id = id;
    return &it;
  }
  /** The Spatial cache (complex_spatial.h). Adapter state, not complex data,
   * so a const block hands it out to be refilled. */
  SpatialCache<C> &spatial_cache() const
  {
    return spatial;
  }
  /** The block's one TessCache: its editor's (Editor::tess), flushed now.
   * Call on the block's owning thread; copy it to keep it past the next edit
   * or to read it elsewhere. A cache, not complex data, so a const block
   * flushes it: the flush writes nothing the document can see. */
  const topo::TessCache<C> &tess() const
  {
    return const_cast<topo::Editor<C> &>(ed).tess();
  }
  /** A copy of the editor's face BVH (Editor::face_bvh), flushed now: the
   * tree over tess()'s faces. The same rules as tess(). */
  topo::FaceBvh<C> face_bvh() const
  {
    return const_cast<topo::Editor<C> &>(ed).face_bvh();
  }

private:
  template <geom::CoordType, class> friend class EditCommand;
  friend class EditSession<C>;
  friend struct ComplexProvider<C>;
  friend struct test_access::Access;

  /** Locks the complex's stores against writes from outside its editor.
   * First, so it outlives the stores bound to it. */
  litestl::attr::WriteGuard guard{"ubertopo::dcc::ComplexBlock"};
  topo::Complex<C> k;
  std::shared_ptr<JournalCell<C>> cell;
  topo::Editor<C> ed;
  mutable std::map<std::pair<uint8_t, ident::PersistentId>, ElementItem<C>> items;
  /** After the complex: its Skeleton refers to it. */
  mutable SpatialCache<C> spatial;
  /** Null until a repeated save (BlockWriter::repeated) writes the complex. */
  mutable std::unique_ptr<KeptStream> kept;

  void hold()
  {
    /* Local mode validates only the region that each primitive touched. The
     * EditorOptions default checks the whole complex as a test oracle. Not OnCommit: a drag
     * keeps its transaction open, so a bad update would show, and lose the
     * whole drag at its end (plan 2026-12-21-dcc-edit-validation). */
    ed.options().validate = topo::ValidateMode::Local;
    k.bind_write_guard(&guard);
    ed.set_write_guard(&guard);
    guard.lock();
  }
};

/** Bytes a complex takes: its columns and caches, and its geometry store's
 * entries (KindOps::entry_bytes, an estimate). Not the journal: the commands
 * that own its transactions count those. */
template <geom::CoordType C> uint64_t complex_bytes(const topo::Complex<C> &k)
{
  uint64_t n = topo::edit_detail::snapshot_bytes(k);
  for (uint32_t p = 1; p <= k.geom.pool_count(); p++) {
    const litestl::attr::PoolBase &pool = k.geom.pool_any(p);
    for (uint32_t s = 0; s < pool.slot_count(); s++) {
      if (pool.live(s)) {
        n += curves::entry_bytes(k.geom, litestl::attr::PoolRef{p, s});
      }
    }
  }
  return n;
}

template <geom::CoordType C> struct ComplexProvider {
  void *data(const coredcc::Datablock &b) const
  {
    return b.clientData();
  }
  void forEachRef(const coredcc::Datablock &, coredcc::RefVisitor &) const {}
  void destroy(const coredcc::Datablock &b)
  {
    litestl::alloc::Delete(static_cast<ComplexBlock<C> *>(b.clientData()));
  }
  uint64_t byteSize(const coredcc::Datablock &b) const
  {
    auto *cb = static_cast<ComplexBlock<C> *>(b.clientData());
    return cb ? complex_bytes(cb->k) + (cb->kept ? uint64_t(cb->kept->bytes.size()) : 0) : 0;
  }
  /** A copy with an empty journal; its geometry store is collected, since its
   * copy holds entries only the source's journal roots (§3.7). */
  coredcc::Status duplicate(const coredcc::Datablock &src, coredcc::BlockCopy &out)
  {
    auto *from = static_cast<ComplexBlock<C> *>(src.clientData());
    if (!from) {
      return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition, "ubertopo.Complex: no data to copy");
    }
    auto *cb = litestl::alloc::New<ComplexBlock<C>>("ubertopo::dcc::ComplexBlock", topo::Complex<C>(from->k));
    if (cb->ed.collect_geometry() != topo::EditCode::Ok) {
      litestl::alloc::Delete(cb);
      return coredcc::Status::error(coredcc::StatusCode::Internal, "ubertopo.Complex: collecting the copy failed");
    }
    out.setData(cb);
    return coredcc::Status();
  }
  /** The complex's stream (topo::write) as one blob. Refused while an edit is
   * open on the block (a drag keeps a transaction open across ticks), so a
   * save never holds uncommitted state; the host saves again after it.
   *
   * A repeated save (BlockWriter::repeated) keeps the stream, and the next one
   * writes it again while the complex's stamp is the same. Other saves neither
   * keep one nor use it. */
  coredcc::Status serialize(const coredcc::Datablock &b, coredcc::BlockWriter &out) const
  {
    auto *cb = static_cast<ComplexBlock<C> *>(b.clientData());
    if (!cb) {
      return coredcc::Status::error(coredcc::StatusCode::FailedPrecondition, "ubertopo.Complex: no data to save");
    }
    if (cb->cell->in_exec || cb->ed.depth() > 0) {
      return coredcc::Status::error(coredcc::StatusCode::Busy,
                                    (std::string("ubertopo.Complex '") + b.name().c_str() +
                                     "': an edit is open; save after it ends")
                                        .c_str());
    }
    if (out.repeated() && cb->kept && cb->kept->stamp == topo::stream_stamp(cb->k)) {
      out.bytes().blob(cb->kept->bytes);
      return coredcc::Status();
    }
    /* the stream is at most the complex's size in memory (runs only shrink
     * it); checked first, since litestl's ByteWriter has int sizes */
    const uint64_t size = complex_bytes(cb->k);
    if (size > coredcc::BytesWriter::kMaxBytes) {
      return coredcc::Status::error(coredcc::StatusCode::OutOfRange,
                                    (std::string("ubertopo.Complex '") + b.name().c_str() + "': " +
                                     std::to_string(size) + " bytes is more than a payload holds (" +
                                     std::to_string(coredcc::BytesWriter::kMaxBytes) + ")")
                                        .c_str());
    }
    litestl::io::ByteWriter w;
    const char *err = nullptr;
    if (!topo::try_write(cb->k, w, &err)) {
      return coredcc::Status::error(coredcc::StatusCode::Internal,
                                    (std::string("ubertopo.Complex '") + b.name().c_str() +
                                        "': " + (err ? err : "the complex can't be written")).c_str());
    }
    const std::span<const uint8_t> stream(w.data(), size_t(w.size()));
    out.bytes().blob(stream);
    if (out.repeated()) {
      if (!cb->kept) {
        cb->kept = std::make_unique<KeptStream>();
      }
      cb->kept->stamp = topo::stream_stamp(cb->k);
      cb->kept->bytes.assign(stream.begin(), stream.end());
    }
    return coredcc::Status();
  }
  /** A new block from serialize's blob: read with limits, and validated before
   * anything uses or freezes it (§2.2). The read charges what it allocates to
   * the load's limits as it goes (BlockReader::charge, through an
   * attr::ReadBudget), and caps the cells it hashes. coredcc's readPayload
   * refuses a payload the reader failed on or didn't read to its end; bytes
   * after the complex's stream inside the blob are checked here. */
  coredcc::Status deserialize(const coredcc::Datablock &, coredcc::BlockReader &in)
  {
    const std::span<const uint8_t> blob = in.bytes().blob();
    litestl::attr::ReadBudget budget;
    budget.max_cells = kMaxCells;
    budget.charge = [&](uint64_t bytes) { return in.charge(bytes); };
    topo::Complex<C> k;
    const char *err = nullptr;
    const bool ok = read_blob(blob, budget, k, &err);
    if (budget.refused) {
      return coredcc::Status::error(coredcc::StatusCode::OutOfRange,
                                    "ubertopo.Complex: the load's limits leave no room for the complex");
    }
    if (!ok) {
      return coredcc::Status::error(coredcc::StatusCode::InvalidArgument,
                                    (std::string("ubertopo.Complex: ") + (err ? err : "?")).c_str());
    }
    in.setData(litestl::alloc::New<ComplexBlock<C>>("ubertopo::dcc::ComplexBlock", std::move(k)));
    return coredcc::Status();
  }
  /** deserialize's read of a blob: read_options() with @p budget charged by
   * every group and the geometry store, and nothing after the stream. */
  static bool read_blob(std::span<const uint8_t> blob,
                        litestl::attr::ReadBudget &budget,
                        topo::Complex<C> &k,
                        const char **err)
  {
    topo::ReadOptions o = read_options();
    o.limits.budget = &budget;
    o.pool.budget = &budget;
    litestl::io::ByteReader r(blob.data(), blob.size());
    if (!topo::read(k, r, o, err)) {
      return false;
    }
    if (!r.at_end()) {
      if (err) {
        *err = "bytes after the complex";
      }
      return false;
    }
    return true;
  }
  /** Cells (the sum of column sizes over the complex's groups) a load may
   * read and hash: a large tile has a few million. */
  static constexpr uint64_t kMaxCells = uint64_t(1) << 30;
  /** What deserialize reads with: limits far above any tile UberTopo makes
   * (2^26 is coredcc's render limit for vertices), and validation. The budget
   * is deserialize's, per load. */
  static topo::ReadOptions read_options()
  {
    topo::ReadOptions o;
    o.limits.max_elements = 1u << 26;
    o.limits.max_columns = 1u << 12;
    o.pool.max_slots = 1u << 26;
    o.pool.max_entry_bytes = uint64_t(1) << 28;
    o.validate = true;
    return o;
  }
  static coredcc::lbt::Struct<ComplexProvider> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexProvider>(provider_struct_name(), sizeof(ComplexProvider));
    BIND_STRUCT_METHOD(st, data, MARGS("block"));
    BIND_STRUCT_METHOD(st, forEachRef, MARGS("block", "visitor"));
    BIND_STRUCT_METHOD(st, destroy, MARGS("block"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS("block"));
    BIND_STRUCT_METHOD(st, duplicate, MARGS("src", "out"));
    BIND_STRUCT_METHOD(st, serialize, MARGS("block", "out"));
    BIND_STRUCT_METHOD(st, deserialize, MARGS("block", "in"));
    return st;
  }
  static const char *provider_struct_name();
};

template <> inline const char *ComplexProvider<double>::provider_struct_name()
{
  return "ubertopo::dcc::ComplexProvider<double>";
}

/** The type name of complex blocks with coordinate type C. */
template <geom::CoordType C> const char *complex_type_name();
template <> inline const char *complex_type_name<double>()
{
  return "ubertopo.Complex";
}

template <geom::CoordType C> coredcc::TypeId complex_type()
{
  return coredcc::TypeId::of(complex_type_name<C>());
}

/** The coredcc client UberTopo's block types belong to. */
inline constexpr const char *kClientName = "ubertopo";

/** Registers the block type with @p rt's BlockTypeRegistry (and the
 * "ubertopo" client, if it isn't yet), with the datapath's data struct and
 * undo handler when given (register_complex in complex_api.h gives them). */
template <geom::CoordType C>
coredcc::Status register_complex_type(coredcc::Runtime &rt,
                                      coredcc::StructId data_struct = {},
                                      coredcc::SetUndoFn set_undo = {})
{
  const std::string impl = std::string(complex_type_name<C>()) + "#provider";
  if (coredcc::Status s = coredcc::registerImpl<coredcc::BlockProvider, ComplexProvider<C>>(rt, impl);
      !s.ok())
  {
    return s;
  }
  coredcc::Result<coredcc::Owned<coredcc::BlockProvider>> p = coredcc::own<coredcc::BlockProvider>(
      rt, impl, litestl::alloc::New<ComplexProvider<C>>("ubertopo::dcc::ComplexProvider"));
  if (!p.ok()) {
    return p.status();
  }
  coredcc::ClientRegistry &clients = rt.ext<coredcc::ClientRegistry>();
  const coredcc::ClientId client = coredcc::ClientId::of(kClientName);
  if (!clients.isRegistered(client)) {
    if (coredcc::Result<coredcc::ClientId> c = clients.add(kClientName); !c.ok()) {
      return c.status();
    }
  }
  coredcc::BlockTypeInfo info;
  info.name = complex_type_name<C>();
  info.client = client;
  info.dataStruct = data_struct;
  info.setUndo = std::move(set_undo);
  info.storage = coredcc::BlockStorage::Payload;
  info.payloadVersion = topo::kComplexFormat;
  return rt.ext<coredcc::BlockTypeRegistry>().add(info, std::move(p).value()).status();
}

/** A new complex block in @p lib, taking @p k. @p k should be valid: edits
 * check only around what they touch, so a fault elsewhere stays unreported.
 * validate(k, ValidateLevel::Global) finds it. The same goes for a block read
 * from a file, whose topology is checked on reading but whose geometry isn't. */
template <geom::CoordType C>
coredcc::Result<coredcc::BlockHandle>
create_complex_block(coredcc::Library &lib, std::string_view name, topo::Complex<C> k)
{
  auto *cb = litestl::alloc::New<ComplexBlock<C>>("ubertopo::dcc::ComplexBlock", std::move(k));
  coredcc::Result<coredcc::BlockHandle> h = lib.create(complex_type<C>(), name, cb);
  if (!h.ok()) {
    litestl::alloc::Delete(cb);
  }
  return h;
}

/** The block data behind @p h, or null when it isn't Live or isn't a
 * complex of coordinate type C. */
template <geom::CoordType C> ComplexBlock<C> *complex_block(const coredcc::Library &lib, coredcc::BlockHandle h)
{
  const coredcc::Datablock *d = lib.get(h);
  return d && d->type() == complex_type<C>() ? static_cast<ComplexBlock<C> *>(lib.data(h)) : nullptr;
}

} // namespace ubertopo::dcc
