#include "ubertopo/gen/road/mouth/find_mouth.h"

#include "ubertopo/gen/road/fit/lane_lines.h"
#include "ubertopo/gen/road/fit/road_frame.h"
#include "ubertopo/gen/road/mouth/lane_change.h"
#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/units.h"

#include "litestl/math/detmath.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace ubertopo::road {

using namespace proc;
using shape::Path;
using shape::Waypoint;
using terrain::append_metres;
using terrain::kSteps;
using About = MouthFault::About;

/* The road's line goes on for so many metres behind its ends, so that a message can name a mouth beyond an end. */
constexpr double kBeyond = 128;
/* The first step of a search along a line. */
constexpr double kSearch = kSteps / 4;
/* Enough to halve kSearch down to less than the rounding of a coordinate. */
constexpr int kHalvings = 50;
/* The sine of 45 degrees, and what rounding can take from it. */
constexpr double kLeastSine = 0.70710678118654752 - 1e-9;
/* If 1 - curvature * offset is less, a line beside the road has a radius of nearly 0. corridor.fit has this limit too. */
constexpr double kNearFold = 0.02;
/* What a named limit can differ from the one that is meant, in metres. */
constexpr double kRounding = 1e-6;

/* A number of metres for a message, in whole centimetres on the side where it still works. */
static double rounded_up(double metres)
{
  return std::ceil(metres * 100 - kRounding) / 100;
}
static double rounded_down(double metres)
{
  return std::floor(metres * 100 + kRounding) / 100;
}

namespace {

/* The work of find_mouth(). Lengths are in steps, but for those of the settings and of the lanes. A place beside the
 * last piece of the drive has the distance `u` along it, and the offset `off` to its left. */
class MouthFinder {
public:
  MouthFinder(const Lanes &lanes, const Path &road, const Path &drive, const MouthSettings &settings, FoundMouth &out,
              MouthFault &fault)
      : lanes_(lanes), road_(road), drive_(drive), settings_(settings), out_(out), fault_(fault)
  {
  }

  bool run()
  {
    return find_piece() && find_crossing() && find_lane() && find_middle() && find_columns() && check_apron() &&
           make_lanes() && make_line(middle_, out_.line) &&
           make_line(middle_ - settings_.apron_length * kSteps, out_.drive);
  }

private:
  /* A place on the edge of the lane. */
  struct Hit {
    double u = 0, s = 0;
  };

  bool find_piece();
  bool find_crossing();
  bool find_lane();
  bool find_middle();
  bool find_columns();
  bool check_apron();
  bool make_lanes();
  bool make_line(double end, ObjectPtr &out);

  Place place(double off, double u) const
  {
    return {from_.x + dx_ * u - dy_ * off, from_.y + dy_ * u + dx_ * off};
  }
  /* How far a place is outside of the edge. The place on the road's line is searched from @p s on. */
  bool outside(double off, double u, double &s, double &gap) const;
  /* The place on the edge between two places, the first of which isn't inside it, and the second is. */
  bool halve(double off, double outer, double inner, Hit &hit) const;
  MouthPoint point_at(double off, const Hit &hit) const;

  /* Along the road, in metres. */
  double distance(double s) const
  {
    return (s - line_.begin) / kSteps;
  }

  /* ---- Messages ---- */
  bool refuse(string text, About about = About::Drive)
  {
    fault_.text = std::move(text);
    fault_.about = about;
    return false;
  }
  bool refuse_edge(double s);
  string piece_name() const;
  string lane_name() const
  {
    string text = "the lane ";
    append_excerpt(text, view(lane().key));
    return text;
  }
  const Lane &lane() const
  {
    return lanes_.side[side_][lane_];
  }

  const Lanes &lanes_;
  const Path &road_, &drive_;
  const MouthSettings &settings_;
  FoundMouth &out_;
  MouthFault &fault_;

  /* the last piece of the drive: where it begins, its direction and its length */
  Place from_ = {};
  double dx_ = 0, dy_ = 0, length_ = 0;

  shape::RoadLine line_;
  std::optional<RoadFrame> frame_;
  /* where it meets the road's line, and the place on that */
  Hit crossing_;
  int side_ = kLeft, lane_ = -1;

  curves::RoadBorders borders_;
  /* the lane's outer edge before it gets wider */
  int border_ = 0;

