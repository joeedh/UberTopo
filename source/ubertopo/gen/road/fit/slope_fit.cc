#include "ubertopo/gen/road/fit/slope_fit.h"

#include "ubertopo/gen/road/corridor.h"
#include "ubertopo/gen/road/daylight_build.h"
#include "ubertopo/topo/for_each_pulled.h"

namespace ubertopo::road {

using curves::Fn1D;
using curves::Poly;
using curves::attr::PoolRef;
using curves::attr::PoolStore;
using terrain::kSteps;

SlopeFit::SlopeFit(const RoadFrame &frame, const curves::HeightfieldView &ground, const FootSamples &foot,
                   const Border &edge, const Vector<Gap> &gaps, int side)
    : frame_(frame), ground_(ground), foot_(foot), edge_(edge), gaps_(gaps), sign_(sign_of(side))
{
}

bool SlopeFit::in_gap(double from, double to) const
{
  return std::any_of(gaps_.begin(), gaps_.end(), [&](const Gap &gap) { return gap.holds(from, to); });
}

double SlopeFit::ground_at(double s) const
{
  const Place p = frame_.place(s, edge_.offset.eval(s) + sign_ * width_.eval(s));
  const auto u = ground_.domain_u(), v = ground_.domain_v(0, curves::Side::Above);
  return ground_.height(std::clamp(p.x, u.lo, u.hi), std::clamp(p.y, v.lo, v.hi));
}

/* From the road's edge down to the ground at the foot. */
double SlopeFit::drop_at(double s) const
{
  return edge_.height.eval(s) - ground_at(s);
}

/* In a gap the slope goes as far down below the road's edge as at the ends, and changes smoothly between them. So it
 * doesn't follow the bank of a river down to its bed. */
double SlopeFit::height_at(double s) const
{
  for (const Gap &gap : gaps_) {
    if (s > gap.from && s < gap.to) {
      const double u = (s - gap.from) / (gap.to - gap.from), from = drop_at(gap.from), to = drop_at(gap.to);
      return edge_.height.eval(s) - (from + (to - from) * (u * u * (3 - 2 * u)));
    }
  }
  return ground_at(s);
}

/* A cubic between each two knots, with the values and the grades of a function there. The function may have a corner at
 * the ends of @p gaps. The grade there is the one outside of the gap. */
template <typename F>
static const char *cubics(const Vector<double> &knots, const Vector<Gap> &gaps, F &&f, Fn1D &out)
{
  const int last = int(knots.size()) - 1;
  const auto grade = [&](double s) {
    constexpr double kReach = 0x1p-6 * kSteps;
    double a = std::max(s - kReach, knots[0]), b = std::min(s + kReach, knots[last]);
    for (const Gap &gap : gaps) {
      a = s > gap.from ? std::max(a, s < gap.to ? gap.from : gap.to) : a;
      b = s < gap.to ? std::min(b, s > gap.from ? gap.to : gap.from) : b;
    }
    return (f(b) - f(a)) / (b - a);
  };
  litestl::util::Vector<double, 2> breaks;
  litestl::util::Vector<Poly, 1> pieces;
  breaks.append(knots[0]);
  double value = f(knots[0]), from = grade(knots[0]);
  for (int i = 0; i < last; i++) {
    const double h = knots[i + 1] - knots[i], to = grade(knots[i + 1]);
    const double mean = (f(knots[i + 1]) - value) / h;
    const double c[4] = {value, from, (3 * mean - 2 * from - to) / h, (from + to - 2 * mean) / (h * h)};
    pieces.append(Poly::exact(c, 4));
    breaks.append(knots[i + 1]);
    /* the next one begins exactly where this one ends */
    value = pieces[i].eval(h);
    from = to;
  }
  return Fn1D::make(breaks, pieces, out);
}

const char *SlopeFit::offsets()
{
  marked_.clear();
  marked_.resize(knots.size());
  for (uint8_t &mark : marked_) {
    mark = 0;
  }
  if (const char *error = cubics(knots, gaps_, [&](double s) { return foot_.width_at(s); }, width_)) {
    return error;
  }
  return Fn1D::add(edge_.offset, sign_ > 0 ? width_ : curves::road_detail::negated(width_), offset);
}

const char *SlopeFit::heights(double enter, double leave)
{
  if (const char *error = cubics(knots, gaps_, [&](double s) { return height_at(s); }, height)) {
    return error;
  }
  /* a look at four places of each piece, which is much cheaper than a proof */
  for (int i = 0; i + 1 < int(knots.size()); i++) {
    if (knots[i + 1] < enter || knots[i] > leave) {
      continue;
    }
    const bool on_ground = !in_gap(knots[i], knots[i + 1]);
    for (const double part : {0.2, 0.4, 0.6, 0.8}) {
      const double s = knots[i] + part * (knots[i + 1] - knots[i]);
      if ((on_ground && std::fabs(height.eval(s) - ground_at(s)) > kMostTolerance / 4) ||
          std::fabs(width_.eval(s) - foot_.width_at(s)) > 0.05 * kSteps)
      {
        marked_[i] = 1;
      }
    }
  }
  return nullptr;
}

const char *SlopeFit::prove(PoolStore &store, PoolRef line, const Vector<double> &places, Vector<double> &tolerances)
{
  const auto intern = curves::store_interner(store);
  curves::Offset2 plan;
  if (const char *error = curves::Offset2::make(store, line, offset, plan)) {
    return error;
  }
  curves::Alignment3 space;
  if (const char *error = curves::Alignment3::make(store, intern(curves::offset2_kind(), plan), height, space)) {
    return error;
  }
  const PoolRef ref = intern(curves::alignment3_kind(), space);
  const auto curve = curves::curve3(store, ref);
  curves::DeviationEdge edge;
  edge.carrier = curve.get();
  /* on the ground the line is the same one seen from above */
  curves::PcurveGeom above;
  above.eval = litestl::util::UniquePtr<curves::Curve2>(
      litestl::alloc::New<curves::XYOfCurve>("road::XYOfCurve", curves::curve3(store, ref).release()));
  above.implicit = true;
  above.pe = above.eval->eval_error();
  const auto bound = [&](double a, double b) {
    return curves::deviation_bound(edge, above, ground_, 0, a, b, kMostTolerance);
  };
  /* Nearly all of the time of a fit is here, and the pieces don't depend on each other. */
  const int count = std::max(int(places.size()) - 1, 0);
  Vector<Vector<int>> to_blame;
  to_blame.resize(count);
  tolerances.clear();
  tolerances.resize(count);
  topo::for_each_pulled(count, [&](int i) {
    if (in_gap(places[i], places[i + 1])) {
      tolerances[i] = 0;
      return;
    }
    const double most = bound(places[i], places[i + 1]);
    if (std::isfinite(most)) {
      tolerances[i] = std::min(curves::daylight_detail::pow2_up(most), kMostTolerance);
      return;
    }
    tolerances[i] = kMostTolerance;
    for (int pass = 0; pass < 2 && to_blame[i].size() == 0; pass++) {
      for (int j = 0; j + 1 < int(knots.size()); j++) {
        const double a = std::max(knots[j], places[i]), b = std::min(knots[j + 1], places[i + 1]);
        /* if none is to blame alone, all are */
        if (a < b && (pass == 1 || !std::isfinite(bound(a, b)))) {
          to_blame[i].append(j);
        }
      }
    }
  });
  for (const Vector<int> &pieces : to_blame) {
    for (const int j : pieces) {
      marked_[j] = 1;
    }
  }
  return nullptr;
}

bool SlopeFit::has_marks() const
{
  return std::any_of(marked_.begin(), marked_.end(), [](uint8_t mark) { return mark != 0; });
}

double SlopeFit::first_mark() const
{
  for (int i = 0; i + 1 < int(knots.size()); i++) {
    if (marked_[i]) {
      return knots[i];
    }
  }
  return knots[0];
}

void SlopeFit::split()
{
  Vector<double> out;
  for (int i = 0; i < int(knots.size()); i++) {
    out.append(knots[i]);
    if (i + 1 < int(knots.size()) && marked_[i]) {
      out.append(0.5 * (knots[i] + knots[i + 1]));
    }
  }
  knots = std::move(out);
  rounds_++;
}

} // namespace ubertopo::road
