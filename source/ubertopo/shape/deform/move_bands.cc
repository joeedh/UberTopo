/* The order of the operations is part of the result, so a change of it changes hashes. */

#include "ubertopo/shape/deform/move_bands.h"

#include "ubertopo/geom/cdt/cdt.h"
#include "ubertopo/ops/diagonals.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

namespace {

/* A piece whose points are at most that far from the plane through their middle stays whole, as in sweep.cc. */
constexpr double kMostBent = 1 * kStep;

/* A face of the result. */
struct Made {
  int piece;
  /* the piece's own ones, or a triangle */
  FaceLoops loops;
  bool is_triangle;
};

struct Mover {
  OpCall &call;
  const Shape &s;
  const Bands &bands;
  const BandFormula formula;
  BandCuts cuts;
  Vector<StepPoint, 1> places; /* by point: after the move */
  Vector<Made, 1> made;
  Vector<int> made_of; /* by face of the shape: how many faces it becomes */

  bool fail(const string &message)
  {
    call.fail(op_says(call) + message);
    return false;
  }
  bool is_flat_at(const BandCuts::Piece &piece, double angle) const;
  bool is_flat(const BandCuts::Piece &piece) const;
  bool divide();
  int face_with(int point, int other) const;
  bool add_places();
  bool check_places();
  bool check_areas();
  ObjectPtr finish();
};

} // namespace

double automatic_bands(double degrees)
{
  constexpr double kChosenBandDegrees = 10;
  return std::max(1.0, std::ceil(std::fabs(degrees) / kChosenBandDegrees - 1e-6));
}

bool check_bands(OpCall &call, const Bands &bands)
{
  const auto fail = [&](const string &what) {
    call.fail(op_says(call) + what);
    return false;
  };
  string message;
  if (!std::isfinite(bands.length) || !std::isfinite(bands.degrees) || !is_finite(bands.axis)) {
    return fail("the axis, the length and the angle must be finite numbers");
  }
  if (!(bands.length > 0)) {
    append(message, "the length is ");
    append_float(message, bands.length);
    append(message, " m, but it must be above 0");
    return fail(message);
  }
  if (bands.count < 1 || bands.count > kMostBands) {
    append_int(message, bands.count);
    append(message, " bands, but there can be 1 to ");
    append_int(message, kMostBands);
    return fail(message);
  }
  const double needed = std::fabs(bands.degrees) / kMostBandDegrees - 1e-6;
  if (needed > bands.count) {
    append_int(message, bands.count);
    append(message, bands.count == 1 ? " band for " : " bands for ");
    append_float(message, bands.degrees);
    append(message, bands.count == 1 ? " degrees is too few" : " degrees are too few");
    append(message, ": 45 degrees in a band is the most");
    if (needed <= kMostBands) {
      append(message, ", so use at least ");
      append_int(message, int64_t(std::ceil(needed)));
      append(message, automatic_bands(bands.degrees) <= kMostBands ? ", or 0 to let the op choose" : "");
    }
    return fail(message);
  }
  if (!(bands.length / bands.count > 2 * kOnCut)) {
    append(message, "the bands would be ");
    append_float(message, bands.length / bands.count);
    append(message, " m wide, which is too narrow; use fewer bands or a greater extent");
    return fail(message);
  }
  return true;
}

/* ---- Which pieces stay whole ---- */

/* The place between two cuts: on the straight line between where the formula puts it at both. */
static double3 between(BandFormula formula, const double3 &p, double low, double high, double length, double angle)
{
  const double part = (p[2] - low) / (high - low);
  const double3 a = formula(double3(p[0], p[1], low), length, angle);
  const double3 b = formula(double3(p[0], p[1], high), length, angle);
  return double3(a[0] + part * (b[0] - a[0]), a[1] + part * (b[1] - a[1]), a[2] + part * (b[2] - a[2]));
}

