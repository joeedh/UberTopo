/* The type `corridor`: its curves, its checks and the TypeFns. */

#include "ubertopo/gen/road/corridor.h"

#include "ubertopo/gen/road/saved_form.h"
#include "ubertopo/gen/terrain/terrain.h"
#include "ubertopo/proc/value/bytes.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

using namespace proc;
using curves::Fn1D;
using curves::attr::PoolRef;
using curves::attr::PoolStore;

/* ---- Its gaps ---- */

bool Corridor::has_gaps() const
{
  return std::any_of(stations.begin(), stations.end(), [](const Station &station) { return station.begins_gap(); });
}

Vector<Gap> Corridor::gaps() const
{
  Vector<Gap> out;
  for (int i = 0; i + 1 < int(stations.size()); i++) {
    if (stations[i].begins_gap()) {
      out.append(Gap{stations[i].key, stations[i].at, stations[i + 1].at});
    }
  }
  return out;
}

/* ---- Its curves ---- */

const char *add_curves(const Corridor &c, PoolStore &store, CorridorCurves &out)
{
  const auto intern = curves::store_interner(store);
  out = CorridorCurves();
  out.line = intern(curves::cesaro2_kind(), c.line);
  /* three surfaces beside each other: the right slope, the lanes, the left slope */
  const int last = int(c.borders.size()) - 1;
  const int ends[3][2] = {{0, 1}, {1, last - 1}, {last - 1, last}};
  for (int part = 0; part < 3; part++) {
    curves::RoadBorders lines;
    for (int i = ends[part][0]; i <= ends[part][1]; i++) {
      lines.borders.append(c.borders[i].offset);
      lines.heights.append(c.borders[i].height);
    }
    curves::RoadBuild made;
    if (const char *error = curves::intern_road(store, intern, out.line, lines, made)) {
      return error;
    }
    (part == 1 ? out.road : out.slopes[part == 0 ? kRight : kLeft]) = made.road;
    for (int i = part == 0 ? 0 : 1; i < int(made.carriers.size()); i++) {
      out.borders.append(made.carriers[i]);
      out.lines.append(made.pcurves[i]);
    }
  }
  return nullptr;
}

/* ---- The saved form ---- */

static const Corridor &as_corridor(const Object &v)
{
  return static_cast<const Corridor &>(v);
}

static void write_corridor(const Corridor &c, ByteWriter &w)
{
  c.line.write(w);
  put_number(w, c.begin);
  w.u32(uint32_t(c.borders.size()));
  for (const Border &b : c.borders) {
    b.offset.write(w);
    b.height.write(w);
    put_number(w, b.enter);
    put_number(w, b.leave);
  }
  w.u32(uint32_t(c.middle));
  for (const StripLane &lane : c.lanes) {
    w.str(view(lane.key));
    w.str(view(lane.lane_class));
    w.str(view(lane.material));
  }
  w.str(view(c.slope_material));
  w.u32(uint32_t(c.stations.size()));
  for (const Station &station : c.stations) {
    w.u8(uint8_t(station.kind));
    w.str(view(station.key));
    w.u32(uint32_t(station.number));
    put_number(w, station.at);
  }
  for (const Vector<double> &tolerances : c.foot_tolerances) {
    for (const double v : tolerances) {
      put_number(w, v);
    }
  }
  for (const Vector<Cut> &end : c.cuts) {
    for (const Cut &cut : end) {
      w.u32(uint32_t(cut.points.size()));
      for (const CutPoint &p : cut.points) {
        for (const double v : {p.x, p.y, p.z, p.s, p.t}) {
          put_number(w, v);
        }
      }
      for (const double v : cut.tolerances) {
        put_number(w, v);
      }
    }
  }
  put_number(w, c.deepest_cut);
  put_number(w, c.highest_fill);
  w.u64(c.terrain.hi);
  w.u64(c.terrain.lo);
  /* A road without gaps is written as it was before there were any, so its hash stays. */
  if (c.has_gaps()) {
    w.str(view(c.wall_material));
  }
}

