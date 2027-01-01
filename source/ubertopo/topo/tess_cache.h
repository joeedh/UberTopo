#pragma once

/* TessCache: T(f) (face_tess.h) of every live face, kept between edits (plan
 * 2026-12-02-uv-generation §4.3, W1).
 *
 * What a face's entry holds, for every face with an entry:
 *  - the gathered positions, in FacePoints::gather_all order: the loops'
 *    corners, then the face's interior points. Kept for NoTess too, even when
 *    the loop walk stopped part-way (FaceBvh's bad block is their box);
 *  - loop_off (one per loop, then the end of the loop corners: loop_end());
 *  - T(f)'s triangles, as uint32 corner indices local to the face (none for
 *    NoTess);
 *  - the corner-to-coedge map (FacePoints::owner): one per corner, NONE for
 *    interior points. For an Ok face every loop corner maps to exactly one
 *    coedge; on a curved edge's flattening points several map to one.
 *
 *  - its box (the positions' min and max, empty if there are none) and its
 *    area-weighted normal: half the sum of T(f)'s triangles' cross products
 *    (its length is T(f)'s area), or for a face without triangles the
 *    same sum over its loops (Newell), both in to_double3 units.
 *
 * Status, defined from data (TessFaceStatus): Unbuilt (no entry: a dead or
 * never-built row), NoTess (FaceTess failed; reason() says why), Surfaced
 * (.f.surface set), Curved (an edge has .e.curve, the face no surface), Ok
 * (none of these). Only Ok faces take part in UV and flips.
 *
 * Storage: entries live in byte pages (RcBuffer), addressed through a paged
 * per-face table of TessSlot (page, offset, counts, status, generation). No
 * global offsets are stored, so rebuilding one face rewrites only its entry
 * and its slot; numbering() makes prefix offsets on demand. An entry that
 * no longer fits its place moves to the end of the last page; a full
 * compaction reclaims the holes once they outweigh the live bytes. Copying
 * the cache copies page handles only: O(pages), not O(faces).
 *
 * Page sizes: a small complex gets a small cache (plan
 * 2026-12-21-tess-cache-small). The first entry page holds kFirstPageBytes,
 * and each later one is as large as all the shared pages before it, up to
 * kPageBytes; no entry moves when a page is added. The first slot page holds
 * kFirstSlots and doubles as rows are added. It reaches kSlotsPerPage before
 * there is a second page, and every later page has kSlotsPerPage.
 *
 * Copy-on-write: an update writes a page (entry or table) in place only if
 * its handle is unique(), else it writes a copy of the page. A copy taken
 * before an update keeps seeing the old pages, bit for bit.
 *
 * Threads: one thread owns a shared cache. It runs every build and update,
 * and takes every copy (copying writes the pages' reference counts, which an
 * update reads to decide what it may write in place). Readers get copies,
 * which any number of threads may read at once. current() reads version
 * stamps, computed lazily into mutable fields of the complex: call it on the
 * owning thread.
 *
 * Staleness: the cache keeps tess_stamps(k) as of its last build or update.
 * update() retakes them, so a face it isn't given stays as it was in a cache
 * that says it is current: the one owner is also the only updater.
 *
 * Generations: the cache has a generation, which moves forward whenever an
 * entry changes. Each face keeps the generation of its entry's last real
 * change, and the one at which its row last gained an entry; rebuilt_at() is
 * that of the last full build, drop or compaction. changed_since(g) reads
 * them, so any number of readers, each keeping its own generation, learn what
 * changed since they last read (plan §4.3, W1b).
 *
 * Without an editor: refresh(k) finds the changed faces itself, by per-face
 * keys, and keeps each curved edge's flattening between calls (W1b; see
 * refresh). A cache that refreshes should be updated by nothing else. */

#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/rc_buffer.h"
#include "litestl/util/vector.h"
#include "ubertopo/geom/cdt/cdt.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/face_tess.h"