/* Whether a piece would still be flat if only its band turned, by that angle. A piece outside the bands is tested with
 * the nearest one: it moves as it is, but its corners near the cut follow their own height. */
bool Mover::is_flat_at(const BandCuts::Piece &piece, double angle) const
{
  const int band = std::clamp(piece.band, 0, bands.count - 1);
  const double width = bands.length / bands.count;
  Vector<double3> moved;
  for (const Vector<int> &loop : piece.loops) {
    for (const int point : loop) {
      const BandCuts::Point &from = cuts.points()[point];
      const double3 p(from.local[0], from.local[1], from.local[2] - cuts.cut_at(band));
      const bool on_line = from.level % 2 == 0 && piece.band == band;
      moved.append(on_line ? between(formula, p, 0, width, width, angle) : formula(p, width, angle));
    }
  }
  const auto from_first = [&](int i) {
    return double3(moved[i][0] - moved[0][0], moved[i][1] - moved[0][1], moved[i][2] - moved[0][2]);
  };
  double3 normal(0, 0, 0);
  for (int i = 1; i + 1 < int(piece.loops[0].size()); i++) {
    const double3 a = from_first(i), b = from_first(i + 1);
    normal[0] += a[1] * b[2] - a[2] * b[1];
    normal[1] += a[2] * b[0] - a[0] * b[2];
    normal[2] += a[0] * b[1] - a[1] * b[0];
  }
  const double size = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
  double low = 0, high = 0;
  for (int i = 1; i < int(moved.size()); i++) {
    const double3 p = from_first(i);
    const double height = p[0] * normal[0] + p[1] * normal[1] + p[2] * normal[2];
    low = std::min(low, height);
    high = std::max(high, height);
  }
  return size > 0 && high - low <= 2 * kMostBent * size;
}

/* Whether a piece stays flat at every angle. The real one isn't asked, as another angle must not change any id.
 *
 * One angle isn't enough: a piece can happen to be flat there and nowhere else. In a twist the volume of four corners is
 * A u + B v + C u u + D u v, with u = cos(angle) - 1 and v = sin(angle). If it is 0 at these four angles, all four
 * factors are 0, and so is the volume at every angle. */
bool Mover::is_flat(const BandCuts::Piece &piece) const
{
  if (piece.loops.size() == 1 && piece.loops[0].size() == 3) {
    return true;
  }
  constexpr double kMost = kMostBandDegrees * kRadians;
  return is_flat_at(piece, kMost) && is_flat_at(piece, -kMost) && is_flat_at(piece, kMost / 2) &&
         is_flat_at(piece, -kMost / 2);
}

/* Divides the pieces that don't stay flat. The diagonals are those of the piece before the move, so both sides of a
 * plate get the same ones if their outlines are the same. */
bool Mover::divide()
{
  made_of.resize(size_t(s.faces().size()));
  std::fill(made_of.begin(), made_of.end(), 0);
  FlatLoops flat;
  Vector<geom::Triangle> found;
  std::vector<geom::Triangle> triangles;
  for (int i = 0; i < int(cuts.pieces().size()); i++) {
    const BandCuts::Piece &piece = cuts.pieces()[i];
    if (is_flat(piece)) {
      made.append(Made{i, piece.loops, false});
      made_of[piece.face]++;
      continue;
    }
    flat.set(cuts.points(), piece.loops);
    const std::span<const double3> points(flat.places.data(), flat.places.size());
    const geom::PolyView<double> view{points, std::span<const uint32_t>(flat.starts.data(), flat.starts.size())};
    const int axis = geom::project_axis_canonical<double>(view);
    if (axis < 0 || geom::triangulate_poly<double>(view, axis, found) != geom::CdtStatus::Ok) {
      string message;
      append_face(message, s, piece.face);
      append(message, " can't be divided into triangles");
      return fail(message);
    }
    triangles.assign(found.begin(), found.end());
    ops::set_diagonals<double>(points, axis, triangles);
    for (const geom::Triangle &t : triangles) {
      made.append(Made{i, one_loop({flat.numbers[t[0]], flat.numbers[t[1]], flat.numbers[t[2]]}), true});
      made_of[piece.face]++;
    }
  }
  return check_row_count(call, int64_t(cuts.points().size() + made.size()));
}

