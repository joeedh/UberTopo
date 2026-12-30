#pragma once

/* For the tests of shape/deform/: the formulas of a twist and a bend, and an op that changes a shape by one of them. The
 * real ops come with their own stages (docs/plans/2026-12-29-graph-bending.md). */

#include "shape_random_sections.h"

#include "ubertopo/shape/deform/move_bands.h"
#include "ubertopo/shape/sweep/face_cross.h"

#include "litestl/math/detmath.h"

namespace ubertopo::test {

using litestl::math::double3;

inline double3 twist(const double3 &p, double length, double angle)
{
  if (angle == 0) {
    return p;
  }
  double s, c;
  litestl::math::detmath::sincos(angle / length * std::clamp(p[2], 0.0, length), &s, &c);
  return double3(c * p[0] - s * p[1], s * p[0] + c * p[1], p[2]);
}
/** Towards x. */
inline double3 bend(const double3 &p, double length, double angle)
{
  if (angle == 0) {
    return p;
  }
  const double k = angle / length, r = 1 / k, t = std::clamp(p[2], 0.0, length), e = p[2] - t;
  double s, c, s_half, c_half;
  litestl::math::detmath::sincos(k * t, &s, &c);
  litestl::math::detmath::sincos(k * t / 2, &s_half, &c_half);
  return double3(2 * r * s_half * s_half + p[0] * c + e * s, p[1], (r - p[0]) * s + e * c);
}

/** What `test.bands` does. */
struct BandMove {
  shape::Bands bands;
  shape::BandFormula formula = twist;
  /** Changes the shape before. */
  std::function<Shape(const Shape &)> prepare;
};
/** By the op's parameter `move`. */
inline std::vector<BandMove> &band_moves()
{
  static std::vector<BandMove> moves;
  return moves;
}

/** Along the z direction from @p at. x is the direction that a bend goes to. */
inline shape::Bands along(std::array<double, 3> at, std::array<double, 3> z, std::array<double, 3> x, double length,
                          int count, double degrees)
{
  shape::Bands out;
  UT_CHECK(frame_from_directions(at.data(), x.data(), z.data(), out.axis) == DirectionFault::None);
  out.length = length;
  out.count = count;
  out.degrees = degrees;
  return out;
}
inline shape::Bands upwards(double length, int count, double degrees)
{
  return along({0, 0, 0}, {0, 0, 1}, {1, 0, 0}, length, count, degrees);
}

/** sweep_table() with `test.bands`. */
inline const OpTable &bands_table()
{
  static const OpTable table = [] {
    OpTable t = sweep_table();
    string why;
    const TypeId shape = t.find_type(shape::kShapeType);
    OpDef op;
    op.name = "test.bands";
    op.inputs.append(InputDef{"shape", shape, false, Value()});
    op.outputs.append(OutputDef{"shape", shape});
    op.params.append(ParamDef{"round", kInt, false, Value()});
    op.params.append(ParamDef{"move", kInt, false, Value()});
    op.tier = OpTier::Exact;
    op.fn = [](OpCall &call) {
      const BandMove &m = band_moves()[call.param(1).i];
      const Shape &s = call.object<Shape>(0);
      ObjectPtr made = shape::move_bands(call, m.prepare ? m.prepare(s) : s, m.bands, m.formula);
      if (made) {
        call.give(0, std::move(made));
      }
    };
    UT_CHECK(t.add_op(std::move(op), why) >= 0);
    return t;
  }();
  return table;
}

using Make = std::function<std::string(DefMaker &)>;

/** What @p make makes (the output 0), the same after all moves (1), and the body of that after the full check (2). */
struct BandBench : BuildingBench {
  BandBench(const Make &make, std::vector<BandMove> moves, bool finish = true)
  {
    table = &bands_table();
    band_moves() = std::move(moves);
    DefMaker d(*table, "d1");
    const std::string from = make(d);
    std::string shape = from;
    for (size_t i = 0; i < band_moves().size(); i++) {
      shape = d.add("test.bands", {{"shape", shape}, {"round", whole(0)}, {"move", whole(int64_t(i))}});
      nodes_.push_back(std::stoll(shape.substr(shape.find_first_of("0123456789"))));
    }
    d.out("shape", from);
    d.out("shape", shape);
    if (finish) {
      d.out("body", add_finish(d, shape, true));
    }
    use_defs(*this, {&d});
  }
  /** Another move, with the same nodes and so the same ids. */
  void change(const shape::Bands &bands, shape::BandFormula formula = nullptr, int move = 0)
  {
    band_moves()[move].bands = bands;
    band_moves()[move].formula = formula ? formula : band_moves()[move].formula;
    set("d1", nodes_[move], whole(++round_));
  }
  /** The shape after the move. */
  const Shape &made() const
  {
    return shape(1);
  }

private:
  std::vector<int64_t> nodes_;
  int64_t round_ = 0;
};

/** A shape that a test makes by hand. */
inline Make by_hand(ShapeChange change)
{
  change_op().change = std::move(change);
  return [](DefMaker &d) {
    return d.add("test.change", {{"shape", d.add("shape.empty", {})}, {"round", whole(0)}});
  };
}

inline int64_t band_of(const Shape &s, int face)
{
  return s.faces().find(shape::kBandColumn)->whole(face);
}

/** Whether the faces around each space have every edge as often in one direction as in the other, by the numbers of its
 * points. */
inline bool is_closed(const Shape &s)
{
  std::map<std::tuple<PersistentId, int, int>, int> edges;
  const shape::Loops &loops = *s.loops();
  for (int face = 0; face < s.faces().size(); face++) {
    for (int loop = loops.first_loop(face); loop < loops.first_loop(face + 1); loop++) {
      for (int i = 0; i < loops.size(loop); i++) {
        const int a = loops.points(loop)[i], b = loops.points(loop)[(i + 1) % loops.size(loop)];
        for (int side = 0; side < 2; side++) {
          edges[{s.side(face, side), std::min(a, b), std::max(a, b)}] += (a < b) == (side == 1) ? 1 : -1;
        }
      }
    }
  }
  return std::all_of(edges.begin(), edges.end(), [](const auto &e) { return e.second == 0; });
}

/** How thick the thinnest layer square to a face's mean normal is that takes in its corners, in steps: the largest of all
 * faces with more than three corners. 0 is flat. */
inline double bent_by(const Shape &s)
{
  double out = 0;
  const shape::Loops &loops = *s.loops();
  for (int face = 0; face < s.faces().size(); face++) {
    const std::array<double, 3> n = face_area(s, face);
    const double size = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    double low = 1e30, high = -1e30;
    for (int loop = loops.first_loop(face); loop < loops.first_loop(face + 1); loop++) {
      for (int i = 0; i < loops.size(loop) && (loops.loops_of(face) > 1 || loops.size(loop) > 3); i++) {
        const shape::StepPoint &p = (*s.places())[loops.points(loop)[i]];
        const double height = (p.x * n[0] + p.y * n[1] + p.z * n[2]) / size;
        low = std::min(low, height);
        high = std::max(high, height);
      }
    }
    out = std::max(out, high - low);
  }
  return out;
}

/** How many faces have three corners. */
inline int count_triangles(const Shape &s)
{
  int out = 0;
  for (int face = 0; face < s.faces().size(); face++) {
    out += s.loops()->loops_of(face) == 1 && s.loops()->size(s.loops()->first_loop(face)) == 3;
  }
  return out;
}

inline std::map<PersistentId, shape::StepPoint> places_by_id(const Shape &s)
{
  std::map<PersistentId, shape::StepPoint> out;
  for (int i = 0; i < s.places()->size(); i++) {
    UT_CHECK(out.emplace((*s.point_ids())[i], (*s.places())[i]).second);
  }
  return out;
}
inline std::set<PersistentId> face_ids(const Shape &s)
{
  std::set<PersistentId> out;
  for (int i = 0; i < s.faces().size(); i++) {
    UT_CHECK(out.insert((*s.faces().ids())[i]).second);
  }
  return out;
}

} // namespace ubertopo::test
