#pragma once

/* Editor<C>: journaled, invertible editing of a Complex<C> (plan P3a,
 * docs/plans/2026-11-18-p3-editing.md; design 01 §7, 03 §6, 04 §6).
 *
 * Transactions. Every primitive runs in its own transaction; begin()/commit()
 * group primitives into one undo unit, and nested begin() is a savepoint.
 * Before the first write to a row in a savepoint the editor captures all of
 * that row's column bytes; rollback() restores them, reverses the allocator
 * events and shrinks the groups, so a failed primitive or a rolled-back
 * transaction leaves the complex with a bit-identical content hash.
 *
 * Primitives check their preconditions without writing, change topology
 * through the editor's write helpers only (never column.set directly),
 * propagate attributes (propagate.h), validate and record lineage. A
 * primitive that would leave an invalid complex rolls back and returns
 * EditCode::Invalid with the validator's report.
 *
 * Regions are derived (plan §2): build_regions() is their only writer, run
 * through rebuild_regions() (a barrier transaction). Edits that change faces
 * set regions_dirty.
 *
 * Undoing a barrier (rebuild_regions) restores a snapshot of the whole
 * complex: pointers to dynamic columns taken before it must be fetched again.
 *
 * Curves (plan P4a §5.2): intern_geom (intern_curve) adds definitions to the
 * complex's geometry store without journaling; set_edge_curve, split_edge_at,
 * set_face_surface and set_coedge_pcurve are journaled (plan P4b §5.1). The editor never renumbers the live store: undoing a barrier
 * restores the groups and keeps the store, and the journal roots every ref
 * it holds (JournalRoots), so collects (collect_geometry, and every barrier
 * after it commits) never free an entry undo or redo could bring back.
 *
 * Writes from outside the editor are allowed between transactions, but they
 * truncate the journal (undo can't cross them). A write from outside while a
 * transaction is open clears the journal when the outermost transaction
 * commits or rolls back: the editor records the version after each of its own
 * writes and compares before the next (plan 2026-11-29-delegated-undo §3.2).
 * A frozen complex is refused; thaw it first. Columns may not be added or
 * removed inside a transaction.
 *
 * Ids (journal.h): commit(&id), rebuild_regions(&id) and compact(&id) report
 * the id of the transaction they pushed, or 0 when they pushed none (an empty
 * or nested commit, a compact with nothing to drop, no journal). undo_expect
 * and redo_expect act only on the transaction a caller names. */

#include <cstdint>
#include <initializer_list>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "litestl/attr/write_guard.h"
#include "litestl/io/bytes.h"
#include "litestl/util/vector.h"
#include "ubertopo/curves/curve.h"
#include "ubertopo/curves/surface.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/geom_store.h"
#include "ubertopo/topo/edit/column_edit.h"
#include "ubertopo/topo/edit/edit_types.h"
#include "ubertopo/topo/edit/editor_bvh.h"
#include "ubertopo/topo/edit/editor_grid.h"
#include "ubertopo/topo/edit/editor_tess.h"
#include "ubertopo/topo/edit/editor_index.h"
#include "ubertopo/topo/edit/editor_region_hints.h"
#include "ubertopo/topo/edit/journal.h"
#include "ubertopo/topo/edit/propagate.h"