/* ---- The move ---- */

/* The first face of the shape that has the point, and if possible the other one too. */
int Mover::face_with(int point, int other) const
{
  int out = -1;
  for (const Made &face : made) {
    bool has[2] = {false, false};
    for (const Vector<int> &loop : face.loops) {
      for (const int p : loop) {
        has[0] = has[0] || p == point;
        has[1] = has[1] || p == other;
      }
    }
    if (has[0] && (has[1] || out < 0)) {
      out = cuts.pieces()[face.piece].face;
      if (has[1]) {
        break;
      }
    }
  }
  return out;
}

double3 move_place(const double3 &local, uint32_t level, const Bands &bands, BandFormula formula)
{
  const double angle = bands.degrees * kRadians;
  if (!is_between_cuts(level, bands)) {
    return formula(local, bands.length, angle);
  }
  const int after = int(level / 2); /* the cut after it */
  return between(formula, local, bands.cut_at(after - 1), bands.cut_at(after), bands.length, angle);
}

bool place_from_local(const FrameMatrix &axis, const double3 &local, double (&metres)[3])
{
  constexpr double kMost = double(kMaxSteps) * kStep;
  bool good = true;
  for (int c = 0; c < 3; c++) {
    metres[c] = axis.m[c][0] * local[0] + axis.m[c][1] * local[1] + axis.m[c][2] * local[2] + axis.m[c][3];
    good = good && metres[c] >= -kMost && metres[c] <= kMost; /* false for NaN too */
  }
  return good;
}

/* Rounds every point once. All faces take it from here, so neighbours agree. */
bool Mover::add_places()
{
  for (int i = 0; i < int(cuts.points().size()); i++) {
    const BandCuts::Point &p = cuts.points()[i];
    double metres[3];
    if (!place_from_local(cuts.frame(), move_place(p.local, p.level, bands, formula), metres)) {
      string message = "a corner of ";
      append_face(message, s, face_with(i, -1));
      append(message, " would be more than 8192 m from the origin");
      return fail(message);
    }
    places.append(
        StepPoint{int32_t(to_steps(metres[0])), int32_t(to_steps(metres[1])), int32_t(to_steps(metres[2]))});
  }
  return true;
}

/* A shape can't have two points in one place, and ShapeMaker would make one of them without a word. */
bool Mover::check_places()
{
  litestl::util::Map<Hash128, int> at;
  at.reserve(places.size());
  for (int i = 0; i < int(places.size()); i++) {
    const Hash128 key = ident::derive(ident::tag::ProcKey, places[i].x, places[i].y, places[i].z);
    const int *other = at.lookup_ptr(key);
    if (!other) {
      at.add(key, i);
      continue;
    }
    const int face = face_with(i, *other), other_face = face_with(*other, i);
    string message = "two corners fell together: ";
    append_face(message, s, face);
    if (other_face != face) {
      append(message, " and ");
      append_face(message, s, other_face);
    }
    /* the bands between the two: a shape that is bent in a full circle meets itself */
    const int between = (std::max(cuts.points()[i].level, cuts.points()[*other].level) -
                         std::min(cuts.points()[i].level, cuts.points()[*other].level)) / 2;
    const bool meets_itself = std::fabs(bands.degrees) * between / bands.count > 180;
    append(message, meets_itself ? "; the shape has turned so far that it meets itself there" :
                                   "; the part is too thin there");
    return fail(message);
  }
  return true;
}

