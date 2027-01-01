#include "ubertopo/gen/road/fit_corridor.h"

#include "ubertopo/gen/road/fit/abutments.h"
#include "ubertopo/gen/road/fit/crossings.h"
#include "ubertopo/gen/road/fit/cuts.h"
#include "ubertopo/gen/road/fit/lane_lines.h"
#include "ubertopo/gen/road/fit/near_itself.h"
#include "ubertopo/gen/road/fit/slope_fit.h"
#include "ubertopo/gen/road/fit/stations.h"
#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/units.h"

namespace ubertopo::road {

using namespace proc;
using curves::Fn1D;
using curves::RoadBorders;
using terrain::append_metres;
using terrain::kSteps;

/* How often the pieces of a foot can be halved. */
constexpr int kMostRounds = 10;
/* The longest piece of a foot at first. */
constexpr double kPiece = 4 * kSteps;
/* The borders go on for so long behind the places where they are last needed. */
constexpr double kBehind = 8 * kSteps;
constexpr double kMostLength = 100000;

/* The work of fit_corridor(). First the line gets samples for a good way beyond the tile, which says where everything
 * crosses its edge. Then the lines are made for the part between the crossings only, so that a bend far outside doesn't
 * matter. */
class Fitter {
public:
  Fitter(const terrain::Terrain &terrain, const FitSettings &settings, Corridor &out, FitFault &fault)
      : settings_(settings), out_(out), fault_(fault), ground_(&terrain.field()),
        tile_(terrain::half_tile_steps(terrain).x, terrain::half_tile_steps(terrain).y)
  {
  }

  bool run(const terrain::Terrain &terrain, const shape::Path &path, const Lanes &lanes);

private:
  bool make_line(const terrain::Terrain &terrain, const shape::Path &path);
  bool place_gaps();
  bool check_gap(const Gap &gap, double first, double last);
  bool take_samples();
  bool find_part();
  bool find_corners(const double (&enter)[2], const double (&leave)[2]);
  bool fit_slopes();
  bool fit_slope(int side, SlopeFit &fit);
  bool split_marked(int side, SlopeFit &fit);
  bool check_walls();
  bool make_surfaces();
  bool check_near_itself();
  void measure_heights();

  bool cross(int border, double &enter, double &leave);
  bool check_folds(const LineSamples &line, bool only_inside);
  bool check_crossing(const InTile &in, int border, const LineSamples &line);
  void first_knots(const RoadBorders &borders, Vector<double> &knots) const;

  /* ---- Messages ---- */
  bool refuse(string text, FitFault::About about = FitFault::About::Curve)
  {
    fault_.text = std::move(text);
    fault_.about = about;
    return false;
  }
  string border_name(int border) const;
  static string gap_name(const Gap &gap)
  {
    string text = "the gap ";
    append_excerpt(text, view(gap.key));
    return text;
  }
  static string slope_name(int side)
  {
    return string("the ") + kSideNames[side] + " slope";
  }
  void append_place(string &text, double s) const
  {
    append(text, " at the distance ");
    append_metres(text, out_.distance(s));
  }

  int border_count() const
  {
    return lane_count_ + 3;
  }
  /* the border of the road's edge, and the one of the foot */
  int edge_of(int side) const
  {
    return side == kLeft ? border_count() - 2 : 1;
  }
  int foot_of(int side) const
  {
    return side == kLeft ? border_count() - 1 : 0;
  }

  const FitSettings &settings_;
  Corridor &out_;
  FitFault &fault_;
  const curves::HeightfieldView ground_;
  const TileEdge tile_;
  const Lanes *lanes_ = nullptr;
  int lane_count_ = 0;

