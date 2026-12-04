/* Triangle classes and the policy table (classes.h). */

#include "ubertopo/uv/param/classes.h"

#include "litestl/util/task.h"

namespace ubertopo::uv {

namespace util = litestl::util;
namespace task = litestl::task;

const char *tri_class_name(TriClass c)
{
  switch (c) {
    case TriClass::Good: return "Good";
    case TriClass::Needle: return "Needle";
    case TriClass::Cap: return "Cap";
    case TriClass::NearDegenerate: return "NearDegenerate";
  }
  return "?";
}

const char *stand_in_name(StandIn s)
{
  switch (s) {
    case StandIn::None: return "None";
    case StandIn::OwnTerm: return "OwnTerm";
    case StandIn::AngleTerms: return "AngleTerms";
    case StandIn::EdgeSprings: return "EdgeSprings";
  }
  return "?";
}

TriClass classify(const TriShape &s, const ClassThresholds &th)
{
  const double a2 = s.twice_area;
  if (!(a2 > 0.0) || a2 <= th.near_degenerate * (s.l1 * s.l1)) {
    return TriClass::NearDegenerate;
  }
  if (a2 <= th.thin_sin * (s.l1 * s.l2)) {
    return a2 <= th.thin_sin * (s.l1 * s.l3) ? TriClass::Cap : TriClass::Needle;
  }
  return TriClass::Good;
}

namespace {
constexpr int kTriChunk = 4096;
}

void classify_tris(const ChartSet &cs, const ChartTris &set, util::Vector<TriClass> &out, const ClassThresholds &th)
{
  const int n = int(set.size());
  out.resize(n);
  task::parallel_for_chunks(util::IndexRange(0, n), kTriChunk, [&](int, util::IndexRange r) {
    for (const int t : r) {
      const std::array<uint32_t, 3> &v = set.verts[t];
      out[t] = classify(cs.uv_pos[int(v[0])], cs.uv_pos[int(v[1])], cs.uv_pos[int(v[2])], th);
    }
  });
}

ClassCounts count_classes(const util::Vector<TriClass> &classes)
{
  ClassCounts n{};
  for (const TriClass c : classes) {
    n[size_t(c)]++;
  }
  return n;
}

Policy default_policy(RecipeKind recipe)
{
  Policy p;
  p.recipe = recipe;
  ClassPolicy thin;
  thin.weight = defaults::kThinWeight;
  p.cls[size_t(TriClass::Needle)] = thin;
  p.cls[size_t(TriClass::Cap)] = thin;
  ClassPolicy nd;
  nd.weight = 0.0;
  nd.stand_in_weight = defaults::kSpringWeight;
  switch (recipe) {
    case RecipeKind::Linear: nd.stand_in = StandIn::OwnTerm; break;
    case RecipeKind::AbfAngles: nd.stand_in = StandIn::AngleTerms; break;
    case RecipeKind::Nonlinear: nd.stand_in = StandIn::EdgeSprings; break;
  }
  p.cls[size_t(TriClass::NearDegenerate)] = nd;
  return p;
}

} // namespace ubertopo::uv