namespace ubertopo::topo {

namespace edit_detail {
template <geom::CoordType C> struct HalfPlanes;
}

enum class ValidateMode : uint8_t {
  Full,     /* validate(k, Global) after every primitive (the oracle) */
  Local,    /* validate_local on the elements each primitive touched */
  None,     /* no validation: the caller guarantees validity (tests, bulk tools) */
  OnCommit, /* validate_local once, on everything the outermost transaction
             * touched; intermediate states may be invalid (plan P3b §3.5) */
};

struct EditorOptions {
  ValidateMode validate = ValidateMode::Full;
  /** Redo re-executes without validating; with this set it compares the
   * result's content hash with the one stored at commit and fails with
   * JournalStale on a mismatch (plan P3b C11). Costs O(N) per commit. */
#ifdef NDEBUG
  bool verify_redo = false;
#else
  bool verify_redo = true;
#endif
  /** A flush that leaves the face BVH degraded() rebuilds it in full, and
   * counts it (face_bvh_quality_rebuilds()). Off: the caller calls
   * rebuild_face_bvh() when it chooses (plan 2026-11-26-bvh-stage-b §3.3). */
  bool bvh_rebuild_degraded = true;
};

/** A container for embed(): a face, a region (by index; needs current
 * regions), or none. */
struct EmbedTarget {
  enum class Kind : uint8_t { None, Face, Region };
  Kind kind = Kind::None;
  uint32_t index = NONE;
  static EmbedTarget face(FaceRef f)
  {
    return {Kind::Face, f.i};
  }
  static EmbedTarget region(RegionRef r)
  {
    return {Kind::Region, r.i};
  }
};

template <geom::CoordType C> class Editor {
public:
  using Point = geom::Point<C>;

  explicit Editor(Complex<C> &k,
                  Journal<C> *journal = nullptr,
                  const PropagationRules *rules = nullptr,
                  EditorOptions opt = {});
  ~Editor();
  Editor(const Editor &) = delete;
  Editor &operator=(const Editor &) = delete;

  Complex<C> &complex()
  {
    return k_;
  }
  /** The complex owner's write guard (litestl attr/write_guard.h), or null.
   * The editor opens it around each bounded write: every primitive (Prim),
   * begin, commit, rollback, undo, redo, barriers, interning and collects. An
   * open transaction alone doesn't open it, so a write between two drag
   * updates still finds it locked. */
  void set_write_guard(litestl::attr::WriteGuard *g)
  {
    guard_ = g;
  }
  litestl::attr::WriteGuard *write_guard() const
  {
    return guard_;
  }
  const EditReport &report() const
  {
    return rep_;
  }
  EditorOptions &options()
  {
    return opt_;
  }

  /* ---- transactions ---- */
  EditCode begin(std::string_view label = {});
  /** Commits the innermost transaction. @p id, if given, gets the id of the
   * journal transaction this pushed, or 0. */
  EditCode commit(uint64_t *id = nullptr);
  EditCode rollback();
  uint32_t depth() const
  {
    return uint32_t(sp_.size());
  }

  /* ---- journal (needs a journal and no open transaction) ---- */
  EditCode undo();
  EditCode redo();
  /** undo() and redo() of transaction @p id only: NotOnTop, with nothing
   * changed, unless it is the one they would act on. The other refusals
   * (NothingToUndo/Redo, OpenTransaction, JournalStale) come first. */
  EditCode undo_expect(uint64_t id);
  EditCode redo_expect(uint64_t id);
  /** The id of the transaction undo() would revert, or 0. */
  uint64_t top_id() const
  {
    return journal_ ? journal_->top_id() : 0;
  }
  /** Whether something wrote the complex outside the editor since the journal
   * last matched it: the next begin, undo, redo or collect will clear the
   * journal. Meaningful with no transaction open (an open one's own writes
   * move the version too). A depth-0 rollback over an outside write leaves it
   * true (plan 2026-11-29-delegated-undo §3.4). */
  bool journal_stale() const
  {
    return journal_ && k_.version() != journal_->expected_version_;
  }
  /** With no transaction open: accepts what was written outside the editor,
   * as begin() does. The journal, if it holds anything, is cleared. */
  void accept_outside_writes()
  {
    if (sp_.empty() && journal_stale()) {
      outside_writes_++;
      if (!journal_->done_.empty() || !journal_->undone_.empty()) {
        journal_->clear();
      }
      journal_->expected_version_ = k_.version();
    }
  }
  /** How often outside writes were accepted, here or by a begin at depth 0.
   * One that waits for that shows as journal_stale(), also after the commit
   * or rollback of a transaction it came into. */
  uint64_t outside_writes() const
  {
    return outside_writes_;
  }

  /* ---- primitives (P3a) ----
   * A primitive that stores a position refuses one that isn't finite or is
   * too large for the exact predicates (BadCoordinate), and stores 0 for a
   * coordinate too small for them (geom::to_input). */
  EditCode make_vertex(const Point &p, ident::PersistentId id, VertRef *out = nullptr);
  EditCode kill_vertex(VertRef v);
  /** A wire from @p a to @p b; @p id defaults to edge_id of the vertex IDs.
   * @p in embeds it on creation: a wire lying in a face must be made
   * embedded in it, or the validator reports WireCrossesFace. */
  EditCode make_edge(VertRef a,
                     VertRef b,
                     ident::PersistentId id = ident::kNoId,
                     EdgeRef *out = nullptr,
                     EmbedTarget in = {});
  EditCode kill_edge(EdgeRef e);
  /** Moves one vertex. A face at it without a projection axis has to stay flat (flat_enough.h), also in a complex
   * that allows projectable faces; set_positions, which `co` uses, can bend it there. */
  EditCode set_position(VertRef v, const Point &p);
  /** Moves many vertices as one primitive (editor_impl_positions.h). Writes every position, then checks each face at
   * any of them once, as make_face classifies a new face: a zero-length edge refuses with DegenerateLoop; a face that
   * is no longer exactly planar takes a projection axis if it is flat except for rounding (flat_enough.h) or the
   * complex allows projectable faces, and refuses with NonPlanarFace otherwise (report().off says how far it is from
   * flat); a projected face that became planar drops its axis.
   * Then the faces' radial cycles are re-sorted, as set_position does. All or nothing; the report names the first
   * face that failed, which exists before and after. BadArgument: no vertices, spans of different lengths, or a
   * vertex listed twice; DeadElement: a dead vertex; BadCoordinate: names the vertex. One journal op, so one undo step outside a transaction. */
  EditCode set_positions(std::span<const VertRef> verts, std::span<const Point> positions);
  /** Embeds an isolated vertex or a wire (EmbedTarget::Kind::None unembeds). */
  EditCode embed_vertex(VertRef v, EmbedTarget t);
  EditCode embed_edge(EdgeRef e, EmbedTarget t);
  EditCode split_edge(EdgeRef e, const Point &p, VertRef *v_out = nullptr, EdgeRef *e_out = nullptr);
  EditCode join_edge(VertRef v, EdgeRef *survivor = nullptr);
  /** A face over existing edges: @p verts holds the loops back to back. */
  EditCode make_face(std::span<const VertRef> verts,
                     std::span<const uint32_t> loop_sizes,
                     ident::PersistentId id,
                     uint8_t flags = 0,
                     ident::PersistentId front_hint = ident::kNoId,
                     ident::PersistentId back_hint = ident::kNoId,
                     FaceRef *out = nullptr);
  EditCode kill_face(FaceRef f);
  /** Splits @p f by a chord from @p a to @p b (vertices of its outer loop).
   * The child containing the chord coedge a -> b keeps f's slot. */
  EditCode split_face(FaceRef f, VertRef a, VertRef b, FaceRef *other = nullptr, EdgeRef *chord = nullptr);
  /** Joins the two faces on either side of @p e and removes e. */
  EditCode join_faces(EdgeRef e, FaceRef *survivor = nullptr);
  EditCode flip_face(FaceRef f);
  /* ---- primitives (P3b W6) ---- */
  /** Turns a chain of wires embedded in @p f (edges in path order) into face
   * topology: a path between two outer-loop vertices splits f (as
   * split_face: the child holding the chain coedges a -> b keeps f's slot);
   * a closed cycle becomes a hole of f filled by a new face, *other. */
  EditCode imprint(FaceRef f, std::span<const EdgeRef> chain, FaceRef *other = nullptr);
  /** Inverts imprint from one edge of the chain between two faces: the
   * faces merge and the chain becomes wires embedded in the survivor. */
  EditCode unimprint(EdgeRef e, FaceRef *survivor = nullptr);
  /** A closed chain of wires embedded in @p f becomes a hole (an opening). */
  EditCode add_hole(FaceRef f, std::span<const EdgeRef> chain);
  /** A hole of @p f is filled; its edges and vertices become inclusions. */
  EditCode remove_hole(FaceRef f, LoopRef hole);
  /* ---- primitives (plan connect-loops) ---- */
  /** Splits @p f along chords that run through its holes. @p path is a
   * vertex of the outer loop, where the cut enters and leaves each hole it
   * meets (two vertices of that hole), and another vertex of the outer loop.
   * The child holding the chord coedges in the path's direction keeps f's
   * slot. */
  EditCode connect_loops(FaceRef f,
                         std::span<const VertRef> path,
                         FaceRef *other = nullptr,
                         EdgeRef *first_chord = nullptr);
  /** Inverts connect_loops from any of its chords: joins two faces that
   * share two or more separate edges, and removes those edges. */
  EditCode disconnect_loops(EdgeRef e, FaceRef *survivor = nullptr);
  /* ---- primitives (P3b W7) ---- */
  /** Merges each pair of coincident vertices into the one with the smaller
   * ID and fuses the parallel edges that result (smaller edge ID survives;
   * radial cycles re-sorted). One call may go from an invalid state
   * (coincident distinct vertices) to a valid one (plan P3b C3). */
  EditCode weld(std::span<const std::pair<VertRef, VertRef>> pairs);
  EditCode set_side_hint(FaceRef f, uint32_t side, ident::PersistentId hint);
  /** Writes one non-Topo attribute value (raw bytes of column @p column). A
   * custom column that holds no pool refs is treated as by set_attr_bulk: not
   * validated, and not marked for the caches, since none of them reads it. */
  EditCode set_attr(Grp g, uint32_t row, uint32_t column, std::span<const uint8_t> bytes);
  /** Writes dynamic column @p column of group @p g on many rows at once
   * (plan 2026-12-02-uv-generation P5, W17): row rows[i] gets bytes
   * [i * elem, (i + 1) * elem) of @p bytes; a later duplicate row wins. One
   * primitive, so one journal op and, outside a transaction, one undo step.
   * Refused (BadArgument, nothing written) for the Global group, a builtin
   * column (any of the group's builtin slots), a Topo column, a column that
   * holds pool refs, or bytes.size() != rows.size() * elem; DeadElement for
   * a dead row. The rows are captured for rollback and undo but not marked
   * for the index, the grid or EditTess, and the write isn't validated: a
   * dynamic attribute column is read by none of them, so the editor's caches
   * stay as they are (P5's "re-stamp instead of throwing away"). */
  EditCode set_attr_bulk(Grp g, uint32_t column, std::span<const uint32_t> rows, std::span<const uint8_t> bytes);
  /** Barrier: build_regions(), then validation; rolls back on failure.
   * @p id as in commit(). */
  EditCode rebuild_regions(uint64_t *id = nullptr);
  /** Barrier: drops every tombstone (compact.h); outside transactions only.
   * Indices of every domain may change; Ok without a journal entry if there
   * is nothing to drop. @p id as in commit(). */
  EditCode compact(uint64_t *id = nullptr);

  /* ---- curves (P4a W6; editor_impl_curves.h) ---- */
  /** Interns @p def, a definition of @p kind (T is the kind's value type),
   * into the complex's store. It is re-validated by its kind's write/read
   * round trip (read re-runs the kind's checks and refuses non-canonical or
   * non-finite definitions), its inner refs must be live and of kinds the
   * holder accepts, and its evaluator must build. Not journaled and not a
   * write: version() is unchanged, and an entry nothing references never
   * changes a hash. Refused on a frozen complex. A surface kind's evaluator
   * is its SurfaceEval (plan P4b §5.1). */
  template <typename T>
  EditCode intern_geom(const curves::KindOps &kind, const T &def, litestl::attr::PoolRef *out);
  /** intern_geom under its P4a name. */
  template <typename T>
  EditCode intern_curve(const curves::KindOps &kind, const T &def, litestl::attr::PoolRef *out)
  {
    return intern_geom(kind, def, out);
  }
  /** Sets the carrier of @p e: vertex vs[0] at carrier(t0), vs[1] at
   * carrier(t1) (plan P4a §5.1). @p ref NONE makes e straight, with range
   * (0, 0). Checks the kind and the range here; the endpoint rule is the
   * validator's (CurveEndpoint). */
  EditCode set_edge_curve(EdgeRef e, litestl::attr::PoolRef ref, double t0, double t1);
  /** Splits a curved edge at carrier parameter @p t, strictly inside its
   * range: the new vertex at round_C(carrier(t)), the two halves sharing
   * the carrier with ranges (t0, t) and (t, t1). IDs and slots as in
   * split_edge; the chord skeleton changes, so incident planar faces must
   * stay planar (NonPlanarFace) and regions become dirty. */
  EditCode split_edge_at(EdgeRef e, double t, VertRef *v_out = nullptr, EdgeRef *e_out = nullptr);
  /* ---- surfaces (P4b W5; editor_impl_curves.h) ---- */
  /** Sets the surface of @p f, its Reversed flag, and the pcurves of all of
   * its coedges in one step, so every validation mode sees a whole surfaced
   * face: each listed coedge (of f, once) gets its pcurve, every other coedge
   * of f gets NONE. @p ref NONE clears the surface, the pcurves and Reversed;
   * it then takes reversed false and no pcurves. Refs must be NONE or live;
   * the kind, range and fit rules are the validator's (plan P4b §4.2). */
  EditCode set_face_surface(FaceRef f,
                            litestl::attr::PoolRef ref,
                            bool reversed,
                            std::span<const std::pair<CoedgeRef, litestl::attr::PoolRef>> pcurves = {});
  /** Sets one coedge's pcurve (NONE or live; rules as set_face_surface). */
  EditCode set_coedge_pcurve(CoedgeRef c, litestl::attr::PoolRef ref);
  /** Sets an edge's own tolerance (plan P4c D3): finite, >= 0, at most
   * .g.max_edge_tol. */
  EditCode set_edge_tol(EdgeRef e, double tol);
  /** Frees the store entries that neither the complex, the journal nor
   * @p extra reach. Outside transactions only; a journal invalidated by an
   * outside write is dropped first. */
  EditCode collect_geometry(std::span<litestl::attr::RefRoot *const> extra = {});

  /** Adds, removes and renames dynamic columns as one barrier transaction
   * (column_edit.h): a column changed from outside the editor is an outside
   * write and clears the journal. All or nothing: check_columns runs first.
   * Undo restores the snapshot, schema stamps included. Redo makes the edits
   * again and restores the exact schema stamps they produced, so the stamps
   * later transactions recorded still match. Neither rebuilds the
   * triangles, the grid or the BVH, which read no dynamic column. An Add whose
   * column exists as asked is left out, and with no edit left the answer is Ok
   * with no transaction (*id 0). OpenTransaction inside a transaction. */
  EditCode edit_columns(std::span<const ColumnEdit> edits, uint64_t *id = nullptr);
  /** Whether edit_columns takes @p edits now, open transactions and a frozen
   * complex aside: Ok, or BadArgument with the reason in @p why. */
  EditCode check_columns(std::span<const ColumnEdit> edits, const char **why = nullptr) const;
  /** edit_columns with one Add. @p def holds type.value_size bytes. */
  EditCode add_column(Grp g,
                      std::string_view name,
                      const litestl::attr::ColumnType &type,
                      std::span<const uint8_t> def,
                      litestl::attr::ColumnFlags flags = {},
                      uint64_t *id = nullptr);
  template <typename Col>
  EditCode ensure_column(Grp g,
                         std::string_view name,
                         const typename Col::value_type &def = {},
                         litestl::attr::ColumnFlags flags = {},
                         uint64_t *id = nullptr)
  {
    return add_column(g,
                      name,
                      Col::static_type(),
                      std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(&def), sizeof(def)),
                      flags,
                      id);
  }

