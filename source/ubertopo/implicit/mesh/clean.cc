/* The repair and the check of the pieces, in the right order. */

#include "ubertopo/implicit/mesh/clean.h"

#include <algorithm>
#include <utility>

namespace ubertopo::implicit {

static CleanFault meeting(const FaultPlace &place)
{
  return {CleanFault::Kind::Meeting, {place.at[0], place.at[1], place.at[2]}, place.count};
}

bool clean_mesh(TriangleMesh &mesh, double cell, Pieces &pieces, CleanReport &report, CleanFault &fault)
{
  RepairBudget budget;
  return clean_mesh(mesh, cell, pieces, report, fault, budget);
}

/** Marks the triangles of all faults, and those that share a vertex with one. */
static void mark_faults(const TriangleMesh &mesh, const util::Vector<uint8_t> &gone, util::Vector<uint8_t> &faulty)
{
  topo::TriangleTree tree;
  MeshFaults faults;
  find_faults(mesh, gone, tree, faults);
  util::Vector<uint8_t> at; /* by vertex */
  at.resize(mesh.vertices.size());
  std::fill(at.begin(), at.end(), uint8_t(0));
  const auto mark = [&](uint32_t t) {
    for (int i = 0; i < 3; i++) {
      at[mesh.corners[3 * size_t(t) + i]] = 1;
    }
  };
  for (const uint32_t t : faults.collapsed) {
    mark(t);
  }
  for (const BadPair &p : faults.pairs) {
    mark(p.first);
    mark(p.second);
  }
  for (size_t t = 0; t < size_t(faulty.size()); t++) {
    const uint32_t *corner = &mesh.corners[3 * t];
    faulty[t] = at[corner[0]] | at[corner[1]] | at[corner[2]];
  }
}

/** Takes the dropped pieces out of a mesh with a fault, after @p mark has set its marks. */
template <typename Mark>
static void keep_faulty(TriangleMesh &mesh, Pieces &pieces, const util::Vector<uint8_t> &gone,
                        util::Vector<uint8_t> &faulty, Mark mark)
{
  faulty.resize(mesh.triangle_count());
  std::fill(faulty.begin(), faulty.end(), uint8_t(0));
  mark();
  size_t kept = 0;
  for (size_t t = 0; t < size_t(faulty.size()); t++) {
    if (!gone[t]) {
      faulty[kept++] = faulty[t];
    }
  }
  faulty.resize(kept);
  remove_gone(gone, mesh, pieces);
}

bool clean_mesh(TriangleMesh &mesh, double cell, Pieces &pieces, CleanReport &report, CleanFault &fault,
                RepairBudget &budget, util::Vector<uint8_t> *faulty)
{
  util::Vector<uint8_t> gone;
  gone.resize(mesh.triangle_count());
  std::fill(gone.begin(), gone.end(), uint8_t(0));

  FaultPlace place;
  if (!repair_mesh(mesh, cell, pieces, gone, report.repair, place, budget)) {
    fault = meeting(place);
    if (faulty) {
      keep_faulty(mesh, pieces, gone, *faulty, [&] { mark_faults(mesh, gone, *faulty); });
    }
    return false;
  }
  report.widest = report.repair.widest;
  report.flat_or_inverted = report.repair.dropped + drop_flat_and_inverted(mesh, pieces, gone, report.widest);

  NestingFault nesting;
  if (!nest_pieces(mesh, cell, pieces, gone, report.nested_wrongly, report.widest, nesting)) {
    fault.kind = nesting.kind == NestingFault::Kind::SolidInSolid   ? CleanFault::Kind::SolidInSolid :
                 nesting.kind == NestingFault::Kind::HollowInHollow ? CleanFault::Kind::HollowInHollow :
                                                                      CleanFault::Kind::HollowInNothing;
    std::copy(nesting.at, nesting.at + 3, fault.at);
    fault.count = 1;
    if (faulty) {
      keep_faulty(mesh, pieces, gone, *faulty, [&] {
        for (size_t t = 0; t < size_t(faulty->size()); t++) {
          (*faulty)[t] = pieces.of_triangle[t] == nesting.piece;
        }
      });
    }
    return false;
  }
  remove_gone(gone, mesh, pieces);

  /* The repair only looks near its changes. So the finished mesh is searched as a whole, and a mistake there can't go
   * unnoticed. */
  gone.resize(mesh.triangle_count());
  std::fill(gone.begin(), gone.end(), uint8_t(0));
  topo::TriangleTree tree;
  MeshFaults faults;
  find_faults(mesh, gone, tree, faults);
  if (!faults.none()) {
    fault = meeting(first_place(mesh, faults, cell));
    if (faulty) {
      keep_faulty(mesh, pieces, gone, *faulty, [&] { mark_faults(mesh, gone, *faulty); });
    }
    return false;
  }
  return true;
}

namespace {

/** A mesh before its repair, whose vertices go step by step to their safe places. */
class Retreat {
public:
  Retreat(const TriangleMesh &mesh, const TriangleMesh &safe) : mesh_(mesh), safe_(safe)
  {
    steps_.resize(mesh.vertices.size());
    std::fill(steps_.begin(), steps_.end(), uint8_t(0));
  }