/* Whether the corners of every face are not all on one line. Differences have up to 28 bits, so this is exact. */
bool Mover::check_areas()
{
  for (const Made &face : made) {
    const Vector<int> &loop = face.loops[0];
    const auto from_first = [&](int i, int64_t (&out)[3]) {
      const StepPoint &o = places[loop[0]], &p = places[loop[i]];
      out[0] = int64_t(p.x) - o.x;
      out[1] = int64_t(p.y) - o.y;
      out[2] = int64_t(p.z) - o.z;
    };
    int64_t a[3], b[3];
    from_first(1, a);
    bool good = false;
    for (int i = 2; i < int(loop.size()) && !good; i++) {
      from_first(i, b);
      good = a[1] * b[2] != a[2] * b[1] || a[2] * b[0] != a[0] * b[2] || a[0] * b[1] != a[1] * b[0];
    }
    if (!good) {
      string message = "a part of ";
      append_face(message, s, cuts.pieces()[face.piece].face);
      append(message, " has no area left; the part is too thin there");
      return fail(message);
    }
  }
  return true;
}

/* ---- The result ---- */

/* From the corners in the order of their ids, so it doesn't matter where the loops begin. */
static Hash128 corners_key(const Vector<BandCuts::Point, 1> &points, const FaceLoops &loops)
{
  Vector<PersistentId> ids;
  for (const Vector<int> &loop : loops) {
    for (const int point : loop) {
      ids.append(points[point].id);
    }
  }
  std::sort(ids.begin(), ids.end());
  Hasher128 h(ident::tag::ProcKey);
  for (const PersistentId &id : ids) {
    h.h128(id);
  }
  return h.finish();
}

ObjectPtr Mover::finish()
{
  const int count = int(made.size());
  Rows rows(count);
  Loops loops;
  CellsBuilder band(CellType::Int, count);
  Vector<int, 1> from; /* by row: the face of the shape */
  for (const Made &face : made) {
    const BandCuts::Piece &piece = cuts.pieces()[face.piece];
    const PersistentId id = (*s.faces().ids())[piece.face];
    const bool is_same = made_of[piece.face] == 1;
    rows.add(is_same ? id : call.make_id("piece", id, corners_key(cuts.points(), face.loops)),
             (*s.faces().draw_keys())[piece.face]);
    from.append(piece.face);
    band.add_int(piece.band);
    loops.add_face();
    for (const Vector<int> &loop : face.loops) {
      loops.add_loop(loop.data(), int(loop.size()));
    }
  }
  loops.finish();
  string why;
  Collection faces(std::move(rows));
  for (const Collection::Column &column : s.faces().columns()) {
    const auto source = [&](int row) { return CellSource{column.cells.get(), from[row]}; };
    CellsPtr cells = gather_cells(column.cells->type(), count, source, why);
    if (!cells) {
      fail(why);
      return ObjectPtr();
    }
    faces.set(view(column.name), std::move(cells));
  }
  faces.set(kBandColumn, band.finish(why));
  Vector<PersistentId, 1> ids;
  ids.reserve_exact(cuts.points().size());
  for (const BandCuts::Point &p : cuts.points()) {
    ids.append(p.id);
  }
  Shape out(make_ids(std::move(ids)), PlacesPtr(litestl::alloc::New<Places>("proc object", std::move(places))),
            LoopsPtr(litestl::alloc::New<Loops>("proc object", std::move(loops))), std::move(faces), s.spaces());
  if (!check_shape(out, why)) {
    fail(why);
    return ObjectPtr();
  }
  return make_object(std::move(out));
}

ObjectPtr move_bands(OpCall &call, const Shape &s, const Bands &bands, BandFormula formula, BandCheck check)
{
  Mover m{call, s, bands, formula, BandCuts(call, s, bands), {}, {}, {}};
  const bool good = check_bands(call, bands) && m.cuts.run() && (!check || check(call, s, bands, m.cuts)) && m.divide() &&
                    m.add_places() && m.check_places() && m.check_areas();
  return good ? m.finish() : ObjectPtr();
}

} // namespace ubertopo::shape
