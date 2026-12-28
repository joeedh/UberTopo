/* The ops terrain.level and terrain.level_along: their inputs, what they refuse, and the bed of a line. level.cc moves
 * the ground. */

#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/gen/terrain/level.h"

#include "ubertopo/proc/nodes/place/placement.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::terrain {

using namespace proc;
using shape::Measured;
using shape::Path;

/* ---- What both ops share ---- */

static SampleGrid grid_of(const Terrain &terrain)
{
  return {terrain.rows(), terrain.columns(), terrain.spacing()};
}

static Vector<double> metres_of(const Terrain &terrain)
{
  Vector<double> out;
  for (const double v : terrain.field().z) {
    out.append(v / kSteps); /* exact */
  }
  return out;
}

/* The new ground, and how far it is below and above the old one at most. */
static void give_ground(OpCall &call, const Terrain &was, const Vector<double> &heights)
{
  double cut = 0, fill = 0;
  for (int i = 0; i < int(heights.size()); i++) {
    const double up = heights[i] - was.field().z[i] / kSteps;
    fill = std::max(fill, up);
    cut = std::max(cut, 0 - up);
  }
  string why;
  ObjectPtr made = make_terrain(was.rows(), was.columns(), heights.data(), was.spacing(), was.margin(), why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
  call.give_number(1, cut);
  call.give_number(2, fill);
}

static bool needs_more_than_0(OpCall &call, int input, const char *what)
{
  if (call.number(input) > 0) {
    return true;
  }
  string message = op_says(call) + "the ";
  append(message, what);
  append(message, " is ");
  append_float(message, call.number(input));
  append(message, ", but has to be more than 0");
  call.fail(std::move(message), input);
  return false;
}

/* `with a slope of 0.81 they would` */
static void append_slope_that_does(string &out, double needed)
{
  append(out, "A slope of ");
  append_float(out, slope_that_does(needed));
  append(out, " would do");
}

/* ---- Places ---- */

/* A level place, from a row. */
struct Place {
  Rectangle area;
  double height = 0;
};

struct Places {
  Placements rows;
  Vector<Place> all;
  /* null if the rows have no keys */
  const Cells *keys = nullptr;

  /** `"store"`, or `row 3 (id …)`. */
  void append_name(string &out, int place) const
  {
    keys ? append_excerpt(out, keys->text(place)) : append_row(out, *rows.items->ids(), place);
  }
  /** Of two places that would both do for a message, the one that doesn't depend on the order of the rows. */
  bool comes_first(int a, int b) const
  {
    return rows.id(a) < rows.id(b);
  }
};

/* A frame that leans by more than this isn't level. The angle is a tenth of a second of arc. */
constexpr double kLevel = 5e-7;

/* Reads the frames of @p input, and the columns of widths and depths that follow it. */
static bool read_places(OpCall &call, int input, const SampleGrid &grid, Places &out)
{
  out.rows = read_placements(call, input, PlacementRows::FramesOnly);
  if (!out.rows) {
    return false;
  }
  const IdArray &ids = *out.rows.items->ids();
  const Cells *keys = out.rows.items->find("key");
  out.keys = keys && keys->type() == CellType::String ? keys : nullptr;
  const Cells *sizes[2];
  RowMap at[2];
  for (int i = 0; i < 2; i++) {
    const int column = input + 1 + i;
    if (!needs_numbers(call, column) || !match_column(call, ids, input, column, false, at[i])) {
      return false;
    }
    sizes[i] = &call.object<ColumnValues>(column).cells();
  }
  const double half_x = (grid.columns - 1) / 2.0 * grid.spacing, half_y = (grid.rows - 1) / 2.0 * grid.spacing;
  for (int row = 0; row < out.rows.size(); row++) {
    const auto refuse = [&](std::string_view what, int blamed) {
      string message = op_says(call) + "the place ";
      out.append_name(message, row);
      append(message, what);
      call.fail(std::move(message), blamed);
      return false;
    };
    double half[2];
    for (int i = 0; i < 2; i++) {
      const double size = sizes[i]->as_float(at[i][row]);
      if (!(size > 0)) {
        string what(i == 0 ? " has the width " : " has the depth ");
        append_float(what, size);
        append(what, ", but it has to be more than 0");
        return refuse(view(what), input + 1 + i);
      }
      half[i] = size / 2;
    }
    const Frame frame = out.rows.frame(row);
    const FrameMatrix m = matrix_of(frame);
    if (!(m.m[2][2] > 0 && std::fabs(m.m[2][0]) < kLevel && std::fabs(m.m[2][1]) < kLevel)) {
      return refuse(" isn't level: its frame leans", input);
    }
    const double x = m.m[0][0], y = m.m[1][0], length = std::sqrt(x * x + y * y);
    const Place place{{frame.at[0], frame.at[1], x / length, y / length, half[0], half[1]}, frame.at[2]};
    if (box_distance(place.area, 0, 0, half_x, half_y) > 0) {
      string what(" is outside the samples of the terrain, which go to ");
      append_float(what, half_x);
      append(what, " and ");
      append_float(what, half_y);
      append(what, " m on both sides of the middle");
      return refuse(view(what), input);
    }
    out.all.append(place);
  }
  return true;
}

/* For each sample that a place needs, calls @p use(sample). */
template <typename Use> static void each_sample(const SampleGrid &grid, const Rectangle &area, double beyond, Use &&use)
{
  const SampleRange near = samples_near(grid, area, beyond);
  for (int row = near.row0; row <= near.row1; row++) {
    for (int column = near.column0; column <= near.column1; column++) {
      if (sample_touches(grid, area, row, column, beyond)) {
        use(row * grid.columns + column);
      }
    }
  }
}

/* Which place needs each sample, or -1. */
struct Owners {
  Vector<int> place;
  /* A sample that two places need at different heights: the one where these differ most. */
  int sample = -1, other = -1;
};

static Owners find_owners(const SampleGrid &grid, const Places &places)
{
  Owners out;
  out.place.resize(grid.size());
  std::fill(out.place.begin(), out.place.end(), -1);
  /* The lowest and the highest place of each sample, and of equally high ones the first by its id. */
  Vector<int> high = out.place;
  const auto takes_over = [&](int place, int from, bool down) {
    if (from < 0) {
      return true;
    }
    const double a = places.all[place].height, b = places.all[from].height;
    return a != b ? (a < b) == down : places.comes_first(place, from);
  };
  for (int place = 0; place < int(places.all.size()); place++) {
    each_sample(grid, places.all[place].area, 0, [&](int sample) {
      if (takes_over(place, out.place[sample], true)) {
        out.place[sample] = place;
      }
      if (takes_over(place, high[sample], false)) {
        high[sample] = place;
      }
    });
  }
  double most = 0;
  for (int i = 0; i < grid.size(); i++) {
    if (out.place[i] >= 0) {
      const double apart = places.all[high[i]].height - places.all[out.place[i]].height;
      if (apart > most) {
        most = apart;
        out.sample = i;
        out.other = high[i];
      }
    }
  }
  return out;
}

/* `With samples every 2 m, the ground is level up to 4 m around a place.` */
static void append_reach(string &out, const SampleGrid &grid)
{
  append(out, "With a sample every ");
  append_metres(out, grid.spacing);
  append(out, ", the samples up to ");
  append_metres(out, 2 * grid.spacing);
  append(out, " beside a place have its height");
}

static double distance_of(const SampleGrid &grid, int a, int b)
{
  const double x = a % grid.columns - b % grid.columns, y = a / grid.columns - b / grid.columns;
  return std::sqrt(x * x + y * y) * grid.spacing;
}

/* ---- terrain.level ---- */

void terrain_level(OpCall &call)
{
  constexpr int kTerrain = 0, kPlaces = 1, kSlope = 4;
  const Terrain &terrain = call.object<Terrain>(kTerrain);
  const SampleGrid grid = grid_of(terrain);
  Places places;
  if (!needs_more_than_0(call, kSlope, "slope") || !read_places(call, kPlaces, grid, places)) {
    return;
  }
  const Owners owners = find_owners(grid, places);
  if (owners.sample >= 0) {
    const int low = owners.place[owners.sample], high = owners.other;
    string message = op_says(call) + "the places ";
    places.append_name(message, low);
    append(message, " and ");
    places.append_name(message, high);
    append(message, " need the same ground, but at different heights: ");
    append_metres(message, places.all[low].height);
    append(message, " and ");
    append_metres(message, places.all[high].height);
    append(message, ". No slope would do. ");
    append_reach(message, grid);
    return call.fail(std::move(message), kPlaces);
  }
  Vector<FixedSample> fixed;
  for (int i = 0; i < grid.size(); i++) {
    if (owners.place[i] >= 0) {
      fixed.append({i, places.all[owners.place[i]].height});
    }
  }
  Vector<double> heights = metres_of(terrain);
  SteepPair steep;
  if (!lead_to_fixed(grid, fixed, call.number(kSlope), heights, steep)) {
    const int low = owners.place[steep.low], high = owners.place[steep.high];
    string message = op_says(call) + "the places ";
    places.append_name(message, low);
    append(message, " and ");
    places.append_name(message, high);
    append(message, " are too close together for a slope of ");
    append_float(message, call.number(kSlope));
    append(message, ": there are ");
    append_metres(message, places.all[high].height - places.all[low].height);
    append(message, " of height to climb within ");
    append_metres(message, distance_of(grid, steep.low, steep.high));
    append(message, ". ");
    append_slope_that_does(message, steep.slope);
    return call.fail(std::move(message), kSlope);
  }
  give_ground(call, terrain, heights);
}

/* ---- The bed of a line ---- */

/* A bend is taken as straight pieces of at most this many metres. At a radius of 10 m they are 3 mm off. */
constexpr double kPiece = 0.5;
/* A line that passes over a kept place may differ this much from its height, in metres. A line that was laid on the
 * ground differs a little, because it is straight between two points. */
constexpr double kSameHeight = 0.1;
/* The ground at a kept place may differ this much from the place's height, in metres. If the height comes from
 * ground.height, it is calculated from 16 samples and rounded. */
constexpr double kRounding = 1e-9;

/* A straight piece of a run, from one part of it to another. */
struct Piece {
  int run = 0;
  double from = 0, to = 1;
  Rectangle line;
};

static Vector<Piece> pieces_of(const Measured &along)
{
  Vector<Piece> out;
  for (int run = 0; run < along.runs(); run++) {
    const int count = along.curve(run) ? int(std::ceil(along.length(run) / kPiece)) : 1;
    Frame a = along.on_run(run, 0);
    for (int i = 1; i <= count; i++) {
      const Frame b = along.on_run(run, i == count ? 1 : double(i) / count);
      const double x = b.at[0] - a.at[0], y = b.at[1] - a.at[1], length = std::sqrt(x * x + y * y);
      if (length > 0) {
        out.append({run, double(i - 1) / count, i == count ? 1 : double(i) / count,
                    {(a.at[0] + b.at[0]) / 2, (a.at[1] + b.at[1]) / 2, x / length, y / length, length / 2, 0}});
        a = b;
      }
    }
  }
  return out;
}

/* What the bed says about a sample: its height, and which place of the line that is from, as a distance from the start.
 * Below 0 the bed doesn't need the sample. */
struct Bed {
  Vector<double> height, at;
};

static Bed find_bed(const SampleGrid &grid, const Measured &along, const Vector<Piece> &pieces, double half_width,
                    double above)
{
  struct Nearest {
    double distance = HUGE_VAL, part = 0;
    int run = -1;
    bool touched = false;
  };
  Vector<Nearest> nearest;
  nearest.resize(grid.size());
  std::fill(nearest.begin(), nearest.end(), Nearest());
  /* The nearest place of the line can be on a piece whose own width doesn't touch the sample. The samples that are
   * touched at all lie less than this far from the line. */
  const double far = half_width + 2 * grid.spacing;
  for (const Piece &piece : pieces) {
    const Rectangle &line = piece.line;
    const SampleRange range = samples_near(grid, line, far);
    for (int row = range.row0; row <= range.row1; row++) {
      for (int column = range.column0; column <= range.column1; column++) {
        Nearest &n = nearest[row * grid.columns + column];
        const double x = grid.x(column) - line.x, y = grid.y(row) - line.y;
        const double on = std::clamp(x * line.ux + y * line.uy, -line.half_length, line.half_length);
        const double dx = x - on * line.ux, dy = y - on * line.uy, distance = dx * dx + dy * dy;
        /* of two equally near places the first one counts */
        if (distance < n.distance) {
          n.distance = distance;
          n.run = piece.run;
          n.part = piece.from + (piece.to - piece.from) * ((on + line.half_length) / (2 * line.half_length));
        }
        n.touched = n.touched || sample_touches(grid, line, row, column, half_width);
      }
    }
  }
  Bed bed;
  for (const Nearest &n : nearest) {
    bed.height.append(n.touched ? along.on_run(n.run, n.part).at[2] - above : 0);
    bed.at.append(n.touched ? along.start(n.run) + along.length(n.run) * n.part : -1);
  }
  return bed;
}

/* ---- The line and the kept places ---- */

/* Whether the bed's width at a place of the line overlaps the rectangle. The line goes along x there. */
static bool crosses(const Rectangle &r, const Frame &place, double half_width)
{
  const FrameMatrix m = matrix_of(place);
  const Rectangle across{place.at[0], place.at[1], 0 - m.m[1][0], m.m[0][0], half_width, 0};
  /* both in the space of the rectangle, as a box around the origin */
  const double x = across.x - r.x, y = across.y - r.y;
  const Rectangle seen{x * r.ux + y * r.uy, y * r.ux - x * r.uy, across.ux * r.ux + across.uy * r.uy,
                       across.uy * r.ux - across.ux * r.uy, half_width, 0};
  return box_overlaps(seen, 0, 0, r.half_length, r.half_width);
}

/* Where the line passes over a place, or leads to it: rising distances from the start. False if the heights differ
 * there; then the call has failed. */
static bool find_visits(OpCall &call, int input, const Measured &along, const Places &places, int place,
                        double half_width, double above, Vector<double> &visits)
{
  const Place &p = places.all[place];
  const double step = std::min(kPiece, half_width / 2);
  double worst = kSameHeight, worst_at = -1, height = 0;
  const auto visit = [&](double at, const Frame &frame) {
    visits.append(at);
    const double off = std::fabs(frame.at[2] - above - p.height);
    if (off > worst) {
      worst = off;
      worst_at = at;
      height = frame.at[2] - above;
    }
  };
  const double length = along.length();
  const double reach = std::sqrt(p.area.half_length * p.area.half_length + p.area.half_width * p.area.half_width) +
                       half_width;
  for (double at = 0; at <= length;) {
    const Frame frame = along.at_distance(at);
    const double x = frame.at[0] - p.area.x, y = frame.at[1] - p.area.y, away = std::sqrt(x * x + y * y) - reach;
    /* the bed ends in half a circle */
    const bool end = !along.path.closed() && (at == 0 || at == length);
    if (away < 0 && (crosses(p.area, frame, half_width) ||
                     (end && box_distance(p.area, frame.at[0], frame.at[1], 0, 0) < half_width)))
    {
      visit(at, frame);
    }
    if (at == length) {
      break;
    }
    /* the line needs at least that long to come near */
    at = std::min(length, at + std::max(step, away));
  }
  if (worst_at < 0) {
    return true;
  }
  string message = op_says(call) + "the line passes over the place ";
  places.append_name(message, place);
  append(message, " at the distance ");
  append_metres(message, worst_at);
  append(message, ". There its bed is at the height ");
  append_metres(message, height);
  append(message, ", but the place is at ");
  append_metres(message, p.height);
  append(message, ". A line can only cross a place that is kept at the same height");
  call.fail(std::move(message), input);
  return false;
}

/* ---- terrain.level_along ---- */

namespace {

struct Along {
  enum : int { kTerrain, kCurve, kWidth, kSlope, kAbove, kKeep, kKeepWidths, kKeepDepths };
  OpCall &call;
  const Terrain &terrain;
  const SampleGrid grid;
  const Measured along;
  const double half_width, slope, above;
  Places kept;
  Owners owners;
  Bed bed;

  explicit Along(OpCall &c)
      : call(c), terrain(c.object<Terrain>(kTerrain)), grid(grid_of(terrain)), along(c.object<Path>(kCurve)),
        half_width(c.number(kWidth) / 2), slope(c.number(kSlope)), above(c.number(kAbove))
  {
  }

  /* The kept places, which have to be level already. */
  bool read_kept()
  {
    const int given = int(call.given(kKeep)) + int(call.given(kKeepWidths)) + int(call.given(kKeepDepths));
    if (given == 0) {
      return true;
    }
    if (given < 3) {
      call.fail(op_says(call) + "keep, keep_widths and keep_depths belong together, but only some of them are linked",
                call.given(kKeep) ? call.given(kKeepWidths) ? kKeepDepths : kKeepWidths : kKeep);
      return false;
    }
    if (!read_places(call, kKeep, grid, kept)) {
      return false;
    }
    owners = find_owners(grid, kept);
    /* two places that need one sample at different heights */
    int wrong = owners.other;
    if (wrong >= 0 && kept.all[wrong].height - kept.all[owners.place[owners.sample]].height <= kRounding) {
      wrong = -1;
    }
    double most = kRounding;
    for (int i = 0; i < grid.size() && wrong < 0; i++) {
      const int place = owners.place[i];
      if (place >= 0) {
        const double off = std::fabs(terrain.field().z[i] / kSteps - kept.all[place].height);
        if (off > most) {
          most = off;
        }
      }
    }
    for (int i = 0; i < grid.size() && wrong < 0 && most > kRounding; i++) {
      const int place = owners.place[i];
      if (place >= 0 && std::fabs(terrain.field().z[i] / kSteps - kept.all[place].height) == most) {
        wrong = place;
      }
    }
    if (wrong < 0) {
      return true;
    }
    string message = op_says(call) + "the ground isn't level at the place ";
    kept.append_name(message, wrong);
    append(message, ", so there is nothing to keep. terrain.level has to come first, with the same places and sizes");
    call.fail(std::move(message), kKeep);
    return false;
  }

  /* Whether the bed and the kept places agree wherever both need a sample. */
  bool check_shared()
  {
    /* Where the line leads to a place, the bed gives way to the level ground around it, which is wider than the place.
     * Elsewhere the two can only share samples at the same height. */
    const double give_way = half_width + 3 * grid.spacing;
    Vector<Vector<double>> visits;
    for (int place = 0; place < int(kept.all.size()); place++) {
      visits.append(Vector<double>());
      if (!find_visits(call, kCurve, along, kept, place, half_width, above, visits.last())) {
        return false;
      }
    }
    double most = kSameHeight;
    int worst = -1;
    for (int i = 0; i < grid.size(); i++) {
      if (bed.at[i] < 0 || owners.place.size() == 0 || owners.place[i] < 0) {
        continue;
      }
      const double off = std::fabs(bed.height[i] - kept.all[owners.place[i]].height);
      if (off > most && !is_near(visits[owners.place[i]], bed.at[i], give_way)) {
        most = off;
        worst = i;
      }
    }
    if (worst < 0) {
      return true;
    }
    const int place = owners.place[worst];
    string message = op_says(call) + "the line passes too close to the place ";
    kept.append_name(message, place);
    append(message, " at the distance ");
    append_metres(message, bed.at[worst]);
    append(message, ". Both need the ground between them, the bed at the height ");
    append_metres(message, bed.height[worst]);
    append(message, " and the place at ");
    append_metres(message, kept.all[place].height);
    append(message, ". No slope would do. ");
    append_reach(message, grid);
    call.fail(std::move(message), kCurve);
    return false;
  }

  bool is_near(const Vector<double> &visits, double at, double most) const
  {
    for (const double v : visits) {
      const double apart = std::fabs(v - at);
      if (std::min(apart, along.path.closed() ? along.length() - apart : apart) <= most) {
        return true;
      }
    }
    return false;
  }

  void fail_steep(const SteepPair &steep)
  {
    const auto place = [&](int sample) { return owners.place.size() > 0 ? owners.place[sample] : -1; };
    const int low = place(steep.low), high = place(steep.high);
    const double height[2] = {low < 0 ? bed.height[steep.low] : kept.all[low].height,
                              high < 0 ? bed.height[steep.high] : kept.all[high].height};
    string message = op_says(call);
    if (low < 0 && high < 0) {
      const double a = bed.at[steep.low], b = bed.at[steep.high];
      append(message, "the line comes too close to itself, or climbs too steeply, for a slope of ");
      append_float(message, slope);
      append(message, ": between its distances ");
      append_metres(message, std::min(a, b));
      append(message, " and ");
      append_metres(message, std::max(a, b));
    }
    else {
      append(message, "the line passes too close to the place ");
      kept.append_name(message, low < 0 ? high : low);
      append(message, " for a slope of ");
      append_float(message, slope);
      append(message, ": at its distance ");
      append_metres(message, bed.at[low < 0 ? steep.low : steep.high]);
    }
    append(message, " there are ");
    append_metres(message, height[1] - height[0]);
    append(message, " of height to climb within ");
    append_metres(message, distance_of(grid, steep.low, steep.high));
    append(message, ". ");
    append_slope_that_does(message, steep.slope);
    call.fail(std::move(message), kSlope);
  }

  void run()
  {
    if (!needs_more_than_0(call, kWidth, "width") || !needs_more_than_0(call, kSlope, "slope") || !read_kept()) {
      return;
    }
    bed = find_bed(grid, along, pieces_of(along), half_width, above);
    if (!check_shared()) {
      return;
    }
    Vector<double> heights = metres_of(terrain);
    Vector<FixedSample> fixed;
    bool any = false;
    for (int i = 0; i < grid.size(); i++) {
      if (owners.place.size() > 0 && owners.place[i] >= 0) {
        fixed.append({i, heights[i], false});
      }
      else if (bed.at[i] >= 0) {
        fixed.append({i, bed.height[i]});
      }
      any = any || bed.at[i] >= 0;
    }
    if (!any) {
      return call.fail(op_says(call) + "the line doesn't come near the samples of the terrain", kCurve);
    }
    SteepPair steep;
    if (!lead_to_fixed(grid, fixed, slope, heights, steep)) {
      return fail_steep(steep);
    }
    give_ground(call, terrain, heights);
  }
};

} // namespace

void terrain_level_along(OpCall &call)
{
  Along(call).run();
}

} // namespace ubertopo::terrain