namespace ubertopo::topo {

/** What a TessCache holds for a face (see the header comment). */
enum class TessFaceStatus : uint8_t {
  Unbuilt,
  Ok,
  NoTess,
  Curved,
  Surfaced,
};

const char *tess_face_status_name(TessFaceStatus s);

/** One face's slot in the per-face table. Trivially copyable: the table is
 * paged like the entries. */
struct TessSlot {
  uint64_t generation = 0; /* the cache generation of the entry's last real change */
  uint64_t born = 0;       /* the cache generation at which the row gained its entry; 0 without one */
  uint32_t page = NONE;    /* NONE: no entry */
  uint32_t offset = 0;     /* bytes into the page */
  uint32_t corners = 0;    /* positions: loop corners, then interior points */
  uint32_t tris = 0;
  uint32_t loops = 0;
  uint8_t status = uint8_t(TessFaceStatus::Unbuilt);
  uint8_t reason = uint8_t(TessStatus::Ok);
  uint16_t pad = 0;
};
static_assert(sizeof(TessSlot) == 40);

/** One face's entry, as views into the cache's pages. Valid while the cache
 * (or the copy read) is neither updated nor destroyed. */
template <geom::CoordType C> struct TessFace {
  TessFaceStatus status = TessFaceStatus::Unbuilt;
  TessStatus reason = TessStatus::Ok;
  uint64_t generation = 0;
  std::span<const geom::Point<C>> pts;   /* every corner */
  std::span<const uint32_t> loop_off;    /* loops + 1; empty if Unbuilt */
  std::span<const geom::Triangle> tris;  /* indices into pts */
  std::span<const uint32_t> coedges;     /* per corner; NONE for interior points */
  /** The positions' box (both zero if there are none). */
  geom::Point<C> box_min{}, box_max{};
  /** The area-weighted normal that the header comment describes. It stays zero while Unbuilt. */
  litestl::math::double3 normal{0, 0, 0};

  /** The end of the loop corners: interior points, if any, follow. */
  uint32_t loop_end() const
  {
    return loop_off.empty() ? 0 : loop_off[loop_off.size() - 1];
  }
  uint32_t loop_count() const
  {
    return loop_off.empty() ? 0 : uint32_t(loop_off.size() - 1);
  }
  /** Corner @p i is a vertex: the first corner of its coedge's run, so the
   * coedge's start vertex (Complex::start_vert of coedges[i]). The other
   * corners are curved edges' flattening points and interior points. */
  bool is_vertex(uint32_t i) const
  {
    return i < loop_end() && (i == 0 || coedges[i] != coedges[i - 1]);
  }
  /** The loops alone, as FacePoints::view(). */
  geom::PolyView<C> view() const
  {
    return {pts.first(loop_end()), loop_off};
  }
  /** The loops and the interior points: T(f)'s corners. */
  geom::PolyView<C> all_view() const
  {
    return {pts, loop_off};
  }
};

/** Prefix offsets in face-row order, made on demand (TessCache::numbering):
 * face f's triangles are [tri_off[f], tri_off[f + 1]), its corners
 * [corner_off[f], corner_off[f + 1]). Both have rows() + 1 entries. */
struct TessNumbering {
  litestl::util::Vector<uint32_t> tri_off, corner_off;
};

/** What TessCache::update did. */
struct TessUpdate {
  /** The cache was never built, so update built it: every row may have
   * changed, and changed is empty. */
  bool full = false;
  /** The update ended in a compaction: every entry moved, though only the
   * rows in changed have new contents. */
  bool compacted = false;
  /** The rows whose entries changed (contents, status or reason, or an entry
   * gained or lost), ascending. */
  litestl::util::Vector<uint32_t> changed;
  /** Rows triangulated again: those given whose key moved (W1c), or every
   * row given that has no key yet. */
  uint32_t triangulated = 0;
};

/** What changed since a reader's generation (TessCache::changed_since). */
struct TessChanges {
  /** Read everything again: the cache was rebuilt, dropped or compacted
   * since (or the generation isn't this cache's). The lists are empty. */
  bool all = false;
  /** Faces with an entry then and now, whose entry changed. */
  litestl::util::Vector<uint32_t> changed;
  /** Faces whose row gained its entry since: new faces. A row deleted and
   * made again since is listed here, so a reader drops what it held for it. */
  litestl::util::Vector<uint32_t> added;
  /** Rows that lost their entry since: deleted faces. A face made and
   * deleted since is listed too, though the reader never saw it. */
  litestl::util::Vector<uint32_t> deleted;
  /** The cache's generation: the reader's next one. */
  uint64_t generation = 0;
};

/** What TessCache::refresh did. */
struct TessRefresh {
  /** Built from nothing: the first refresh, or one after a drop. Every row
   * may have changed (changed_since answers "all"), and changed is empty. */
  bool full = false;
  /** The keys were dropped: k.geom's ref_version() or .g.skeleton_tol's
   * version moved, so a kept curve ref might name another curve. full too. */
  bool dropped = false;
  bool compacted = false;
  /** Rows whose key changed, so whose T(f) was made again, ascending (empty
   * if full: every row was). */
  litestl::util::Vector<uint32_t> rebuilt;
  /** Rows whose entries changed, ascending: a subset of rebuilt. */
  litestl::util::Vector<uint32_t> changed;
  /** Curved edges flattened. */
  uint32_t flattened = 0;
};

/** refresh's state: the per-face keys and the per-edge flattenings
 * (tess_refresh.cc). */
template <geom::CoordType C> struct TessKeys;

/** Owns a cache's TessKeys. A copy starts without them: copies are for
 * readers, and copying stays O(pages). */
template <geom::CoordType C> class TessKeysHolder {
public:
  TessKeysHolder() = default;
  TessKeysHolder(const TessKeysHolder &) {}
  TessKeysHolder(TessKeysHolder &&o) noexcept : p_(o.p_)
  {
    o.p_ = nullptr;
  }
  TessKeysHolder &operator=(const TessKeysHolder &o)
  {
    if (this != &o) {
      reset();
    }
    return *this;
  }
  TessKeysHolder &operator=(TessKeysHolder &&o) noexcept
  {
    if (this != &o) {
      reset();
      p_ = o.p_;
      o.p_ = nullptr;
    }
    return *this;
  }
  ~TessKeysHolder()
  {
    reset();
  }
  TessKeys<C> *get() const
  {
    return p_;
  }
  /** The keys, made empty if there are none. */
  TessKeys<C> &make();
  void reset();

private:
  TessKeys<C> *p_ = nullptr;
};

template <geom::CoordType C> class TessCache {
public:
  using Point = geom::Point<C>;

  /** The most bytes an entry page shared by several entries holds. A bigger
   * entry gets a page of its own. */
  static constexpr uint32_t kPageBytes = 1u << 16;
  /** Bytes of the first entry page. */
  static constexpr uint32_t kFirstPageBytes = 1u << 11;
  /** Slots per page of the per-face table (20 KiB), but for the first page
   * of a table with fewer rows. */
  static constexpr uint32_t kSlotsPerPage = 512;
  /** Slots of the smallest first page: a power of two, as kSlotsPerPage is. */
  static constexpr uint32_t kFirstSlots = 16;
  /** Holes are compacted once they exceed the live bytes and reach 4 times
   * them, but no less than kCompactMin and no more than kCompactMax. */
  static constexpr uint64_t kCompactMin = uint64_t(1) << 14;
  static constexpr uint64_t kCompactMax = uint64_t(4) * kPageBytes;

  /** Builds an entry for every live face of @p k (in parallel; the result,
   * byte for byte, doesn't depend on the number of threads) and takes the
   * stamps. */
  void build(const Complex<C> &k);
  /** Rebuilds the entries of the face rows @p faces (any order, repeats
   * allowed; rows dead or beyond the faces' capacity lose their entries),
   * then retakes the stamps. A face left out stays as it was. Each rebuilt
   * entry is compared with the old one: an equal one is left untouched,
   * keeping its generation, and isn't reported. The faces' edges are
   * flattened on this thread, then T(f) is built in parallel; the result
   * doesn't depend on the number of threads. Builds instead if the cache was
   * never built.
   *
   * Since W1c it keeps refresh's per-edge keys and flattenings for the edges
   * of the rows it is given, and a per-face key for each row it writes: a
   * row given again whose key is unchanged is skipped before triangulating,
   * and a curved edge whose key is unchanged isn't flattened again. The
   * editor's marks name more rows than change, so this is what keeps a drag
   * near refresh's cost. The keys go with build(), drop(), a collect and a
   * tolerance change, as refresh's do. */
  TessUpdate update(const Complex<C> &k, std::span<const uint32_t> faces);
  /** Brings the cache up to @p k with no row marks, for a complex held
   * without an editor (plan §4.3 "Changes without an editor"):
   *  - each face's key is its surface ref, face_proj_axis, its loops' stored
   *    points and offsets, and per coedge its row, (edge << 1 | sense) and
   *    its edge's flattening generation. A face whose key changed is
   *    triangulated again, and reported only if its entry changed;
   *  - each curved edge's flattening is kept, keyed on its curve ref,
   *    .e.range and end vertex positions, and made again (in parallel) only
   *    when the key changes and a face needs it;
   *  - the keys are dropped, and the cache built from nothing, when k.geom's
   *    ref_version() or .g.skeleton_tol's version moves: a collect may have
   *    reused a curve's slot. Interns don't move ref_version();
   *  - returns at once if no stamped column (tess_stamps), ref_version() or
   *    the tolerance moved since the last refresh.
   * Builds on the first call. A cache built or copied without keys makes
   * them, triangulating every face, and reports only real changes. update()
   * forgets the keys of the rows it is given, so mixing the two stays
   * correct, but a refreshing cache should have no other updater. */
  TessRefresh refresh(const Complex<C> &k);
  /** True if @p k's columns are those the cache was last built or updated
   * from (tess_stamps). */
  bool current(const Complex<C> &k) const
  {
    return built_ && stamps_ == tess_stamps(k);
  }
  bool built() const
  {
    return built_;
  }

  /** The per-face table's size: at least the faces' capacity at the last
   * build or update. Rows at or beyond it are Unbuilt. */
  uint32_t rows() const
  {
    return rows_;
  }
  TessFaceStatus status(uint32_t f) const
  {
    return f < rows_ ? TessFaceStatus(slot_ref(f).status) : TessFaceStatus::Unbuilt;
  }
  /** Says why a NoTess face has no T(f), and returns Ok for any other face. */
  TessStatus reason(uint32_t f) const
  {
    return f < rows_ ? TessStatus(slot_ref(f).reason) : TessStatus::Ok;
  }
  /** The cache generation of face @p f's last real change (0: never). */
  uint64_t generation(uint32_t f) const
  {
    return f < rows_ ? slot_ref(f).generation : 0;
  }
  /** Face @p f's entry (empty spans and Unbuilt if it has none). */
  TessFace<C> face(uint32_t f) const;
  std::span<const Point> positions(uint32_t f) const
  {
    return face(f).pts;
  }
  std::span<const uint32_t> loop_off(uint32_t f) const
  {
    return face(f).loop_off;
  }
  uint32_t loop_end(uint32_t f) const
  {
    return face(f).loop_end();
  }
  std::span<const geom::Triangle> triangles(uint32_t f) const
  {
    return face(f).tris;
  }
  std::span<const uint32_t> coedges(uint32_t f) const
  {
    return face(f).coedges;
  }

  /** The cache's generation: moves forward when any entry changes. */
  uint64_t generation() const
  {
    return gen_;
  }
  /** The generation of the last full build, drop or compaction. */
  uint64_t rebuilt_at() const
  {
    return rebuilt_at_;
  }
  /** The generation at which row @p f gained its entry (0: it has none). */
  uint64_t born(uint32_t f) const
  {
    return f < rows_ ? slot_ref(f).born : 0;
  }
  /** What changed since a reader's generation @p since (the generation()
   * it last read at; 0 if it never read). Reads only: each reader keeps its
   * own generation. "All" if the cache was built, dropped or compacted
   * since, if it isn't built, or if @p since is beyond generation(); else
   * exact lists, by the per-face generations. O(rows()). */
  TessChanges changed_since(uint64_t since) const;
  /** Drops every entry (and refresh's keys): the next update or refresh
   * builds, and changed_since answers "all" from now on for any earlier
   * generation. For an owner whose complex changed in ways it can't list
   * (W1c's EditTess: a Global mark, invalidate, check_index_stamp). */
  void drop();
  /** Prefix offsets of the triangles and corners in face-row order. */
  void numbering(TessNumbering &out) const;
  /** Rewrites every entry, in row order, into new pages, dropping the holes
   * that moved and deleted entries left. Contents and generations stay; the
   * cache generation moves forward and rebuilt_at() is set to it. */
  void compact();

  /* ---- storage, for tests and diagnostics ---- */

  /** Face @p f's slot (a default one beyond rows()). */
  TessSlot slot(uint32_t f) const
  {
    return f < rows_ ? slot_ref(f) : TessSlot();
  }
  uint32_t page_count() const
  {
    return uint32_t(pages_.size());
  }
  /** Identity of entry page @p p's buffer (shared between copies until one
   * writes it). */
  const void *page_id(uint32_t p) const
  {
    return pages_[p].id();
  }
  /** Bytes entry page @p p has room for. */
  uint32_t page_bytes(uint32_t p) const
  {
    return pages_[p].capacity();
  }
  /** Rows slot page @p p has room for. */
  uint32_t slot_page_slots(uint32_t p) const
  {
    return slot_pages_[p].capacity();
  }
  uint32_t slot_page_count() const
  {
    return uint32_t(slot_pages_.size());
  }
  const void *slot_page_id(uint32_t p) const
  {
    return slot_pages_[p].id();
  }
  /** Bytes of the entries (padded), and of the holes between them. */
  uint64_t live_bytes() const
  {
    return live_;
  }
  uint64_t dead_bytes() const
  {
    return dead_;
  }
  /** The same entries, slots and layout, byte for byte, and the same
   * stamps and generations. */
  bool same_as(const TessCache &o) const;
  /** The same entries (status, reason and contents) for every row,
   * whatever their generations or where they are stored. */
  bool same_entries(const TessCache &o) const;

private:
  /* build and update with a skeleton that already holds every flattening
   * and interior point they read (then frozen) */
  void build_from(const Complex<C> &k, Skeleton<C> &sk);
  TessUpdate update_from(const Complex<C> &k, std::span<const uint32_t> sorted_rows, Skeleton<C> &sk);
  /* update() after sorting: keys the rows, then update_from on those whose
   * key moved (tess_refresh.cc) */
  TessUpdate update_rows(const Complex<C> &k, std::span<const uint32_t> sorted_rows);
  /* freezes @p sk holding what the live faces of @p rows (or every live
   * face, if @p all) read: their curved edges flattened in parallel, their
   * interior points (tess_refresh.cc). For @p rows the flattenings are kept
   * under refresh's per-edge keys and reused while a key holds (W1c) */
  void warm_faces(const Complex<C> &k, Skeleton<C> &sk, std::span<const uint32_t> rows, bool all);
  /* refresh's per-edge keys, made if missing, dropped first if a collect
   * or a tolerance change came since they were taken */
  TessKeys<C> &edge_keys(const Complex<C> &k);
  /* refresh's keys of these rows are forgotten (update was given them) */
  void forget_keys(std::span<const uint32_t> rows);
  const TessSlot &slot_ref(uint32_t f) const
  {
    return slot_pages_[f / kSlotsPerPage].data()[f % kSlotsPerPage];
  }
  TessSlot &slot_mut(uint32_t f);
  void ensure_rows(uint32_t n);
  uint8_t *page_mut(uint32_t p);
  /* room for @p bytes (a multiple of 16) at the end of the tail page, or on
   * a new page; returns the page, sets @p offset */
  uint32_t alloc(uint32_t bytes, uint32_t &offset);
  void clear_storage();

  litestl::util::Vector<litestl::util::RcBuffer<uint8_t>> pages_;
  litestl::util::Vector<uint32_t> page_used_; /* bytes in use per page */
  uint32_t tail_ = NONE;                      /* the page new entries go to */
  uint64_t shared_ = 0;                       /* capacity of the pages that are or were the tail */
  litestl::util::Vector<litestl::util::RcBuffer<TessSlot>> slot_pages_;
  uint32_t rows_ = 0;
  uint64_t live_ = 0, dead_ = 0;
  uint64_t gen_ = 0, rebuilt_at_ = 0;
  TessStamps stamps_{};
  bool built_ = false;
  TessKeysHolder<C> keys_;
};

extern template class TessKeysHolder<double>;
extern template class TessKeysHolder<float>;
extern template class TessKeysHolder<geom::Lattice>;
extern template class TessCache<double>;
extern template class TessCache<float>;
extern template class TessCache<geom::Lattice>;

} // namespace ubertopo::topo