  /** The live rows of group @p g (Verts, Edges or Faces) holding persistent
   * ID @p id: their count, and the row when there is exactly one (plan
   * 2026-11-30-datapath-undo §3.3.1). kNoId, and any other group, give count
   * 0: an element without an ID has no key. A const query, so a datapath
   * getter can use it through a held complex's const editor; it brings the
   * index up to date first, rebuilding it once after an outside write. */
  IdLookup find_id(Grp g, ident::PersistentId id) const;
  /** Test hook: full builds of the index so far. */
  uint32_t index_builds() const
  {
    return idx_.builds();
  }

  /** Test hook: the maintained index equals one rebuilt from scratch. */
  bool index_consistent() const
  {
    EditIndex<C> fresh;
    fresh.flush(k_);
    idx_.flush(k_);
    return !idx_.valid() || idx_.same_as(fresh);
  }
  /** The face BVH of the complex (plan 2026-11-26-bvh-stage-b W11b): built
   * on first use, then kept by updates of the faces each edit touched. A
   * write from outside the editor since its last operation invalidates it
   * first. Returns a copy, which shares its buffers: it stays the tree of
   * this moment whatever the editor does next, so a FaceQuery may hold it
   * (together with a copy of the complex, if the complex will change). */
  FaceBvh<C> face_bvh()
  {
    adopt_outside_writes();
    bvh_.flush(k_, tess_, opt_.bvh_rebuild_degraded);
    return bvh_.bvh();
  }
  /** Builds the face BVH in full now. */
  void rebuild_face_bvh()
  {
    adopt_outside_writes();
    bvh_.build(k_, tess_);
  }
  /** Moves whenever a flush or build changes the face BVH's bounds
   * (EditBvh::bounds_version): coredcc's per-tree "bounds changed" signal.
   * Read it after face_bvh(). */
  uint64_t face_bvh_bounds_version() const
  {
    return bvh_.bounds_version();
  }
  /** Test hook: what the face BVH's last flush did to its treelets. */
  const BvhUpdate &face_bvh_last_update() const
  {
    return bvh_.last_update();
  }
  /** The editor's TessCache (EditTess, plan 2026-12-02-uv-generation W1c):
   * T(f) of every live face, built on first use and then kept by the faces
   * each edit touched. The editor is its only updater; the face BVH, the
   * face grid, filtered validation and dcc's Spatial read it. Outside a
   * transaction, a write from outside the editor since its last operation
   * invalidates it first (like face_bvh()); inside one, the marks are
   * trusted, as validation trusts them. Call on the editor's thread. The
   * reference is valid until the next edit: copy it (O(pages)) to keep it,
   * or to read it on another thread. A reader learns what changed by
   * keeping the generation it last read (TessCache::changed_since). */
  const TessCache<C> &tess()
  {
    if (sp_.empty()) {
      adopt_outside_writes();
    }
    return tess_.flush(k_);
  }
  /** Full builds of the editor's TessCache, and the stale ones among them
   * (EditTess). */
  uint32_t tess_builds() const
  {
    return tess_.builds();
  }
  /** Test hook: what the TessCache's last flush did. */
  const TessUpdate &tess_last_update() const
  {
    return tess_.last_update();
  }
  /** Full builds of the face BVH so far, and the quality rebuilds among them. */
  uint32_t face_bvh_builds() const
  {
    return bvh_.builds();
  }
  uint32_t face_bvh_quality_rebuilds() const
  {
    return bvh_.quality_rebuilds();
  }
  /** Test hook: full builds of the TessCache (which the face BVH reads)
   * found stale with nothing marked (EditTess). */
  uint32_t face_bvh_stale_rebuilds() const
  {
    return tess_.stale_rebuilds();
  }
  /** Test hook: the TessCache's marks waiting for a flush (the face BVH
   * keeps none of its own). */
  size_t face_bvh_marks() const
  {
    return tess_.marks();
  }
  /** Test hook: the faces the face BVH's last flush found changed. */
  uint32_t face_bvh_last_faces() const
  {
    return bvh_.last_faces();
  }
  /** Test hook: the kept face BVH equals a fresh build (EditBvh::same_as_fresh). */
  bool face_bvh_consistent()
  {
    adopt_outside_writes();
    bvh_.flush(k_, tess_, opt_.bvh_rebuild_degraded);
    return bvh_.same_as_fresh(k_);
  }
  /** Test hook: the kept TessCache has the entries of a fresh build
   * (TessCache::same_entries) and is current. */
  bool tess_consistent()
  {
    adopt_outside_writes();
    const TessCache<C> &tc = tess_.flush(k_);
    TessCache<C> fresh;
    fresh.build(k_);
    return tc.current(k_) && tc.same_entries(fresh);
  }
  /** Test hook: the kept face-box grid equals one rebuilt from scratch. */
  bool grid_consistent() const
  {
    grid_.flush(k_, tess_);
    return grid_.same_as_fresh(k_);
  }
  /** Test hook: the cached winning hints of regions, if current, equal fresh
   * ones. Leaves the cache current. */
  bool region_hints_consistent() const
  {
    return region_hints_.consistent(k_);
  }
  /** The edge joining @p a and @p b, if any. */
  EdgeRef find_edge(VertRef a, VertRef b) const;

private:
  struct Savepoint {
    uint32_t rows, bytes, alloc, ops, lineage, epoch;
    uint32_t size[kGroupCount];
    bool regions_dirty;
  };

