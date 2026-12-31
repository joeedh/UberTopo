/* The repair and the check of the pieces, in the right order. */

#include "ubertopo/implicit/mesh/clean.h"

#include <algorithm>

namespace ubertopo::implicit {

static CleanFault meeting(const FaultPlace &place)
{
  return {CleanFault::Kind::Meeting, {place.at[0], place.at[1], place.at[2]}, place.count};
}

bool clean_mesh(TriangleMesh &mesh, double cell, Pieces &pieces, CleanReport &report, CleanFault &fault)
{
  util::Vector<uint8_t> gone;
  gone.resize(mesh.triangle_count());
  std::fill(gone.begin(), gone.end(), uint8_t(0));

  FaultPlace place;
  if (!repair_mesh(mesh, cell, pieces, gone, report.repair, place)) {
    fault = meeting(place);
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
    return false;
  }
  return true;
}

} // namespace ubertopo::implicit