  /* where the middle meets the edge */
  double middle_ = 0;
  Vector<Hit> columns_;
};

/* ---- The drive and the road's line ---- */

string MouthFinder::piece_name() const
{
  string text = "the last straight piece of the drive, from ";
  append_excerpt(text, drive_.key(drive_.size() - 2));
  append(text, " to ");
  append_excerpt(text, drive_.key(drive_.size() - 1));
  append(text, ",");
  return text;
}

bool MouthFinder::find_piece()
{
  if (drive_.closed()) {
    return refuse("the drive's line is closed, but has to end at the road; take a line that is open");
  }
  if (drive_.has_bends()) {
    return refuse("the drive's line has bends, and only straight pieces are possible; make it with curve.polyline");
  }
  const int a = drive_.size() - 2, b = drive_.size() - 1;
  from_ = {drive_.x(a) * kSteps, drive_.y(a) * kSteps};
  const double x = drive_.x(b) * kSteps - from_.x, y = drive_.y(b) * kSteps - from_.y;
  length_ = std::sqrt(x * x + y * y);
  dx_ = x / length_;
  dy_ = y / length_;
  return true;
}

bool MouthFinder::find_crossing()
{
  string why;
  if (!shape::make_road_line(road_, kBeyond, kSteps, line_, why)) {
    return refuse(string("the road can't be used: ") + why, About::Road);
  }
  frame_.emplace(line_.plan);
  /* how far the road's line is to the left of the drive's. Along the line it changes by at most 1 for each step, so a
   * search that goes on by its size can't miss a crossing. */
  const auto beside = [&](double s, double &u) {
    const Place p = frame_->place(s, 0);
    const double x = p.x - from_.x, y = p.y - from_.y;
    u = x * dx_ + y * dy_;
    return y * dx_ - x * dy_;
  };
  bool found = false;
  double u = 0, before = line_.begin, was = beside(before, u);
  while (before < line_.end) {
    const double s = std::min(before + std::max(std::fabs(was), kSearch), line_.end), now = beside(s, u);
    if ((was > 0) != (now > 0)) {
      double lo = before, hi = s;
      for (int i = 0; i < kHalvings; i++) {
        const double middle = (lo + hi) / 2;
        ((beside(middle, u) > 0) == (was > 0) ? lo : hi) = middle;
      }
      beside(hi, u);
      if (u > 0 && (!found || std::fabs(u - length_) < std::fabs(crossing_.u - length_))) {
        crossing_ = {u, hi};
        found = true;
      }
    }
    before = s;
    was = now;
  }
  if (!found) {
    return refuse(piece_name() + " doesn't lead to the road's line, however long it is made; turn it to the road, or "
                                 "take a longer line for the road");
  }
  const LineSample at = frame_->at(crossing_.s);
  const double across = at.tx * dy_ - at.ty * dx_, sine = std::fabs(across);
  side_ = across < 0 ? kLeft : kRight;
  if (!(sine >= kLeastSine)) {
    constexpr double kDegrees = 180 / 3.14159265358979323846;
    const double angle = litestl::math::detmath::atan2(sine, std::sqrt(1 - sine * sine)) * kDegrees;
    string text = piece_name() + " meets the road's line at an angle of ";
    append_float(text, rounded_down(angle));
    append(text, " degrees, and at least 45 are needed; add a point before the road, so that the drive turns to it");
    return refuse(std::move(text));
  }
  return true;
}

/* ---- The lane and its edge ---- */

bool MouthFinder::find_lane()
{
  const Vector<Lane> &lanes = lanes_.side[side_];
  const std::string_view key = view(settings_.lane);
  for (int i = 0; i < int(lanes.size()); i++) {
    if (key.empty() ? view(lanes[i].lane_class) == "lane" : view(lanes[i].key) == key) {
      lane_ = i;
    }
  }
  if (lane_ < 0) {
    string text = "the drive comes from the ";
    append(text, kSideNames[side_]);
    append(text, " side of the road, and ");
    if (key.empty()) {
      append(text, "no lane there has the class \"lane\"; name the one that gets wider with the input lane");
    }
    else {
      append(text, "the lane ");
      append_excerpt(text, key);
      append(text, lanes_.find(key) ? " is on the other one" : " isn't there");
    }
    append(text, lanes.size() == 0 ? "; that side has no lanes" : "; the lanes there are ");
    for (int i = 0; i < int(lanes.size()); i++) {
      append(text, i == 0 ? "" : ", ");
      append_excerpt(text, view(lanes[i].key));
    }
    return refuse(std::move(text), About::Lane);
  }
  if (const char *error = lane_lines(line_, lanes_, 0, line_.plan.length(), borders_)) {
    return refuse(error, About::Lanes);
  }
  border_ = side_ == kLeft ? borders_.pivot + lane_ + 1 : borders_.pivot - lane_ - 1;
  return true;
}

bool MouthFinder::outside(double off, double u, double &s, double &gap) const
{
  double t = 0;
  if (!frame_->locate(place(off, u), s, t)) {
    return false;
  }
  gap = sign_of(side_) * (t - borders_.borders[border_].eval(s)) - settings_.depth * kSteps;
  return true;
}

bool MouthFinder::halve(double off, double outer, double inner, Hit &hit) const
{
  double s = hit.s, gap = 0;
  if (!outside(off, outer, s, gap) || !(gap >= 0) || !outside(off, inner, s, gap) || !(gap < 0)) {
    hit.s = s;
    return false;
  }
  for (int i = 0; i < kHalvings; i++) {
    const double u = (outer + inner) / 2;
    if (!outside(off, u, s, gap)) {
      hit.s = s;
      return false;
    }
    (gap >= 0 ? outer : inner) = u;
  }
  hit.u = outer;
  if (!outside(off, outer, s, gap)) {
    return false;
  }
  hit.s = s;
  const double t = sign_of(side_) * settings_.depth * kSteps + borders_.borders[border_].eval(s);
  return 1 - frame_->at(s).curvature * t >= kNearFold;
}

bool MouthFinder::refuse_edge(double s)
{
  string text = "the drive doesn't meet the edge of ";
  append(text, lane_name());
  append(text, " properly near the distance ");
  append_metres(text, distance(std::clamp(s, line_.begin, line_.end)));
  append(text, ": the edge has to be less than 60 degrees off a right angle to the drive in its whole width, and can't "
               "fold in a bend; lead the drive straighter to the road, or take a smaller depth or width, or a place "
               "outside of the bend");
  return refuse(std::move(text));
}

bool MouthFinder::find_middle()
{
  /* back from the road's line */
  Hit hit = crossing_;
  double s = crossing_.s, gap = 0;
  if (!outside(0, crossing_.u, s, gap)) {
    return refuse_edge(s);
  }
  const double farthest = 4 * std::fabs(gap) + 8 * kSteps;
  for (double back = kSearch; gap < 0; back += kSearch) {
    if (back > farthest || !outside(0, crossing_.u - back, s, gap)) {
      return refuse_edge(s);
    }
    hit.u = crossing_.u - back;
  }
  hit.s = s;
  /* half a step more, as the step before can have ended on the edge but for its rounding */
  if (!halve(0, hit.u, hit.u + kSearch * 1.5, hit)) {
    return refuse_edge(hit.s);
  }
  middle_ = hit.u;
  const int half = mouth_columns(settings_.width) / 2;
  columns_.resize(size_t(2 * half + 1));
  columns_[half] = hit;
  return true;
}

/* Each column begins at its neighbour, nearer to the middle, so all of them are on one part of the edge. */
bool MouthFinder::find_columns()
{
  const int count = int(columns_.size()) - 1, half = count / 2;
  const double column = settings_.width * kSteps / count, most = kMostEdgeGap * kSteps;
  /* two points that are farther apart along the drive would be more than kMostEdgeGap apart */
  const double reach = std::sqrt(most * most - column * column);
  for (const int way : {-1, 1}) {
    for (int i = 1; i <= half; i++) {
      Hit hit = columns_[half + way * (i - 1)];
      if (!halve(way * i * column, hit.u - reach, hit.u + reach, hit)) {
        return refuse_edge(hit.s);
      }
      columns_[half + way * i] = hit;
    }
  }
  Mouth &mouth = out_.mouth;
  mouth.side = side_;
  mouth.lane = lane().key;
  mouth.width = settings_.width;
  mouth.apron_length = settings_.apron_length;
  mouth.toward_x = dx_ + 0.0;
  mouth.toward_y = dy_ + 0.0;
  for (int i = 0; i <= count; i++) {
    mouth.edge.append(point_at((i - half) * column, columns_[i]));
  }
  return true;
}

/* On the lane the height is that of its inner border, and crossfall for each metre outwards. So along the road it
 * changes like the height of a line that keeps its offset. */
MouthPoint MouthFinder::point_at(double off, const Hit &hit) const
{
  const double sign = sign_of(side_), fall = lane().crossfall, wider = settings_.depth * kSteps;
  const curves::Fn1D &offset = borders_.borders[border_], &height = borders_.heights[border_];
  const LineSample at = frame_->at(hit.s);
  const double t = offset.eval(hit.s) + sign * wider;
  const double along =
      (height.eval(hit.s, 1) - fall * sign * offset.eval(hit.s, 1)) / (1 - at.curvature * t);
  const Place p = place(off, hit.u);
  MouthPoint out;
  out.x = p.x / kSteps + 0.0;
  out.y = p.y / kSteps + 0.0;
  out.z = (height.eval(hit.s) + fall * wider) / kSteps + 0.0;
  out.rise_x = along * at.tx - fall * sign * at.ty + 0.0;
  out.rise_y = along * at.ty + fall * sign * at.tx + 0.0;
  return out;
}

/* ---- The numbers that have to fit ---- */

bool MouthFinder::check_apron()
{
  /* the side that is nearest to the drive's body */
  double nearest = middle_;
  for (const Hit &hit : columns_) {
    nearest = std::min(nearest, hit.u);
  }
  const double least = (middle_ - nearest) / kSteps + kLeastApron, most = middle_ / kSteps - shape::kLeastLength;
  if (least > most) {
    string text = piece_name() + " is too short: it has to begin at least ";
    append_metres(text, rounded_up(least - most));
    append(text, " further from the road, to end before the edge of ");
    append(text, lane_name());
    append(text, ", which gets wider by the depth");
    return refuse(std::move(text));
  }
  if (settings_.apron_length < least - kRounding) {
    string text = "the apron_length of ";
    append_float(text, settings_.apron_length);
    append(text, " m leaves less than 0.5 m at one side of the drive, because the edge of the road isn't at a right "
                 "angle to it; at least ");
    append_metres(text, rounded_up(least));
    append(text, " are needed");
    return refuse(std::move(text), About::ApronLength);
  }
  if (settings_.apron_length > most + kRounding) {
    string text = piece_name() + " has only ";
    append_metres(text, rounded_down(middle_ / kSteps));
    append(text, " up to the edge of the wider lane, so with an apron_length of ");
    append_float(text, settings_.apron_length);
    append(text, " m the drive would end before it; at most ");
    append_metres(text, rounded_down(most));
    append(text, " are possible");
    return refuse(std::move(text), About::ApronLength);
  }
  return true;
}

bool MouthFinder::make_lanes()
{
  double lo = columns_[0].s, hi = lo;
  for (const Hit &hit : columns_) {
    lo = std::min(lo, hit.s);
    hi = std::max(hi, hit.s);
  }
  lo = distance(lo);
  hi = distance(hi);
  const double first = lo - settings_.radius_before, last = hi + settings_.radius_after;
  const auto append_part = [&](string &text) {
    append(text, "the mouth goes from ");
    append_metres(text, first);
    append(text, " to ");
    append_metres(text, last);
  };
  const double length = distance(line_.end);
  if (first < -shape::kNearly || last > length + shape::kNearly) {
    string text;
    append_part(text);
    append(text, " along the road's line, and that goes only from 0 to ");
    append_metres(text, length);
    append(text, "; take a longer line, or move the drive away from its end");
    return refuse(std::move(text));
  }
  out_.lanes = lanes_;
  Vector<Lane> &lanes = out_.lanes.side[side_];
  for (int i = lane_; i < int(lanes.size()); i++) {
    LaneWidth from, to;
    if (!keeps_width(lanes[i], first, last, from, to)) {
      string text = "the lane ";
      append_excerpt(text, view(lanes[i].key));
      append(text, " changes its width between ");
      append_metres(text, from.distance);
      append(text, " and ");
      append_metres(text, to.distance);
      append(text, " along the road's line, and ");
      append_part(text);
      append(text, "; move the drive or that change apart. The middles of two drives have to be at least a width and "
                   "two radii apart, and more at a slant or in a bend");
      return refuse(std::move(text));
    }
    const double width = i > lane_ ? kLeastWidth : from.width + settings_.depth;
    if (width > kMostWidth) {
      string text = lane_name() + " would be ";
      append_metres(text, width);
      append(text, " wide, and at most 100 m are possible; take a smaller depth");
      return refuse(std::move(text), About::Depth);
    }
    change_width(lanes[i], width, lo, hi, first, last);
    string why;
    if (!check_lane(Lanes(), lanes[i], why)) {
      return refuse(std::move(why), About::Lanes);
    }
  }
  return true;
}

/* The drive's line with another end of its last piece. The heights go on evenly along that. */
bool MouthFinder::make_line(double end, ObjectPtr &out)
{
  Vector<Waypoint> points = shape::waypoints_of(drive_);
  Waypoint &last = points[points.size() - 1];
  const double from = points[points.size() - 2].z;
  const Place at = place(0, end);
  last.x = at.x / kSteps;
  last.y = at.y / kSteps;
  last.z = from + (last.z - from) * (end / length_);
  string why;
  out = shape::make_path(std::move(points), false, why);
  return out ? true : refuse(std::move(why));
}

} // namespace

bool find_mouth(const Lanes &lanes, const Path &road, const Path &drive, const MouthSettings &settings, FoundMouth &out,
                MouthFault &fault)
{
  return MouthFinder(lanes, road, drive, settings, out, fault).run();
}

} // namespace ubertopo::road