  shape::RoadLine line_;
  std::unique_ptr<RoadFrame> frame_;
  /* where the curve itself crosses */
  double enter_ = 0, leave_ = 0;
  Vector<Gap> gaps_;
  /* a good way beyond the tile */
  LineSamples samples_;
  RoadBorders wide_;
  FootSamples feet_[kSides];
  /* the part that the result has, and the corners of the tile in the road there */
  double lo_ = 0, hi_ = 0;
  double corner_enter_ = 0, corner_leave_ = 0;
  bool has_corner_[2] = {false, false};
  RoadBorders borders_;
};

/* ---- Names ---- */

string Fitter::border_name(int border) const
{
  if (border == 0 || border == border_count() - 1) {
    return string("the foot of ") + slope_name(border == 0 ? kRight : kLeft);
  }
  if (border == out_.middle) {
    return "the line of the road";
  }
  const StripLane &lane = out_.lanes[border < out_.middle ? border - 1 : border - 2];
  string text = "the outer edge of the lane ";
  append_excerpt(text, view(lane.key));
  return text;
}

/* ---- The line and its samples ---- */

bool Fitter::make_line(const terrain::Terrain &terrain, const shape::Path &path)
{
  string why;
  const shape::Measured along(path);
  terrain::Crossing crossing;
  if (!terrain::find_crossing(terrain, along, crossing, why)) {
    return refuse(std::move(why));
  }
  if (!(crossing.leave - crossing.enter >= 1 && crossing.leave - crossing.enter <= kMostLength)) {
    why = "the curve is in the tile for ";
    append_metres(why, crossing.leave - crossing.enter);
    append(why, ", but 1 m to 100 km are possible");
    return refuse(std::move(why));
  }
  double most_width = 0;
  for (const Vector<Lane> &lanes : lanes_->side) {
    for (const Lane &lane : lanes) {
      double widest = 0;
      for (const LaneWidth &w : lane.widths) {
        widest = std::max(widest, w.width);
      }
      most_width += widest;
    }
  }
  const double beyond = std::ceil(200 + 2 * (settings_.limit + most_width));
  if (!shape::make_road_line(path, beyond, kSteps, line_, why)) {
    return refuse(std::move(why));
  }
  frame_ = std::make_unique<RoadFrame>(line_.plan);
  out_.line = line_.plan;
  out_.begin = line_.begin;
  enter_ = line_.begin + crossing.enter * kSteps;
  leave_ = line_.begin + crossing.leave * kSteps;
  const double lo = std::max(std::floor(enter_ / kSteps) - beyond, 0.0) * kSteps;
  const double hi = std::min(leave_ + beyond * kSteps, line_.plan.length());
  samples_ = LineSamples(*frame_, lo, hi);
  if (const char *error = lane_lines(line_, *lanes_, lo, samples_.s(samples_.size() - 1), wide_)) {
    return refuse(string("the lanes can't be made: ") + error, FitFault::About::Lanes);
  }
  return true;
}

/* ---- The gaps ---- */

/* Whether there is enough road between a gap and both edges of the tile. */
bool Fitter::check_gap(const Gap &gap, double first, double last)
{
  const bool begins = is_long_enough(gap.from - first, kLeastRoadBesideGap);
  if (begins && is_long_enough(last - gap.to, kLeastRoadBesideGap)) {
    return true;
  }
  string text = gap_name(gap);
  append(text, begins ? " ends" : " begins");
  append_place(text, begins ? gap.to : gap.from);
  append(text, ", and the edge of the tile cuts the road ");
  append(text, begins ? "from " : "up to ");
  append_metres(text, out_.distance(begins ? last : first));
  append(text, " on. There has to be at least 1 m of road between them");
  return refuse(std::move(text), FitFault::About::Gaps);
}

bool Fitter::place_gaps()
{
  for (const GapRow &row : settings_.gaps) {
    const Gap gap{row.key, line_.begin + row.from * kSteps, line_.begin + row.to * kSteps};
    if (!is_long_enough(gap.to - gap.from, kLeastGapLength)) {
      string text = gap_name(gap);
      append(text, " goes from ");
      append_metres(text, row.from);
      append(text, " to ");
      append_metres(text, row.to);
      append(text, ", but has to be at least 0.5 m long");
      return refuse(std::move(text), FitFault::About::Gaps);
    }
    if (gaps_.size() > 0 && !is_long_enough(gap.from - gaps_.last().to, kLeastRoadBesideGap)) {
      string text = gap_name(gaps_.last());
      append(text, " ends");
      append_place(text, gaps_.last().to);
      append(text, ", and ");
      append(text, view(gap_name(gap)));
      append(text, " begins");
      append_place(text, gap.from);
      append(text, ". There has to be at least 1 m of road between them");
      return refuse(std::move(text), FitFault::About::Gaps);
    }
    if (!check_gap(gap, enter_, leave_)) {
      return false;
    }
    gaps_.append(gap);
  }
  return true;
}

bool Fitter::check_walls()
{
  string why;
  return check_abutments(out_, *frame_, ground_, why) || refuse(std::move(why), FitFault::About::Gaps);
}

/* ---- The feet ---- */

bool Fitter::take_samples()
{
  SlopeRule rule;
  rule.cut = settings_.cut;
  rule.fill = settings_.fill;
  rule.verge = settings_.verge * kSteps;
  rule.limit = settings_.limit * kSteps;
  for (const int side : {kRight, kLeft}) {
    const Fn1D &offset = wide_.borders[edge_of(side) - 1], &height = wide_.heights[edge_of(side) - 1];
    EdgeSamples edge;
    for (int i = 0; i < samples_.size(); i++) {
      edge.offset.append(offset.eval(samples_.s(i)));
      edge.height.append(height.eval(samples_.s(i)));
    }
    FootSamples &feet = feet_[side];
    feet = find_foot(samples_, edge, side, rule, ground_, tile_, gaps_);
    for (int i = 0; i < samples_.size(); i++) {
      if (feet.state[i] == FootState::Found ||
          !tile_.holds(samples_.line[i].beside(edge.offset[i] + sign_of(side) * feet.width[i])))
      {
        continue;
      }
      if (feet.state[i] == FootState::TooFar) {
        string text = slope_name(side);
        append(text, " doesn't meet the ground within ");
        append_metres(text, settings_.limit);
        append_place(text, samples_.s(i));
        append(text, "; ");
        append_metres(text, feet.height_left[i] / kSteps);
        append(text, " of height are left there");
        return refuse(std::move(text));
      }
      string text = border_name(foot_of(side));
      append(text, " is beyond the samples of the terrain");
      append_place(text, samples_.s(i));
      append(text, "; the terrain needs a larger margin, or the road has to be further inside");
      return refuse(std::move(text));
    }
  }
  return true;
}

/* Whether the lanes and the slopes lie flat in every bend. */
bool Fitter::check_folds(const LineSamples &line, bool only_inside)
{
  for (int i = 0; i < line.size(); i++) {
    const LineSample &at = line.line[i];
    if (at.curvature == 0) {
      continue;
    }
    /* the inside of the bend */
    const int side = at.curvature > 0 ? kLeft : kRight;
    const double s = line.s(i);
    const double edge = wide_.borders[edge_of(side) - 1].eval(s);
    const double foot = edge + sign_of(side) * feet_[side].width_at(s);
    if (!(1 - at.curvature * foot < kNearFold) || (only_inside && !tile_.holds(at.at))) {
      continue;
    }
    const bool only_slope = 1 - at.curvature * edge >= kNearFold;
    string text = only_slope ? slope_name(side) : string("the road");
    append(text, " folds over itself");
    append_place(text, s);
    append(text, ": the bend has a radius of ");
    append_metres(text, 1 / std::fabs(at.curvature) / kSteps);
    append(text, only_slope ? " there, and the foot of the slope is " : " there, and the edge of the road is ");
    append_metres(text, std::fabs(only_slope ? foot : edge) / kSteps);
    append(text, " from its line");
    return refuse(std::move(text));
  }
  return true;
}

/* ---- The part in the tile ---- */

bool Fitter::check_crossing(const InTile &in, int border, const LineSamples &line)
{
  string text = border_name(border);
  if (in.first < 0) {
    append(text, " never enters the tile; the road has to be further inside");
    return refuse(std::move(text));
  }
  if (in.left_at >= 0) {
    append(text, " crosses the edge of the tile more than twice: it leaves the tile");
    append_place(text, line.s(in.left_at));
    append(text, " and is back");
    append_place(text, line.s(in.back_at));
    return refuse(std::move(text));
  }
  if (in.first == 0 || in.last == line.size() - 1) {
    append(text, " crosses the edge of the tile at too flat an angle where the road ");
    append(text, in.first == 0 ? "enters" : "leaves");
    return refuse(std::move(text));
  }
  return true;
}

/* If a corner of the tile lies in the road, that belongs to the part too. */
bool Fitter::find_corners(const double (&enter)[2], const double (&leave)[2])
{
  for (int end = 0; end < 2; end++) {
    const double (&at)[2] = end == 0 ? enter : leave;
    Place feet[kSides];
    double offsets[kSides];
    for (const int side : {kLeft, kRight}) {
      offsets[side] = wide_.borders[edge_of(side) - 1].eval(at[side]) + sign_of(side) * feet_[side].width_at(at[side]);
      feet[side] = tile_.on_grid(frame_->place(at[side], offsets[side]));
    }
    const Vector<Place> corners = end == 0 ? corners_between(tile_, feet[kLeft], feet[kRight]) :
                                             corners_between(tile_, feet[kRight], feet[kLeft]);
    double &out = end == 0 ? corner_enter_ : corner_leave_;
    for (const Place &corner : corners) {
      double s = 0.5 * (at[0] + at[1]), t = 0;
      if (corners.size() > 2 || !frame_->locate(corner, s, t) || s < samples_.s(0) ||
          s > samples_.s(samples_.size() - 1))
      {
        string text = "the road is too wide for the tile where it ";
        append(text, end == 0 ? "enters" : "leaves");
        return refuse(std::move(text));
      }
      out = !has_corner_[end] ? s : end == 0 ? std::max(out, s) : std::min(out, s);
      lo_ = std::min(lo_, s);
      hi_ = std::max(hi_, s);
      has_corner_[end] = true;
    }
  }
  return true;
}

bool Fitter::find_part()
{
  lo_ = enter_;
  hi_ = leave_;
  double enter[kSides] = {0, 0}, leave[kSides] = {0, 0};
  for (int border = 0; border < border_count(); border++) {
    const int side = border == 0 ? kRight : kLeft;
    const bool is_foot = border == foot_of(side);
    const Fn1D &offset = wide_.borders[std::clamp(border - 1, 0, lane_count_)];
    const auto place = [&](int i) {
      const double s = samples_.s(i);
      return samples_.line[i].beside(offset.eval(s) + (is_foot ? sign_of(side) * feet_[side].width[i] : 0));
    };
    const InTile in = places_in_tile(tile_, samples_.size(), place);
    if (!check_crossing(in, border, samples_)) {
      return false;
    }
    const double first = samples_.s(in.first - 1), last = samples_.s(in.last + 1);
    lo_ = std::min(lo_, first);
    hi_ = std::max(hi_, last);
    if (is_foot) {
      enter[side] = first;
      leave[side] = last;
    }
  }
  if (!find_corners(enter, leave)) {
    return false;
  }
  /* whole metres */
  lo_ = std::max(std::floor((lo_ - kBehind) / kSteps) * kSteps, samples_.s(0));
  hi_ = std::min(std::ceil((hi_ + kBehind) / kSteps) * kSteps, samples_.s(samples_.size() - 1));
  if (!check_folds(LineSamples(*frame_, lo_, hi_), false)) {
    return false;
  }
  if (const char *error = lane_lines(line_, *lanes_, lo_, hi_, borders_)) {
    return refuse(string("the lanes can't be made: ") + error, FitFault::About::Lanes);
  }
  return true;
}

/* Where a border of the result crosses the edge. */
bool Fitter::cross(int border, double &enter, double &leave)
{
  const Fn1D &offset = out_.borders[border].offset;
  const auto place = [&](double s) { return frame_->place(s, offset.eval(s)); };
  const int count = int((hi_ - lo_) / LineSamples::kGap) + 1;
  LineSamples places;
  places.from = lo_;
  const auto sample = [&](int i) { return place(places.s(i)); };
  const InTile in = places_in_tile(tile_, count, sample);
  if (in.first <= 0 || in.last >= count - 1 || in.left_at >= 0) {
    string text = border_name(border);
    append(text, " crosses the edge of the tile at too flat an angle, or more than twice");
    return refuse(std::move(text));
  }
  enter = cross_edge(tile_, places.s(in.first), places.s(in.first - 1), place);
  leave = cross_edge(tile_, places.s(in.last), places.s(in.last + 1), place);
  return true;
}

/* ---- The slopes ---- */

/* The ends of the pieces that anything along the road is made of, and more so that none is longer than kPiece. */
void Fitter::first_knots(const RoadBorders &borders, Vector<double> &knots) const
{
  constexpr double kLeast = 0.01 * kSteps;
  Vector<double> ends;
  /* the ends of a gap have to be knots, so others don't come close to them */
  const auto add = [&](double s) {
    const auto is_near = [&](const Gap &gap) {
      return std::fabs(s - gap.from) < kLeast || std::fabs(s - gap.to) < kLeast;
    };
    if (std::none_of(gaps_.begin(), gaps_.end(), is_near)) {
      ends.append(s);
    }
  };
  for (const double s : line_.plan.seg_start) {
    add(s);
  }
  for (const Fn1D &height : borders.heights) {
    for (const double s : height.breaks) {
      add(s);
    }
  }
  for (const Gap &gap : gaps_) {
    ends.append(gap.from);
    ends.append(gap.to);
  }
  std::sort(ends.begin(), ends.end());
  ends.append(hi_);
  double from = lo_;
  for (const double end : ends) {
    if (end != hi_ && (end - from < kLeast || hi_ - end < kLeast)) {
      continue;
    }
    const int pieces = std::max(int(std::ceil((end - from) / kPiece)), 1);
    for (int i = 0; i < pieces; i++) {
      knots.append(from + (end - from) * i / pieces);
    }
    from = end;
    if (end == hi_) {
      break;
    }
  }
  knots.append(hi_);
}

/* Refines one foot until it looks good at a few places of each piece. */
bool Fitter::fit_slope(int side, SlopeFit &fit)
{
  Border &foot = out_.borders[foot_of(side)];
  while (true) {
    const char *error = fit.offsets();
    if (!error) {
      foot.offset = fit.offset;
      if (!cross(foot_of(side), foot.enter, foot.leave)) {
        return false;
      }
      error = fit.heights(foot.enter, foot.leave);
      foot.height = fit.height;
    }
    if (error) {
      return refuse(string("the foot of ") + slope_name(side) + " can't be made: " + error);
    }
    if (!fit.has_marks()) {
      return true;
    }
    if (!split_marked(side, fit)) {
      return false;
    }
  }
}

/* Halves the pieces that aren't good enough. */
bool Fitter::split_marked(int side, SlopeFit &fit)
{
  if (fit.rounds() < kMostRounds) {
    fit.split();
    return true;
  }
  string text = slope_name(side);
  append(text, " can't be fitted to the ground within 16 mm");
  append_place(text, fit.first_mark());
  return refuse(std::move(text));
}

bool Fitter::fit_slopes()
{
  out_.borders.clear();
  out_.borders.resize(border_count());
  for (int i = 0; i <= lane_count_; i++) {
    Border &border = out_.borders[i + 1];
    border.offset = borders_.borders[i];
    border.height = borders_.heights[i];
    if (!cross(i + 1, border.enter, border.leave)) {
      return false;
    }
  }
  curves::attr::PoolStore store;
  curves::register_pools(store);
  const curves::attr::PoolRef line = curves::store_interner(store)(curves::cesaro2_kind(), line_.plan);
  SlopeFit fits[kSides] = {SlopeFit(*frame_, ground_, feet_[kLeft], out_.borders[edge_of(kLeft)], gaps_, kLeft),
                           SlopeFit(*frame_, ground_, feet_[kRight], out_.borders[edge_of(kRight)], gaps_, kRight)};
  for (SlopeFit &fit : fits) {
    first_knots(borders_, fit.knots);
  }
  /* the proof needs the stations, and those the crossings of both feet */
  bool changed[kSides] = {true, true};
  while (changed[kLeft] || changed[kRight]) {
    for (const int side : {kRight, kLeft}) {
      if (changed[side] && !fit_slope(side, fits[side])) {
        return false;
      }
    }
    double first = lo_, last = hi_;
    for (const Border &border : out_.borders) {
      first = std::max(first, border.enter);
      last = std::min(last, border.leave);
    }
    first = has_corner_[0] ? std::max(first, corner_enter_) : first;
    last = has_corner_[1] ? std::min(last, corner_leave_) : last;
    if (!(last - first >= kSteps)) {
      return refuse("the road is in the tile for less than 1 m, as its slopes cut a corner off");
    }
    if (gaps_.size() > 0 && (!check_gap(gaps_[0], first, last) || !check_gap(gaps_.last(), first, last))) {
      return false;
    }
    out_.stations = make_stations(line_.bends, first, last, settings_.step * kSteps);
    add_gap_stations(gaps_, out_.stations);
    for (const int side : {kRight, kLeft}) {
      const Border &foot = out_.borders[foot_of(side)];
      Vector<double> places;
      places.append(foot.enter);
      for (const Station &station : out_.stations) {
        places.append(station.at);
      }
      places.append(foot.leave);
      if (const char *error = fits[side].prove(store, line, places, out_.foot_tolerances[side])) {
        return refuse(string("the foot of ") + slope_name(side) + " can't be made: " + error);
      }
      changed[side] = fits[side].has_marks();
      if (changed[side] && !split_marked(side, fits[side])) {
        return false;
      }
    }
  }
  return true;
}

/* ---- The rest ---- */

bool Fitter::make_surfaces()
{
  curves::attr::PoolStore store;
  curves::register_pools(store);
  CorridorCurves made;
  if (const char *error = add_curves(out_, store, made)) {
    return refuse(string("the surfaces of the road can't be made: ") + error);
  }
  const Closeness close = check_closeness(out_, made, store, tile_);
  switch (close.fault) {
  case Closeness::Fault::None:
    break;
  case Closeness::Fault::RunsAlongEdge: {
    string text = border_name(foot_of(close.side));
    append(text, " runs along the edge of the tile");
    append_place(text, close.at);
    append(text, ", less than 1 m from it");
    return refuse(std::move(text));
  }
  case Closeness::Fault::NearItself: {
    string text = "the road comes back to itself: at the distances ";
    append_metres(text, out_.distance(close.at));
    append(text, " and ");
    append_metres(text, out_.distance(close.other));
    append(text, " its slopes are less than 1 m apart, or lie on each other");
    return refuse(std::move(text));
  }
  case Closeness::Fault::NoOutline:
    return refuse(border_name(foot_of(close.side)) + " can't be followed");
  }
  string why;
  return make_cuts(out_, made, store, *frame_, tile_, why) || refuse(std::move(why));
}

void Fitter::measure_heights()
{
  double deepest = 0, highest = 0;
  for (const int side : {kRight, kLeft}) {
    const Border &foot = out_.borders[foot_of(side)], &edge = out_.borders[edge_of(side)];
    for (double s = foot.enter; s <= foot.leave; s += LineSamples::kGap) {
      if (std::any_of(gaps_.begin(), gaps_.end(), [&](const Gap &gap) { return gap.holds(s, s); })) {
        continue;
      }
      const double up = edge.height.eval(s) - foot.height.eval(s);
      highest = std::max(highest, up);
      deepest = std::max(deepest, -up);
    }
  }
  out_.deepest_cut = deepest / kSteps + 0.0;
  out_.highest_fill = highest / kSteps + 0.0;
}

bool Fitter::run(const terrain::Terrain &terrain, const shape::Path &path, const Lanes &lanes)
{
  lanes_ = &lanes;
  lane_count_ = lanes.size();
  out_ = Corridor();
  const auto add_lane = [&](const Lane &lane) { out_.lanes.append({lane.key, lane.lane_class, lane.material}); };
  for (int i = int(lanes.side[kRight].size()) - 1; i >= 0; i--) {
    add_lane(lanes.side[kRight][i]);
  }
  out_.middle = int(lanes.side[kRight].size()) + 1;
  for (const Lane &lane : lanes.side[kLeft]) {
    add_lane(lane);
  }
  out_.slope_material = settings_.material;
  out_.wall_material = settings_.gaps.size() > 0 ? settings_.wall_material : string();
  if (!make_line(terrain, path) || !place_gaps() || !take_samples() || !check_folds(samples_, true) || !find_part() ||
      !fit_slopes() || !check_walls() || !make_surfaces())
  {
    return false;
  }
  measure_heights();
  return true;
}

bool fit_corridor(const terrain::Terrain &terrain, const shape::Path &path, const Lanes &lanes,
                  const FitSettings &settings, Corridor &out, FitFault &fault)
{
  return Fitter(terrain, settings, out, fault).run(terrain, path, lanes);
}

} // namespace ubertopo::road
