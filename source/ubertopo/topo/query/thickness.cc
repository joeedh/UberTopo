/* thickness() and thickness_at() instantiations (thickness.h,
 * thickness_impl.h). */

#include "ubertopo/topo/query/thickness_impl.h"

namespace ubertopo::topo {

const char *thickness_status_name(ThicknessStatus s)
{
  switch (s) {
    case ThicknessStatus::Ok: return "Ok";
    case ThicknessStatus::Refused: return "Refused";
    case ThicknessStatus::NotSolid: return "NotSolid";
    case ThicknessStatus::NotSimilar: return "NotSimilar";
    case ThicknessStatus::BadFaces: return "BadFaces";
    case ThicknessStatus::BadPoint: return "BadPoint";
  }
  return "?";
}

#define UT_THICKNESS_INSTANCE(C)                                                                                  \
  template Thickness thickness<C>(const SurfaceSet<C> &, const Placement &, const ThicknessOptions &,            \
                                  const FaceBvh<C> *);                                                           \
  template ThicknessAt thickness_at<C>(const SurfaceSet<C> &, const Placement &, const litestl::math::double3 &, \
                                       uint32_t, const ThicknessOptions &, const FaceBvh<C> *);
UT_THICKNESS_INSTANCE(double)
UT_THICKNESS_INSTANCE(float)
UT_THICKNESS_INSTANCE(geom::Lattice)
#undef UT_THICKNESS_INSTANCE

} // namespace ubertopo::topo