  /* RAII scope of one public primitive: a savepoint, failure reporting,
   * validation and op recording (editor.cc). */
  struct Prim {
    Editor &ed;
    litestl::attr::WriteScope scope; /* first in, last out: covers the rollback in ~Prim */
    OpRecord<C> op;
    EditCode code = EditCode::Ok;
    bool outer = false, done = false;
    bool no_validate = false; /* set_attr_bulk: an attribute-only write */
    Prim(Editor &e, OpKind kind);
    ~Prim();
    EditCode fail(EditCode c, ident::ElemKind kind = ident::ElemKind::Vertex, uint32_t index = NONE, const char *detail = nullptr);
    EditCode finish();
  };

  /* ---- transaction internals (editor.cc) ---- */
  EditCode begin_internal(std::string_view label);
  EditCode commit_internal(bool from_redo, uint64_t *id = nullptr);
  /** undo and redo; @p expect 0 takes the top, whatever its id. */
  EditCode undo_internal(uint64_t expect);
  EditCode redo_internal(uint64_t expect);
  /** Txn::bytes: the transaction's containers, the pool entries it roots
   * (inner refs included), and a barrier snapshot at its unshared size. */
  uint64_t txn_bytes_of(Txn<C> &t) const;
  void restore(TxnLog &log, uint32_t rows_mark, uint32_t alloc_mark, const uint32_t *sizes, bool regions_dirty);
  void rebuild_captured();
  EditCode apply_op(const OpRecord<C> &op);
  /* ---- P3b W6 cores (editor_impl_imprint.h); they set rep_ and return a
   * code, and the calling primitive fails with it ---- */
  EditCode fail_report(EditCode c, ident::ElemKind kind, uint32_t index, const char *detail = nullptr);
  EditCode read_chain(FaceRef f,
                      std::span<const EdgeRef> chain,
                      litestl::util::Vector<uint32_t, 32> &vs,
                      bool &closed);
  /** A piece of a cut: its vertices, and its edges (none: a chord). */
  struct CutPiece {
    std::span<const uint32_t> e, v;
  };
  /** A hole between two pieces: the coedges that start where the cut enters
   * it and where it leaves it. */
  struct CutHole {
    CoedgeRef in, out;
  };
  EditCode split_core(FaceRef f,
                      std::span<const CutPiece> pieces,
                      std::span<const CutHole> cut_holes,
                      bool make_chord,
                      std::string_view tag,
                      FaceRef *other,
                      EdgeRef *chord);
  EditCode island_core(FaceRef f,
                       std::span<const uint32_t> chain_e,
                       std::span<const uint32_t> chain_v,
                       bool make_face,
                       FaceRef *island);
  void drop_hole(FaceRef f, LoopRef hole);
  /** rebuild_regions() / compact(): a snapshot transaction of its own. */
  /** @p replay: the recorded op, for a barrier with arguments (EditColumns). */
  EditCode run_barrier(OpKind kind, uint64_t *id = nullptr, const OpRecord<C> *replay = nullptr);
  EditCode apply_edit_columns(OpRecord<C> &op);
  /** k_ = snapshot, keeping the live geometry store (plan P4a §5.2). */
  void restore_snapshot(Complex<C> &&snapshot);
  /** The collect behind collect_geometry and barriers. */
  bool collect_internal(std::span<litestl::attr::RefRoot *const> extra, const char **err);
  /** split_edge's body after its checks: @p frac is the propagation
   * fraction from vs[0]; @p t non-null for a curved split at *t. */
  EditCode split_impl(Prim &pr, EdgeRef e, const Point &p, double frac, const double *tc, VertRef *v_out, EdgeRef *e_out);
  EditCode validate_now(const litestl::util::Vector<uint32_t> *touched);
  /* the faces the edits of plan P4b §5.2 refuse (SurfacedFace) */
  bool surfaced(FaceRef f) const
  {
    return !k_.faces.template get<".f.surface">()[f.i].none();
  }
  bool edge_surfaced(EdgeRef e) const;
  bool vert_surfaced(VertRef v) const;
  /** Validation also covers @p v's edges and the faces around it: for a
   * change there that writes no column of v (a lower edge tolerance). */
  void recheck_vert(VertRef v);
  void touched_filter(ValidateFilter &flt, const litestl::util::Vector<uint32_t> *touched) const;

