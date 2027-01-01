#include "ubertopo/gen/water/crossings/road_over_water.h"

#include "ubertopo/gen/road/cross_section.h"
#include "ubertopo/gen/road/fit/abutments.h"
#include "ubertopo/gen/road/fit/foot.h"
#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/gen/water/crossings/near_water.h"
#include "ubertopo/gen/water/water_ops.h"
#include "ubertopo/topo/for_each_pulled.h"

namespace ubertopo::water {

using proc::append;
using road::EdgeSamples;
using road::FitFault;
using road::FootSamples;
using road::Gap;
using road::kLeft;
using road::kRight;
using road::kSides;
using road::LineSample;
using road::LineSamples;
using road::Place;
using road::sign_of;
using shape::HeightRow;
using shape::RaisedSpan;
using terrain::append_metres;
using terrain::kSteps;

/* The feet that corridor.fit makes from the same widths are a little beside these. In steps. */
constexpr double kBesideFoot = 0.25 * kSteps;
/* In metres. A wall is so high below the lanes, which is more than corridor.fit asks for (kLeastWall). The ground beside
 * the lanes would do under a slope whose upper end is kSlopeLower deeper. */
constexpr double kWall = 0.3, kSlopeLower = 0.05;
/* If a slope is too low, the road goes up by at least this much, in metres. */
constexpr double kLeastRaise = 0.05;
/* Smaller changes of a height or of a level don't matter, in metres. */
constexpr double kEnough = 0.001;
constexpr int kMostRounds = 1000;

namespace {

/* A stretch while it is being found. Places along the road are in steps, and heights in metres. */
struct Stretch {
  double from = 0, to = 0;
  double level = 0, height = 0;
};

class Finder {
public:
  Finder(const terrain::Terrain &terrain, const Water &water, const Shore &shore, const CrossingSettings &settings,
         FitFault &fault)
      : settings_(settings), water_(water), near_(terrain, water, shore), ground_(&terrain.field()),
        tile_(terrain::half_tile_steps(terrain).x, terrain::half_tile_steps(terrain).y), fault_(fault)
  {
  }

  bool run(const terrain::Terrain &terrain, const shape::Path &path, const road::Lanes &lanes);
  Vector<OverWater> over_water() const;
  Vector<HeightRow> take_rows()
  {
    return std::move(rows_);
  }

private:
  bool start(const terrain::Terrain &terrain, const shape::Path &path, const road::Lanes &lanes);
  template <typename Fn> void for_each_sample(const Fn &fn) const;
  WaterOnLine from_foot_to_foot(int sample, const FootSamples (&feet)[kSides]) const;
  bool look(const FootSamples (&feet)[kSides]);
  bool look_at_ends();
  bool look_inside();
  bool make_stretches();
  void add_stretch(const Stretch &next);
  void raise_line();
  void find_feet();
  bool limit_stretches();
  bool raise_stretches();
  double missing_at(double s, bool is_end) const;

  bool refuse_at_edge(int sample, bool at_start);

  double border_offset(int border, double s) const
  {
    return road_.lanes.borders[border].eval(s);
  }
  int last_border() const
  {
    return int(road_.lanes.borders.size()) - 1;
  }
  /* The border of the road's edge on a side. */
  int edge(int side) const
  {
    return side == kLeft ? last_border() : 0;
  }
  double lift_at(double s) const
  {
    const double at = std::clamp(road_.distance(s), 0.0, base_.row(base_.size() - 1).distance);
    return (raised_.at(at) - base_.at(at)) * kSteps;
  }
  /* The foot of a slope at a sample, and so far beside it. */
  Place foot_place(int sample, int side, const FootSamples &feet, double beside) const
  {
    return road_.samples.line[sample].beside(edges_[side].offset[sample] +
                                             sign_of(side) * (feet.width[sample] + beside));
  }
  bool is_open(double s) const
  {
    return std::any_of(stretches_.begin(), stretches_.end(),
                       [&](const Stretch &it) { return s > it.from && s < it.to; });
  }

  const CrossingSettings &settings_;
  const Water &water_;
  const NearWater near_;
  const curves::HeightfieldView ground_;
  const road::TileEdge tile_;
  FitFault &fault_;

