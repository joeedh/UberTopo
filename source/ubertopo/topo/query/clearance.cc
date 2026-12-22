/* clearance() instantiations (clearance.h, clearance_impl.h). */

#include "ubertopo/topo/query/clearance_impl.h"

namespace ubertopo::topo {

const char *clearance_status_name(ClearanceStatus s)
{
  switch (s) {
    case ClearanceStatus::Apart: return "Apart";
    case ClearanceStatus::Meeting: return "Meeting";
    case ClearanceStatus::Contact: return "Contact";
    case ClearanceStatus::Inside: return "Inside";
    case ClearanceStatus::Beyond: return "Beyond";
    case ClearanceStatus::Under: return "Under";
    case ClearanceStatus::NotUnder: return "NotUnder";
    case ClearanceStatus::Straddles: return "Straddles";
    case ClearanceStatus::Refused: return "Refused";
  }
  return "?";
}

#define UT_CLEARANCE_INSTANCE(CA, CB)                                                                       \
  template Clearance clearance<CA, CB>(const SurfaceSet<CA> &, const Placement &, const SurfaceSet<CB> &, \
                                       const Placement &, const ClearanceOptions &, const FaceBvh<CA> *,  \
                                       const FaceBvh<CB> *);
UT_CLEARANCE_INSTANCE(double, double)
UT_CLEARANCE_INSTANCE(double, geom::Lattice)
UT_CLEARANCE_INSTANCE(geom::Lattice, double)
UT_CLEARANCE_INSTANCE(geom::Lattice, geom::Lattice)
UT_CLEARANCE_INSTANCE(float, float)
UT_CLEARANCE_INSTANCE(double, float)
UT_CLEARANCE_INSTANCE(float, double)
#undef UT_CLEARANCE_INSTANCE

} // namespace ubertopo::topo