  /* ---- write helpers: capture first, then write (editor.cc) ---- */
  /** Before a write: a version other than the one after the editor's last
   * write means something else wrote since. */
  void before_write()
  {
    if (k_.version() != own_version_) {
      foreign_ = true;
      invalidate_caches(); /* they marked no row for it, and the next sync would hide it */
    }
  }
  /** After a write: the version is the editor's own. */
  void after_write()
  {
    own_version_ = k_.version();
  }
  void touch(Grp g, uint32_t row);
  /** touch() without the index, grid and EditTess marks or the touched
   * lists: the row capture alone (set_attr_bulk's dynamic columns). */
  void capture(Grp g, uint32_t row);
  uint32_t alloc(Grp g);
  void free(Grp g, uint32_t i);
  template <litestl::util::StrLiteral N, typename D, typename V> void put(D &d, Grp g, uint32_t row, const V &v)
  {
    touch(g, row);
    d.template get<N>().set(row, v);
    after_write();
  }
  template <litestl::util::StrLiteral N, typename V> void setV(VertRef v, const V &x)
  {
    put<N>(k_.verts, Grp::Verts, v.i, x);
  }
  template <litestl::util::StrLiteral N, typename V> void setE(EdgeRef e, const V &x)
  {
    put<N>(k_.edges, Grp::Edges, e.i, x);
  }
  template <litestl::util::StrLiteral N, typename V> void setC(CoedgeRef c, const V &x)
  {
    put<N>(k_.coedges, Grp::Coedges, c.i, x);
  }
  template <litestl::util::StrLiteral N, typename V> void setL(LoopRef l, const V &x)
  {
    put<N>(k_.loops, Grp::Loops, l.i, x);
  }
  template <litestl::util::StrLiteral N, typename V> void setF(FaceRef f, const V &x)
  {
    put<N>(k_.faces, Grp::Faces, f.i, x);
  }
  template <litestl::util::StrLiteral N, typename V> void setS(uint32_t side_row, const V &x)
  {
    put<N>(k_.faces.sides(), Grp::Sides, side_row, x);
  }
  void set_disk(EdgeRef e, uint32_t entry, uint32_t packed);
  void set_dirty();
  /* .f.region for the occupancy vote (editor_impl_occupancy.h) */
  void copy_side_regions(FaceRef from, FaceRef to);
  void join_side_regions(FaceRef survivor, FaceRef absorbed);
  void swap_side_regions(FaceRef f);