/* Reads what write_corridor() wrote. Whether the numbers fit together is checked afterwards. */
static bool read_parts(ByteReader &r, Corridor &c)
{
  const curves::attr::PoolReadLimits limits;
  if (!curves::Cesaro2::read(r, c.line, limits)) {
    return false;
  }
  c.begin = read_number(r);
  const int borders = read_count(r, 2 * sizeof(double));
  for (int i = 0; i < borders; i++) {
    Border b;
    if (!Fn1D::read(r, b.offset) || !Fn1D::read(r, b.height)) {
      return false;
    }
    b.enter = read_number(r);
    b.leave = read_number(r);
    c.borders.append(std::move(b));
  }
  const uint32_t middle = r.u32();
  if (middle > uint32_t(borders)) {
    return false;
  }
  c.middle = int(middle);
  for (int i = 0; i + 3 < borders; i++) {
    StripLane lane;
    lane.key = make_string(r.str());
    lane.lane_class = make_string(r.str());
    lane.material = make_string(r.str());
    c.lanes.append(std::move(lane));
  }
  c.slope_material = make_string(r.str());
  const int stations = read_count(r, 1 + sizeof(uint64_t) + sizeof(uint32_t) + sizeof(double));
  for (int i = 0; i < stations; i++) {
    Station station;
    const uint8_t kind = r.u8();
    station.kind = Station::Kind(kind);
    station.key = make_string(r.str());
    const uint32_t number = r.u32();
    station.number = int(number);
    station.at = read_number(r);
    if (kind > uint8_t(Station::Kind::Gap) || number > 0x7fffffff) {
      return false;
    }
    c.stations.append(std::move(station));
  }
  for (Vector<double> &tolerances : c.foot_tolerances) {
    for (int i = 0; i <= stations && !r.failed(); i++) {
      tolerances.append(read_number(r));
    }
  }
  for (Vector<Cut> &end : c.cuts) {
    for (int strip = 0; strip + 1 < borders; strip++) {
      Cut cut;
      const int points = read_count(r, 5 * sizeof(double));
      for (int i = 0; i < points; i++) {
        CutPoint p;
        for (double *v : {&p.x, &p.y, &p.z, &p.s, &p.t}) {
          *v = read_number(r);
        }
        cut.points.append(p);
      }
      for (int i = 0; i + 1 < points; i++) {
        cut.tolerances.append(read_number(r));
      }
      end.append(std::move(cut));
    }
  }
  c.deepest_cut = read_number(r);
  c.highest_fill = read_number(r);
  c.terrain.hi = r.u64();
  c.terrain.lo = r.u64();
  if (c.has_gaps()) {
    c.wall_material = make_string(r.str());
  }
  return !r.failed() && r.remaining() == 0;
}

/* Whether each gap has its two stations, a key of its own, and road beside it. @p first and @p last are where the road
 * begins and ends in the tile. */
static const char *check_gaps(const Corridor &c, double first, double last)
{
  Vector<std::string_view> keys;
  double before = first;
  for (int i = 0; i < int(c.stations.size()); i++) {
    const Station &from = c.stations[i];
    if (from.kind != Station::Kind::Gap) {
      continue;
    }
    if (!from.begins_gap() || i + 1 == int(c.stations.size())) {
      return "a gap has only one end";
    }
    const Station &to = c.stations[++i];
    if (to.kind != Station::Kind::Gap || to.number != 1 || view(to.key) != view(from.key)) {
      return "a gap has only one end";
    }
    if (!is_long_enough(to.at - from.at, kLeastGapLength) || !is_long_enough(from.at - before, kLeastRoadBesideGap)) {
      return "a gap is too short, or too close to the edge of the tile or to another one";
    }
    before = to.at;
    keys.append(view(from.key));
  }
  if (keys.size() > 0 && !is_long_enough(last - before, kLeastRoadBesideGap)) {
    return "a gap is too close to the edge of the tile";
  }
  std::sort(keys.begin(), keys.end());
  if (std::adjacent_find(keys.begin(), keys.end()) != keys.end() || (keys.size() > 0 && keys[0].empty())) {
    return "two gaps have the same key, or one has none";
  }
  return nullptr;
}

/* Whether a value from anywhere is one that the faces can be made from without a look at each number again. What is
 * missing is whether the feet lie on the ground, which the check of a body finds. */