  road::RoadSamples road_;
  /* the edges of the road before it is raised */
  EdgeSamples edges_[kSides];
  /* the line before and after */
  shape::HeightLine base_, raised_;
  Vector<HeightRow> base_rows_, rows_;
  /* by sample: the water that was found there in any round */
  Vector<WaterOnLine> wet_;
  FootSamples feet_[kSides];
  Vector<Stretch> stretches_;
  /* where the first stretch can begin and the last one can end */
  double first_ = 0, last_ = 0;
};

/* ---- The road ---- */

bool Finder::start(const terrain::Terrain &terrain, const shape::Path &path, const road::Lanes &lanes)
{
  if (!road::sample_road(terrain, path, lanes, settings_.limit, road_, fault_) ||
      !shape::height_rows(path, base_rows_, fault_.text))
  {
    return false;
  }
  rows_ = base_rows_;
  base_ = raised_ = shape::HeightLine(rows_);
  const LineSamples &samples = road_.samples;
  for (const int side : {kLeft, kRight}) {
    for (int i = 0; i < samples.size(); i++) {
      edges_[side].offset.append(border_offset(edge(side), samples.s(i)));
      edges_[side].height.append(road_.lanes.heights[edge(side)].eval(samples.s(i)));
    }
  }
  wet_.resize(samples.size());
  first_ = road_.enter + road::kLeastRoadBesideGap * kSteps;
  last_ = road_.leave - road::kLeastRoadBesideGap * kSteps;
  return true;
}

/* The line goes up to the heights of the stretches. */
void Finder::raise_line()
{
  Vector<RaisedSpan> spans;
  for (const Stretch &it : stretches_) {
    spans.append({road_.distance(it.from), road_.distance(it.to), it.height});
  }
  rows_ = base_rows_;
  shape::raise_heights(rows_, spans, settings_.ramp);
  raised_ = shape::HeightLine(rows_);
}

void Finder::find_feet()
{
  const LineSamples &samples = road_.samples;
  road::SlopeRule rule;
  rule.cut = settings_.cut;
  rule.fill = settings_.fill;
  rule.verge = settings_.verge * kSteps;
  rule.limit = settings_.limit * kSteps;
  Vector<Gap> gaps;
  for (const Stretch &it : stretches_) {
    gaps.append(Gap{string(), it.from, it.to});
  }
  Vector<double> lifts;
  for (int i = 0; i < samples.size(); i++) {
    lifts.append(lift_at(samples.s(i)));
  }
  for (const int side : {kLeft, kRight}) {
    EdgeSamples edge = edges_[side];
    for (int i = 0; i < samples.size(); i++) {
      edge.height[i] += lifts[i];
    }
    feet_[side] = road::find_foot(samples, edge, side, rule, ground_, tile_, gaps);
  }
}

/* ---- The water ---- */

/* Calls fn(sample), in several threads. */
template <typename Fn> void Finder::for_each_sample(const Fn &fn) const
{
  constexpr int kChunk = 64;
  const int count = road_.samples.size();
  topo::for_each_pulled((count + kChunk - 1) / kChunk, [&](int chunk) {
    for (int i = chunk * kChunk; i < std::min((chunk + 1) * kChunk, count); i++) {
      fn(i);
    }
  });
}

WaterOnLine Finder::from_foot_to_foot(int sample, const FootSamples (&feet)[kSides]) const
{
  return near_.between(foot_place(sample, kRight, feet[kRight], kBesideFoot),
                       foot_place(sample, kLeft, feet[kLeft], kBesideFoot));
}

/* Looks for water from foot to foot outside of the stretches. True if there is some. */
bool Finder::look(const FootSamples (&feet)[kSides])
{
  std::atomic<bool> found{false};
  for_each_sample([&](int i) {
    if (is_open(road_.samples.s(i))) {
      return;
    }
    WaterOnLine here = from_foot_to_foot(i, feet);
    if (here.sources.size() > 0) {
      wet_[i] = std::move(here);
      found = true;
    }
  });
  return found;
}

/* Looks for water at the ends of the stretches, which are between two samples. The slopes can get wide so quickly that
 * an end has water when the dry sample beside it has none. That sample then counts as wet. True if there is some. */
bool Finder::look_at_ends()
{
  const LineSamples &samples = road_.samples;
  bool found = false;
  const auto look_at = [&](double s, int beside) {
    const LineSample line = road_.frame->at(s);
    const auto foot = [&](int side) {
      return line.beside(border_offset(edge(side), s) + sign_of(side) * (feet_[side].width_at(s) + kBesideFoot));
    };
    WaterOnLine here = near_.between(foot(kRight), foot(kLeft));
    if (here.sources.size() > 0) {
      wet_[beside] = std::move(here);
      found = true;
    }
  };
  for (const Stretch &it : stretches_) {
    int before = 0, behind = samples.size() - 1;
    while (before + 1 < samples.size() && samples.s(before + 1) <= it.from) {
      before++;
    }
    while (behind > 0 && samples.s(behind - 1) >= it.to) {
      behind--;
    }
    look_at(it.from, before);
    look_at(it.to, behind);
  }
  return found;
}

/* Looks for higher water inside the stretches, which the slopes reach only since they got wider. True if the level of
 * one is changed. */
bool Finder::look_inside()
{
  const LineSamples &samples = road_.samples;
  Vector<double> levels;
  levels.resize(samples.size());
  for_each_sample([&](int i) {
    levels[i] = is_open(samples.s(i)) ? from_foot_to_foot(i, feet_).level : -HUGE_VAL;
  });
  bool changed = false;
  for (Stretch &it : stretches_) {
    double highest = -HUGE_VAL;
    for (int i = 0; i < samples.size(); i++) {
      if (samples.s(i) > it.from && samples.s(i) < it.to) {
        highest = std::max(highest, levels[i]);
      }
    }
    if (highest > it.level + kEnough) {
      it.level = highest;
      changed = true;
    }
  }
  return changed;
}

/* ---- The stretches ---- */

bool Finder::refuse_at_edge(int sample, bool at_start)
{
  string &text = fault_.text;
  text = "";
  append_source(text, water_, wet_[sample].sources[0]);
  append(text, " is under the road or its slopes at the distance ");
  append_metres(text, road_.distance(road_.samples.s(sample)));
  append(text, at_start ? ", too close to where the road enters the tile. The edge of the tile cuts the road up to " :
                          ", too close to where the road leaves the tile. The edge of the tile cuts the road from ");
  const double least = road::kLeastRoadBesideGap * kSteps;
  append_metres(text, road_.distance(at_start ? first_ - least : last_ + least));
  append(text, at_start ? ", and behind that there has to be at least 1 m of dry road" :
                          " on, and before that there has to be at least 1 m of dry road");
  append(text, ". So the road or the water has to be moved, or the tile has to end in another place");
  return false;
}

/* The next one along the road. One that is too close to the last one becomes a part of it. */
void Finder::add_stretch(const Stretch &next)
{
  if (stretches_.size() == 0 ||
      road::is_long_enough(next.from - stretches_.last().to, road::kLeastRoadBesideGap))
  {
    stretches_.append(next);
    return;
  }
  Stretch &last = stretches_.last();
  last.to = std::max(last.to, next.to);
  last.level = std::max(last.level, next.level);
}

/* From all samples with water. The levels and heights that were found before stay, as the least ones. */
bool Finder::make_stretches()
{
  const LineSamples &samples = road_.samples;
  const double margin = settings_.margin * kSteps;
  const Vector<Stretch> before = std::move(stretches_);
  stretches_ = Vector<Stretch>();
  for (int i = 0; i < samples.size(); i++) {
    if (wet_[i].sources.size() == 0) {
      continue;
    }
    /* between the dry samples on both sides, at least */
    const double from = samples.s(i) - LineSamples::kGap, to = samples.s(i) + LineSamples::kGap;
    if (from < first_ || to > last_) {
      return refuse_at_edge(i, from < first_);
    }
    add_stretch({std::max(from - margin, first_), std::min(to + margin, last_), wet_[i].level, 0});
  }
  for (Stretch &it : stretches_) {
    for (const Stretch &old : before) {
      if (old.from <= it.to && old.to >= it.from) {
        it.level = std::max(it.level, old.level);
        it.height = std::max(it.height, old.height);
      }
    }
    /* how much lower than the line the lowest lane is */
    double drop = 0;
    for (int i = 0; i < samples.size(); i++) {
      const double s = samples.s(i);
      if (s < it.from || s > it.to) {
        continue;
      }
      for (const curves::Fn1D &height : road_.lanes.heights) {
        drop = std::max(drop, road_.line.heights.eval(s) - height.eval(s));
      }
    }
    it.height = std::max(it.height, it.level + settings_.room + drop / kSteps);
  }
  return true;
}

/* Finds where the edge of the tile stops to cut the road and its slopes. False if a stretch goes too far for that. */
bool Finder::limit_stretches()
{
  const LineSamples &samples = road_.samples;
  const auto is_inside = [&](int i) {
    return tile_.holds(foot_place(i, kRight, feet_[kRight], 0)) && tile_.holds(foot_place(i, kLeft, feet_[kLeft], 0));
  };
  int middle = 0;
  for (int i = 1; i < samples.size(); i++) {
    middle = tile_.depth(samples.line[i].at) > tile_.depth(samples.line[middle].at) ? i : middle;
  }
  if (!is_inside(middle)) {
    return true; /* corridor.fit has the message for such a road */
  }
  int from = middle, to = middle;
  while (from > 0 && is_inside(from - 1)) {
    from--;
  }
  while (to + 1 < samples.size() && is_inside(to + 1)) {
    to++;
  }
  /* a sample more, as the feet of the corridor are a little beside these */
  const double least = road::kLeastRoadBesideGap * kSteps + LineSamples::kGap;
  first_ = std::max(first_, samples.s(from) + least);
  last_ = std::min(last_, samples.s(to) - least);
  return std::all_of(stretches_.begin(), stretches_.end(),
                     [&](const Stretch &it) { return it.from >= first_ && it.to <= last_; });
}

/* How much the road is too low at a place of a stretch, in metres, or 0. At an end there is a wall across the road and
 * its slopes, and between the ends there are only lanes. */
double Finder::missing_at(double s, bool is_end) const
{
  const LineSample line = road_.frame->at(s);
  const double lift = lift_at(s);
  Vector<road::SectionPoint> section;
  const auto add_foot = [&](int side) {
    const double offset = border_offset(edge(side), s) + sign_of(side) * (is_end ? feet_[side].width_at(s) : 0);
    const Place at = line.beside(offset);
    section.append({offset, at.x, at.y, ground_.height(at.x, at.y)});
  };
  add_foot(kRight);
  for (int border = 0; border <= last_border(); border++) {
    const double offset = border_offset(border, s);
    const Place at = line.beside(offset);
    section.append({offset, at.x, at.y, road_.lanes.heights[border].eval(s) + lift - kSlopeLower * kSteps});
  }
  add_foot(kLeft);
  const road::LowestPlace lowest = road::lowest_place(section, ground_, (kWall - kSlopeLower) * kSteps);
  if (lowest.up > 0) {
    return 0;
  }
  const bool on_slope = lowest.strip == 0 || lowest.strip + 2 == int(section.size());
  const double missing = -lowest.up / kSteps;
  return on_slope && is_end ? std::max(missing / std::max(lowest.part, 0.1), kLeastRaise) : missing;
}

/* Makes the stretches higher where the ground is too high for them. True if one is changed. */
bool Finder::raise_stretches()
{
  bool changed = false;
  for (Stretch &it : stretches_) {
    double height = it.height;
    const auto look_at = [&](double s, bool is_end) {
      if (const double missing = missing_at(s, is_end); missing > kEnough) {
        height = std::max(height, raised_.at(road_.distance(s)) + missing);
      }
    };
    look_at(it.from, true);
    look_at(it.to, true);
    for (int i = 0; i < road_.samples.size(); i++) {
      if (const double s = road_.samples.s(i); s > it.from && s < it.to) {
        look_at(s, false);
      }
    }
    changed = changed || height > it.height;
    it.height = height;
  }
  return changed;
}

/* ---- All together ---- */

bool Finder::run(const terrain::Terrain &terrain, const shape::Path &path, const road::Lanes &lanes)
{
  if (!start(terrain, path, lanes)) {
    return false;
  }
  FootSamples least[kSides];
  for (FootSamples &feet : least) {
    feet.width.resize(road_.samples.size());
    std::fill(feet.width.begin(), feet.width.end(), settings_.verge * kSteps);
  }
  bool found = look(least);
  for (int round = 0; round < kMostRounds; round++) {
    if (found && !make_stretches()) {
      return false;
    }
    raise_line();
    find_feet();
    /* if the edge of the tile cuts off a part of a stretch, it is made again too */
    found = look(feet_);
    found = look_at_ends() || found;
    found = !limit_stretches() || found;
    if (!found && !raise_stretches()) {
      found = look_inside();
      if (!found) {
        return true;
      }
    }
  }
  fault_.text = "the stretches over water don't come to an end";
  return false;
}

Vector<OverWater> Finder::over_water() const
{
  Vector<OverWater> out;
  for (const Stretch &it : stretches_) {
    out.append({road_.distance(it.from), road_.distance(it.to), it.level, it.height, 0, 0});
  }
  const double apart = (2 * settings_.margin + road::kLeastRoadBesideGap) * kSteps + 2 * LineSamples::kGap;
  for (int source = 1; source <= int(water_.sources().size()); source++) {
    int count = 0;
    double last = -HUGE_VAL;
    for (int i = 0; i < int(wet_.size()); i++) {
      const Vector<int> &sources = wet_[i].sources;
      if (std::find(sources.begin(), sources.end(), source) == sources.end()) {
        continue;
      }
      const double s = road_.samples.s(i);
      count += s - last >= apart;
      last = s;
      for (int k = 0; k < int(out.size()); k++) {
        if (out[k].source == 0 && s >= stretches_[k].from && s <= stretches_[k].to) {
          out[k].source = source;
          out[k].earlier = count - 1;
        }
      }
    }
  }
  return out;
}

} // namespace

bool find_over_water(const terrain::Terrain &terrain, const Water &water, const shape::Path &path,
                     const road::Lanes &lanes, const CrossingSettings &settings, Vector<OverWater> &out,
                     Vector<HeightRow> &rows, FitFault &fault)
{
  const Shore shore(terrain, water);
  if (shore.is_too_long()) {
    fault.text = "the shore is too long to look for water beside the road";
    return false;
  }
  Finder finder(terrain, water, shore, settings, fault);
  if (!finder.run(terrain, path, lanes)) {
    return false;
  }
  out = finder.over_water();
  rows = finder.take_rows();
  return true;
}

} // namespace ubertopo::water