  /* ---- propagation (editor.cc) ---- */
  bool propagate(Grp g, PropEvent ev, const MixBuild &mb);

  /* ---- cycles (cycles.cc) ---- */
  void disk_insert(EdgeRef e, uint32_t slot);
  void disk_remove(EdgeRef e, uint32_t slot);
  void disk_replace(EdgeRef old_e, uint32_t old_slot, EdgeRef new_e, uint32_t new_slot);
  /** Re-sorts the radial cycle of @p e from its current members plus @p extra.
   * @p hp, if given, is a half-plane cache shared across calls: valid while
   * no position, loop or carrier changes, and needed by callers that re-sort
   * many edges of one face, since a projected face's cache entry costs its
   * T(f). */
  EditCode resort_radial(EdgeRef e,
                         std::span<const uint32_t> extra = {},
                         edit_detail::HalfPlanes<C> *hp = nullptr,
                         bool only_changes = false);
  void radial_remove(CoedgeRef c);
  void refresh_ec(EdgeRef e);
  void link_radial(EdgeRef e, std::span<const uint32_t> order);
  /* @p only_changes: a cycle whose order stays isn't written, so the faces
   * across f's edges aren't marked for validation. Only for a caller that has
   * marked every face whose geometry changed (set_position: the vertex) */
  EditCode resort_face_edges(FaceRef f, bool only_changes = false);
  /** After a change to @p f's corners or loops: a projected face that is now
   * planar loses its axis (C5). With double coordinates the face must also be
   * flat enough (flat_enough.h) in a complex that doesn't allow bent faces, and
   * one that had no axis gets one if it isn't exactly planar any more
   * (@p may_bend: that can have happened). On a failure the report is set. */
  EditCode fix_projection(FaceRef f, bool may_bend = true);
  /** fix_projection for @p faces (one may be none), then the cycles of their
   * edges: sorted again if one of them has an axis or had one
   * (@p was_projected), else only .e.c by the face IDs. */
  EditCode settle_faces(std::initializer_list<FaceRef> faces, bool was_projected, bool may_bend = true);
  /** The faces' flags let them be one face. With double coordinates the axis
   * of a face that is flat except for rounding doesn't count. */
  bool join_flags_match(FaceRef a, FaceRef b);
  /** The faces, whose flags match, lie in one plane, within the tolerance of
   * flat_enough.h; or they are bent, so their axis is all they need share. */
  bool join_coplanar(FaceRef a, FaceRef b);