  const TriangleMesh &mesh() const
  {
    return mesh_;
  }

  /** Moves the vertices that are at most @p reach away from the box, if they aren't in their safe places yet: twice half
   * of the way, and then all of it. False if there are none. */
  bool move(const double (&lo)[3], const double (&hi)[3], double reach)
  {
    bool moved = false;
    for (size_t v = 0; v < size_t(mesh_.vertices.size()); v++) {
      GridPoint &at = mesh_.vertices[v];
      const GridPoint &to = safe_.vertices[v];
      bool near = at[0].raw != to[0].raw || at[1].raw != to[1].raw || at[2].raw != to[2].raw;
      for (int k = 0; k < 3; k++) {
        near = near && double(at[k].raw) >= lo[k] - reach && double(at[k].raw) <= hi[k] + reach;
      }
      if (!near) {
        continue;
      }
      const bool all = steps_[v]++ == 2;
      for (int k = 0; k < 3; k++) {
        at[k] = all ? to[k] : geom::Lattice(to[k].raw + (at[k].raw - to[k].raw) / 2);
      }
      moved = true;
    }
    return moved;
  }

private:
  TriangleMesh mesh_;
  const TriangleMesh &safe_;
  util::Vector<uint8_t> steps_; /* of each vertex */
};

} // namespace

bool clean_mesh(TriangleMesh &mesh, TriangleMesh &safe, double cell, Pieces &pieces, CleanReport &report,
                CleanFault &fault, util::Vector<uint8_t> *faulty)
{
  /* Each round repairs the whole mesh again, so there are only a few, and one budget for all. Without it a surface that
   * can't be repaired anyway took six times as long. The test models need 112 changes at most. */
  constexpr int kMostRounds = 5;
  constexpr double kReach = 2; /* in cells */
  const Pieces first_pieces = pieces;
  Retreat retreat(mesh, safe);
  RepairBudget budget = {300, 100};
  for (int round = 0;; round++) {
    const bool clean = clean_mesh(mesh, cell, pieces, report, fault, budget);
    /* flat_or_inverted has those that the repair dropped too. */
    if (clean && !report.flat_or_inverted && !report.nested_wrongly) {
      return true;
    }
    const auto &lo = clean ? report.widest.lo : fault.at;
    const auto &hi = clean ? report.widest.hi : fault.at;
    const bool moved = round < kMostRounds && !budget.used_up() && retreat.move(lo, hi, kReach * cell);
    mesh = retreat.mesh();
    pieces = first_pieces;
    report = {};
    fault = {};
    if (!moved) {
      break;
    }
  }
  mesh.vertices = std::move(safe.vertices);
  mesh.corners = std::move(safe.corners);
  RepairBudget last;
  return clean_mesh(mesh, cell, pieces, report, fault, last, faulty);
}

} // namespace ubertopo::implicit
