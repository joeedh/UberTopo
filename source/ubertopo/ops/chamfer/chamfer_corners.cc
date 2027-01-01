#include "ubertopo/ops/chamfer/chamfer_corners.h"
#include "ubertopo/ops/chamfer/chamfer_planner.h"

namespace ubertopo::ops::chamfer_detail {

/* Lists what the corner @p r can be. If @p place, the points are rounded, and what can't be made after that is left out. */
template <geom::CoordType C> void Planner<C>::add_options(PlanCornerRing r, bool place, ChamferCorners::Corner &out)
{
  using Option = ChamferCorners::Option;
  const ChamferCornerStyle used = r.style;
  const uint32_t used_way = r.solution.chosen;
  const bool only_point = r.straight || std::count_if(r.chamfer.begin(), r.chamfer.end(), [](int c) { return c >= 0; }) < 2;
  const ChamferCorner in = corner_of(r);

  /* False if the way in r.solution can't be made. */
  const auto add = [&]() {
    std::vector<geom::Point<C>> places;
    if (place && place_corner(r, places) != EditCode::Ok) {
      return false;
    }
    Option o;
    o.style = r.style;
    o.way = r.way();
    for (uint32_t i = 0; i < places.size(); i++) {
      const double3 from_vertex = sub(geom::to_double3<C>(places[i]), at(r.vert));
      for (int x = 0; x < 3; x++) {
        o.way.points[i].at[x] = from_vertex[x];
      }
    }
    out.options.append(std::move(o));
    return true;
  };

  const CornerSolution points = used == ChamferCornerStyle::Point ? r.solution : solve_corner(in);
  r.style = ChamferCornerStyle::Point;
  for (uint32_t i = 0; points.ok() && i < points.ways.size(); i++) {
    r.solution = points;
    r.solution.chosen = i;
    if (add() && used == r.style && i == used_way) {
      out.chosen = uint32_t(out.options.size()) - 1;
    }
  }
  for (const ChamferCornerStyle style : {ChamferCornerStyle::Flat, ChamferCornerStyle::Square}) {
    if (only_point) {
      break;
    }
    CornerStyleSolution s = solve_corner_style(in, patch_style(style));
    r.style = style;
    r.solution = {};
    const CornerMisfit misfit = s.fits() ? CornerMisfit::PatchCrosses : s.misfit;
    if (s.fits()) {
      r.solution.ways.append(std::move(s.way));
    }
    if (r.solution.ways.size() == 0 || !add()) {
      Option o;
      o.style = style;
      o.misfit = misfit;
      out.options.append(std::move(o));
    }
    if (style == used) {
      out.chosen = uint32_t(out.options.size()) - 1;
    }
  }
}

/* As check_lengths() finds it for distances that are too long. So corners in a straight edge may become square. */
template <geom::CoordType C> double Planner<C>::largest_scale()
{
  double most = 0;
  bool changed = true;
  while (changed) {
    const Shortest s = shortest();
    most = std::max(most, s.scale);
    if (square_ends(s, changed) != EditCode::Ok) {
      break;
    }
  }
  return most;
}

template <geom::CoordType C> EditCode Planner<C>::list_corners(ChamferCorners &out)
{
  for (const auto step : {&Planner::read, &Planner::solve}) {
    if (const EditCode c = (this->*step)(); c != EditCode::Ok) {
      return c;
    }
  }
  if (const EditCode c = check_lengths(); c != EditCode::Ok) {
    if (out_.refusal != ChamferRefusal::TooLong) {
      return c;
    }
    out.scale = out_.scale;
    out.too_long = out_.issue.id;
  }
  settle_choices();
  const std::vector<PlanCornerRing> solved = p_.corners; /* make_verts() joins points */
  const bool fits = out.too_long == ident::kNoId;
  if (fits) {
    for (const auto step : {&Planner::make_verts, &Planner::make_outlines}) {
      if (const EditCode c = (this->*step)(); c != EditCode::Ok) {
        return c;
      }
    }
  }
  for (const PlanCornerRing &r : solved) {
    ChamferCorners::Corner corner;
    corner.vertex = r.id;
    for (const uint32_t f : r.faces) {
      if (f != NONE) {
        corner.faces.append(p_.faces[f].id);
      }
    }
    corner.fell_back = r.solution.fell_back;
    corner.why = r.why;
    add_options(r, fits, corner);
    out.corners.append(std::move(corner));
  }
  if (fits) {
    p_.corners = solved;
    out.scale = largest_scale();
  }
  out_ = {}; /* options that can't be made have left their refusals there */
  return EditCode::Ok;
}

} // namespace ubertopo::ops::chamfer_detail

namespace ubertopo::ops {

template <geom::CoordType C>
topo::EditCode chamfer_corners(const topo::Editor<C> &ed, const ChamferInput &input, ChamferCorners &out)
{
  using namespace chamfer_detail;
  out = ChamferCorners{};
  Plan<C> plan;
  return Planner<C>(ed, input, plan, out.refused, false, 0, nullptr).list_corners(out);
}

template topo::EditCode chamfer_corners<double>(const topo::Editor<double> &, const ChamferInput &, ChamferCorners &);
template topo::EditCode chamfer_corners<float>(const topo::Editor<float> &, const ChamferInput &, ChamferCorners &);
template topo::EditCode chamfer_corners<geom::Lattice>(const topo::Editor<geom::Lattice> &, const ChamferInput &,
                                                       ChamferCorners &);

} // namespace ubertopo::ops