  /* ---- queries (editor.cc) ---- */
  bool id_used(Grp g, ident::PersistentId id);
  bool live(Grp g, uint32_t i) const;
  void inclusions(FaceRef f, litestl::util::Vector<uint32_t, 16> &out) const; /* (index << 1) | is_edge */
  bool hint_in_use(ident::PersistentId h) const;
  bool hint_carried(ident::PersistentId h, uint32_t skip_side_a, uint32_t skip_side_b) const;
  uint32_t edge_slot(EdgeRef e, VertRef v) const;
  litestl::util::Vector<CoedgeRef, 8> radial_members(EdgeRef e) const;

  /* ---- primitive bodies ---- */
  EditCode embed_impl(bool is_edge, uint32_t index, EmbedTarget t);

  Complex<C> &k_;
  litestl::attr::WriteGuard *guard_ = nullptr;
  Journal<C> *journal_;
  const PropagationRules *rules_;
  EditorOptions opt_;
  EditReport rep_;

  /* current transaction */
  TxnLog log_;
  std::vector<OpRecord<C>> ops_;
  std::vector<Lineage> lineage_;
  std::string label_;
  std::vector<Savepoint> sp_;
  std::unique_ptr<Complex<C>> barrier_snapshot_;
  OpKind barrier_kind_ = OpKind::Compact; /* the barrier barrier_snapshot_ belongs to */
  /** rebuild_regions' validation in Local and OnCommit modes (plan
   * 2026-11-22 §2.1, §8): the combinatorial checks that read regions
   * (validate_regions), then the embedding layer on the elements with
   * region containers. */
  ValidationReport validate_region_barrier();
  uint64_t start_schema_[kGroupCount] = {};
  std::unordered_map<uint64_t, uint32_t> captured_; /* (g << 32 | row) -> epoch */
  uint32_t epoch_ = 0;
  bool in_prim_ = false;
  bool redoing_ = false;
  /* the id and bytes of the transaction redo re-executes */
  uint64_t redo_id_ = 0;
  uint64_t redo_bytes_ = 0;
  /* the version after the editor's last write in the open transaction, and
   * whether something else wrote while it was open (before_write) */
  uint64_t own_version_ = 0;
  bool foreign_ = false;
  uint64_t outside_writes_ = 0; /* outside_writes() */
  /* rows written or allocated by the current outer primitive (Local), and
   * by the whole outermost transaction (OnCommit; rows freed and re-used
   * stay in it) */
  litestl::util::Vector<uint32_t> touched_[kGroupCount];
  litestl::util::Vector<uint32_t> txn_touched_[kGroupCount];
  /* T(f) of every live face (editor_tess.h): the one cache the grid, the
   * face BVH, filtered validation and dcc read, flushed before them */
  mutable EditTess<C> tess_;
  /* the face-box grid (editor_grid.h), kept like the index */
  mutable EditGrid<C> grid_;
  /* the face BVH (editor_bvh.h), kept like the grid */
  EditBvh<C> bvh_;
  /* regions' winning hints (editor_region_hints.h), validated by column
   * versions: nothing marks or invalidates it */
  mutable EditRegionHints<C> region_hints_;
  /** The index as an IdOracle for validate_local. */
  struct IndexIds final : IdOracle {
    const EditIndex<C> *idx = nullptr;
    uint32_t count(ident::ElemKind kind, ident::PersistentId id) const override
    {
      const uint32_t slot = kind == ident::ElemKind::Vertex ? 0 : kind == ident::ElemKind::Edge ? 1 : 2;
      return idx->id_count(slot, id);
    }
  };