static const char *check_corridor(const Corridor &c)
{
  const auto is_tolerance = [](double v) { return is_plain(v) && v >= 0 && v <= kMostTolerance; };
  const int count = int(c.borders.size());
  if (count < 4 || count > kMostLanes + 3 || c.middle < 1 || c.middle > count - 2) {
    return "it has a wrong number of lanes";
  }
  if (!is_plain(c.begin) || c.begin < 0 || c.begin > c.line.length()) {
    return "its curve begins nowhere";
  }
  const double lo = c.borders[0].offset.lo(), hi = c.borders[0].offset.hi();
  double first = lo, last = hi;
  for (const Border &b : c.borders) {
    if (b.offset.lo() != lo || b.offset.hi() != hi || !is_plain(b.enter) || !is_plain(b.leave) ||
        !(lo <= b.enter && b.enter < b.leave && b.leave <= hi))
    {
      return "a border doesn't cross the tile";
    }
    first = std::max(first, b.enter);
    last = std::min(last, b.leave);
  }
  for (int i = 0; i < int(c.stations.size()); i++) {
    const Station &station = c.stations[i];
    if (!is_plain(station.at) || !(station.at > (i > 0 ? c.stations[i - 1].at : first) && station.at < last)) {
      return "its stations aren't in their order";
    }
    if (station.kind == Station::Kind::Start && (station.key.size() > 0 || station.number == 0)) {
      return "a station has a wrong name";
    }
  }
  if (const char *error = check_gaps(c, first, last)) {
    return error;
  }
  for (const Vector<double> &tolerances : c.foot_tolerances) {
    if (!std::all_of(tolerances.begin(), tolerances.end(), is_tolerance)) {
      return "a tolerance of a slope is wrong";
    }
  }
  constexpr double kMost = terrain::kMostMetres * terrain::kSteps;
  for (const Vector<Cut> &end : c.cuts) {
    for (int strip = 0; strip < int(end.size()); strip++) {
      const Cut &cut = end[strip];
      if (cut.points.size() < 2 || !std::all_of(cut.tolerances.begin(), cut.tolerances.end(), is_tolerance)) {
        return "a cut at the edge of the tile is wrong";
      }
      for (const CutPoint &p : cut.points) {
        for (const double v : {p.x, p.y, p.z}) {
          if (!is_plain(v) || std::fabs(v) > kMost || std::floor(v) != v) {
            return "a point at the edge of the tile isn't on the grid";
          }
        }
        if (!is_plain(p.s) || !is_plain(p.t) || p.s < lo || p.s > hi) {
          return "a point at the edge of the tile isn't on the road";
        }
      }
      if (strip > 0) {
        const Vector<CutPoint> &before = end[strip - 1].points;
        const CutPoint &a = before[int(before.size()) - 1], &b = cut.points[0];
        if (a.x != b.x || a.y != b.y || a.z != b.z) {
          return "the cuts at the edge of the tile don't meet";
        }
      }
    }
  }
  if (!is_plain(c.deepest_cut) || !is_plain(c.highest_fill) || c.deepest_cut < 0 || c.highest_fill < 0) {
    return "its largest heights are wrong";
  }
  return nullptr;
}

static ObjectPtr read_corridor(const ReadContext &, std::string_view bytes, string &why)
{
  ByteReader r(bytes.data(), bytes.size());
  Corridor c;
  if (!read_parts(r, c)) {
    why = "a corridor is cut off, or a curve in it is wrong";
    return ObjectPtr();
  }
  const char *error = check_corridor(c);
  if (!error) {
    PoolStore store;
    curves::register_pools(store);
    CorridorCurves unused;
    error = add_curves(c, store, unused);
  }
  if (error) {
    why = "a corridor is wrong: ";
    append(why, error);
    return ObjectPtr();
  }
  return make_object(std::move(c));
}

/* ---- The functions ---- */

static int64_t bytes_of(const Fn1D &f)
{
  return heap_bytes(f.breaks) + heap_bytes(f.pieces);
}

static int64_t corridor_bytes(const Object &v)
{
  const Corridor &c = as_corridor(v);
  int64_t sum = kBlockBytes + int64_t(sizeof(Corridor)) + heap_bytes(c.borders) + heap_bytes(c.lanes) +
                heap_bytes(c.stations) + heap_bytes(c.slope_material) + heap_bytes(c.wall_material);
  /* each piece has two polynomials of the degree 31 */
  sum += heap_bytes(c.line.pieces) + int64_t(c.line.pieces.size()) * 2 * (kBlockBytes + 40 * int64_t(sizeof(double))) +
         heap_bytes(c.line.segs) + heap_bytes(c.line.theta) + heap_bytes(c.line.pa) + heap_bytes(c.line.pb);
  for (const Border &b : c.borders) {
    sum += bytes_of(b.offset) + bytes_of(b.height);
  }
  for (const StripLane &lane : c.lanes) {
    sum += heap_bytes(lane.key) + heap_bytes(lane.lane_class) + heap_bytes(lane.material);
  }
  for (const Station &station : c.stations) {
    sum += heap_bytes(station.key);
  }
  for (int i = 0; i < 2; i++) {
    sum += heap_bytes(c.foot_tolerances[i]) + heap_bytes(c.cuts[i]);
    for (const Cut &cut : c.cuts[i]) {
      sum += heap_bytes(cut.points) + heap_bytes(cut.tolerances);
    }
  }
  return sum;
}

TypeFns corridor_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) { hash_written(as_corridor(v), write_corridor, h); };
  f.ids = [](const Object &, IdList &) {};
  f.rename = [](const Object &v, const IdMap &, string &) { return make_object(Corridor(as_corridor(v))); };
  f.write = [](const Object &v, string &out) { append_written(as_corridor(v), write_corridor, out); };
  f.read = read_corridor;
  f.bytes = corridor_bytes;
  return f;
}

} // namespace ubertopo::road
