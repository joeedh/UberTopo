#pragma once

/* TessOverlay: a TessCache with private, per-face changes to its triangles,
 * and the in-face Lawson flips that make them (plan 2026-12-02-uv-generation
 * §4.3, P3, W10a).
 *
 * The overlay holds a const copy of a base cache (a copy is O(pages)), so the
 * cache's owner can update the base mid-solve without tearing the overlay's
 * reads. A face reads through to the base until it is written; writing
 * clones its triangles into the overlay's own storage. Only triangles are
 * ever written (flips keep the corners, the coedge map and the loops), so a
 * cloned face's other spans still point into the base's pages, which the copy
 * keeps alive. The overlay never writes the base: neither the copy it holds
 * nor the cache it was made from.
 *
 * Flips (flip()), on the faces given or every face:
 *  - only Ok faces (TessFaceStatus), and of those only planar ones
 *    (face_proj_axis < 0, or flat except for rounding: flat_enough.h): on a
 *    bent face a flip changes the surface, and the 3-D angle test can cycle
 *    (P3). Bent Ok faces are counted and left alone;
 *  - only interior edges of T(f): never a loop edge, never across faces
 *    (OI-UV-4);
 *  - the test, on 3-D vectors in double (to_double3, no atan2): edge p-q with
 *    opposite corners r and s fails when
 *      cot a + cot b < -eps (|cot a| + |cot b|),   eps = 2^-40,
 *    a and b the angles at r and s. A relative eps is needed because thin
 *    triangles have huge cotangents; P3's "< 0" is its limit. An angle of 0
 *    or pi (a cross product of zero length) is decided by the sign of its dot
 *    product;
 *  - a failing edge is flipped only if its quad p-s-q-r is strictly convex,
 *    tested exactly: orient2d of r, s, p and of r, s, q, in the face's
 *    tessellation axis (FaceTess::axis), are nonzero and opposite. The new
 *    triangles wind like the old ones;
 *  - order: every interior edge is queued, then edges are taken from the
 *    queue smallest key first, the key being the edge's two corners' ranks,
 *    (min, max). A corner's rank is its place in the face's corners sorted by
 *    their vertices' persistent IDs (ident/), ties by corner index (an Ok
 *    face visits a vertex once, so IDs don't tie). A flip queues the quad's
 *    four outer edges if they are interior and not already queued;
 *  - a face stops after flips_per_edge times its interior edges flips (the
 *    cap), keeping the valid triangulation it has, and is reported capped.
 *
 * Determinism: the queue is a set ordered by a key made of persistent IDs,
 * and the test reads the corners in rank order, so the sequence of flips, as
 * pairs of vertices, depends only on the face's points and IDs: not on its
 * corner order (the loop heads), its row, or the thread count. Faces run in
 * parallel over fixed chunks and are written in row order. The cot test uses only
 * IEEE arithmetic and sqrt, so the test gives identical results on every platform (P1).
 *
 * Flips change only the solver's operator. Everything that judges a result
 * (the guard rows, acceptance, metrics) reads T(f), the base (P3). */

#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/map.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/tess_cache.h"

namespace ubertopo::topo {

/** The flip test's relative tolerance (§4.3). */
inline constexpr double kFlipEps = 0x1p-40;

/** Whether edge p-q, with r and s the corners opposite it in its two
 * triangles, fails the Delaunay test (see the header comment). Symmetric in
 * p and q and in r and s, bit for bit. */
bool delaunay_fails(const litestl::math::double3 &p, const litestl::math::double3 &q,
                    const litestl::math::double3 &r, const litestl::math::double3 &s, double eps = kFlipEps);

struct FlipOptions {
  /** A face's flips are capped at this times its interior edges. UV passes
   * uv::defaults::kFlipsPerEdge (uv::default_flip_options()). */
  int32_t flips_per_edge = 64;
  double eps = kFlipEps;
};

enum class FlipCode : uint8_t {
  Ok,
  Stale, /* the overlay's base isn't current for the complex given: nothing was done */
};

/** One tested face that flipped, hit the cap or still has a failing edge. */
struct FaceFlips {
  uint32_t face = NONE;
  uint32_t interior_edges = 0;
  uint32_t flips = 0;
  uint32_t nondelaunay = 0; /* interior edges still failing the test afterwards */
  uint8_t capped = 0;
  uint8_t pad[3] = {0, 0, 0};
};
static_assert(sizeof(FaceFlips) == 20);

struct FlipReport {
  FlipCode code = FlipCode::Ok;
  uint32_t faces_ok = 0;        /* Ok faces among those given */
  uint32_t faces_projected = 0; /* of those, bent: never flipped (P3) */
  uint32_t faces_tested = 0;    /* planar Ok faces with an interior edge */
  uint32_t faces_flipped = 0;   /* faces whose triangles this call changed (each cloned) */
  uint32_t faces_capped = 0;    /* faces that reached the cap */
  uint32_t nondelaunay = 0;     /* interior edges of tested faces still failing the test */
  uint32_t max_face_flips = 0;  /* the most flips one face made */
  uint64_t flips = 0;
  uint64_t interior_edges = 0; /* over the tested faces */
  litestl::util::Vector<FaceFlips> faces; /* ascending face row */
};

template <geom::CoordType C> class TessOverlay {
public:
  using Point = geom::Point<C>;

  TessOverlay() = default;
  /** An overlay on a copy of @p base, with no face written. */
  explicit TessOverlay(const TessCache<C> &base) : base_(base) {}

  /** Starts again on a copy of @p base, dropping every clone. */
  void reset(const TessCache<C> &base);

  /** The base copy the overlay reads through to. */
  const TessCache<C> &base() const
  {
    return base_;
  }
  uint32_t rows() const
  {
    return base_.rows();
  }
  TessFaceStatus status(uint32_t f) const
  {
    return base_.status(f);
  }
  /** Face @p f's entry: the base's, with the overlay's triangles if the
   * face is cloned. */
  TessFace<C> face(uint32_t f) const;
  std::span<const geom::Triangle> triangles(uint32_t f) const;

  /** True if face @p f has been written (its triangles are the overlay's). */
  bool cloned(uint32_t f) const
  {
    return clone_.contains(f);
  }
  uint32_t cloned_count() const
  {
    return uint32_t(clone_.size());
  }
  /** The cloned faces, ascending. */
  void cloned_faces(litestl::util::Vector<uint32_t> &out) const;

  /** Face @p f's triangles for writing: cloned from the base on the first
   * write. Empty for a face without an entry. Valid until the next write()
   * or flip(). The triangle count can't change. */
  std::span<geom::Triangle> write(uint32_t f);

  /** Lawson flips on faces @p faces (any order, repeats allowed; empty: every
   * row), see the header comment. @p k must be the complex the base was
   * built from, unchanged since (TessCache::current); else nothing is done
   * and the report says Stale. Call it on one thread; it runs faces in
   * parallel itself. A face already cloned flips from its current
   * triangles. */
  FlipReport flip(const Complex<C> &k, std::span<const uint32_t> faces = {}, const FlipOptions &opt = {});

  /** The same base entries and the same clones, triangle for triangle. */
  bool same_as(const TessOverlay &o) const;

private:
  TessCache<C> base_;
  litestl::util::Map<uint32_t, uint32_t> clone_; /* face -> first triangle in tris_ */
  litestl::util::Vector<geom::Triangle> tris_;   /* every clone's triangles */
};

extern template class TessOverlay<double>;
extern template class TessOverlay<float>;
extern template class TessOverlay<geom::Lattice>;

} // namespace ubertopo::topo