  /* derived indices (editor_index.h). Each stamp is the complex version its
   * caches were last consistent with, apart from rows marked dirty: idx_stamp_
   * is the index's, geom_stamp_ that of tess_, grid_ and bvh_. The index has
   * its own because find_id rebuilds it alone. */
  mutable EditIndex<C> idx_;
  mutable uint64_t idx_stamp_ = 0;
  uint64_t geom_stamp_ = 0;
  /** Marks all four consistent with the current version (after any editor
   * operation; plan P3b C10). */
  void sync_index_stamp()
  {
    idx_stamp_ = geom_stamp_ = k_.version();
  }
  /** check_index_stamp, then the stamp moves to the current version: what
   * an outside write made stale is invalidated, so it rebuilds from this
   * state. Without the sync, the next transaction's check would invalidate
   * again what was just rebuilt. */
  void adopt_outside_writes()
  {
    check_index_stamp();
    sync_index_stamp();
  }
  /** Invalidates what something written outside the editor made stale. */
  void check_index_stamp()
  {
    if (k_.version() != idx_stamp_) {
      idx_.invalidate();
    }
    if (k_.version() != geom_stamp_) {
      tess_.invalidate();
      grid_.invalidate();
      bvh_.invalidate();
    }
  }
  void invalidate_caches()
  {
    idx_.invalidate();
    tess_.invalidate();
    grid_.invalidate();
    bvh_.invalidate();
  }
};

template <geom::CoordType C>
template <typename T>
EditCode Editor<C>::intern_geom(const curves::KindOps &kind, const T &def, litestl::attr::PoolRef *out)
{
  litestl::attr::WriteScope write_scope(guard_);
  namespace attr = litestl::attr;
  rep_ = EditReport{};
  auto fail = [&](EditCode c, const char *d) {
    rep_.code = c;
    rep_.detail = d;
    return c;
  };
  if (k_.frozen()) {
    return fail(EditCode::Frozen, nullptr);
  }
  using P = attr::InternPool<T>;
  const uint32_t pool = curves::pool_id(kind);
  if (pool == 0 || pool > k_.geom.pool_count() || k_.geom.pool_any(pool).class_tag() != P::static_tag()) {
    return fail(EditCode::BadArgument, "the definition's type is not the kind's");
  }
  bool inner_ok = true;
  attr::PoolTraits<T>::for_each_ref(def, [&](attr::PoolRef r) {
    attr::RefSite site;
    site.kind = attr::RefSite::Inner;
    site.a = pool;
    if (!attr::well_formed(r) || (!r.none() && (!k_.geom.live(r) || !accept_geom_ref(k_.geom, site, r)))) {
      inner_ok = false;
    }
  });
  if (!inner_ok) {
    return fail(EditCode::BadArgument, "an inner ref is dead or of a kind the holder refuses");
  }
  litestl::io::ByteWriter w;
  def.write(w);
  litestl::io::ByteReader r(w.data(), w.size());
  T v;
  if (!T::read(r, v, attr::PoolReadLimits{})) { /* every kind's read re-runs make: canonical and valid */
    return fail(EditCode::BadArgument, "the definition is not canonical or not valid");
  }
  const attr::PoolRef ref = k_.geom.template intern<P>(pool, std::move(v));
  const bool builds = kind.as_surface()                    ? bool(curves::surface(k_.geom, ref))
                      : curves::curve_dim(k_.geom, ref) == 3 ? bool(curves::curve3(k_.geom, ref))
                                                             : bool(curves::curve2(k_.geom, ref));
  if (!builds) {
    /* the entry stays until the next collect; nothing references it */
    return fail(EditCode::BadArgument, "the definition's evaluator does not build");
  }
  if (out) {
    *out = ref;
  }
  return EditCode::Ok;
}

extern template class Editor<double>;
extern template class Editor<float>;
extern template class Editor<geom::Lattice>;

} // namespace ubertopo::topo
