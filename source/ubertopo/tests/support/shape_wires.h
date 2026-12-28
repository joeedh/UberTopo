#pragma once

/* For the tests of wire.span: a table with the op, tables of pairs that a test writes, bodies with wires that a test
 * makes, and functions that read a wire. */

#include "shape_saved.h"
#include "shape_sweeps.h"

#include "ubertopo/curves/catenary.h"
#include "ubertopo/shape/wire/wire.h"
#include "ubertopo/topo/validate.h"

#include <cmath>

namespace ubertopo::test {

/** A row for `test.pairs`. */
struct FramePair {
  Frame from, to;
};
struct PairTable {
  std::vector<FramePair> rows;
  /** Changes the table before the op gives it. Other ids than those of its rows have to come from test_id(). */
  std::function<void(Collection &)> change;
};
/** What the op `test.pairs` gives, by its parameter `table`. */
inline std::vector<PairTable> &pair_tables()
{
  static std::vector<PairTable> tables;
  return tables;
}
/** What the op `test.body` builds, by its parameter `body`. It has to take its ids from test_id(). */
inline std::vector<std::function<shape::BodyParts()>> &body_makers()
{
  static std::vector<std::function<shape::BodyParts()>> makers;
  return makers;
}
inline ObjectPtr built_body(shape::BodyParts parts, std::string &why)
{
  Body body;
  uint32_t bent = 0;
  shape::BodyFault fault;
  if (!shape::build_body(std::move(parts), body, bent, fault)) {
    why = fault.text.c_str();
    return ObjectPtr();
  }
  return make_object(std::move(body));
}

/** sweep_table() with wire.span, place.joint, `test.pairs`, `test.body` and feedback for collections. */
inline const OpTable &wire_table()
{
  static const OpTable table = [] {
    OpTable t = sweep_table();
    string why;
    UT_CHECK(shape::add_wire_ops(t, why) && add_place_joint(t, why) &&
             t.add_feedback(t.find_type(kCollType), why) >= 0);
    OpDef pairs;
    pairs.name = "test.pairs";
    pairs.outputs.append(OutputDef{"items", t.find_type(kCollType)});
    pairs.params.append(ParamDef{"table", kInt, false, Value()});
    pairs.params.append(ParamDef{"round", kInt, false, Value()});
    pairs.tier = OpTier::Exact;
    pairs.fn = [](OpCall &call) {
      const PairTable &from = pair_tables()[size_t(call.param(0).i)];
      const int count = int(from.rows.size());
      Rows rows(count);
      CellsBuilder frames(CellType::Frame, count), to_frames(CellType::Frame, count);
      for (int i = 0; i < count; i++) {
        rows.add(call.make_id("pair", i), ident::derive(ident::tag::ProcDraw, "pair", i));
        add_frame(frames, from.rows[i].from);
        add_frame(to_frames, from.rows[i].to);
      }
      string why;
      Collection out(std::move(rows));
      out.set("frame", frames.finish(why));
      out.set("to_frame", to_frames.finish(why));
      if (from.change) {
        change_op().call = &call;
        from.change(out);
        change_op().call = nullptr;
      }
      call.give(0, make_object(std::move(out)));
    };
    UT_CHECK(t.add_op(std::move(pairs), why) >= 0);
    OpDef body;
    body.name = "test.body";
    body.outputs.append(OutputDef{"body", t.find_type(shape::kBodyType)});
    body.params.append(ParamDef{"body", kInt, false, Value()});
    body.tier = OpTier::Exact;
    body.fn = [](OpCall &call) {
      change_op().call = &call;
      std::string why;
      ObjectPtr made = built_body(body_makers()[size_t(call.param(0).i)](), why);
      change_op().call = nullptr;
      made ? call.give(0, std::move(made)) : call.fail(why.c_str());
    };
    UT_CHECK(t.add_op(std::move(body), why) >= 0);
    UT_CHECK(why.size() == 0);
    return t;
  }();
  return table;
}

/** The inputs of wire.span apart from the pairs. */
struct Hung {
  double sag = 1, radius = 0.01, of_span = 0;
  const char *material = "";
};
inline std::string add_span(DefMaker &d, const std::string &pairs, const Hung &w)
{
  return d.add("wire.span", {{"pairs", pairs},
                             {"sag", number(w.sag)},
                             {"radius", number(w.radius)},
                             {"of_span", number(w.of_span)},
                             {"material", text_value(w.material)}});
}

inline Frame frame_at(double x, double y, double z)
{
  Frame f;
  f.at[0] = x;
  f.at[1] = y;
  f.at[2] = z;
  return f;
}
inline FramePair pair_at(std::array<double, 3> from, std::array<double, 3> to)
{
  return {frame_at(from[0], from[1], from[2]), frame_at(to[0], to[1], to[2])};
}

/** Pairs that a test writes (the output 0), and their wires (1). */
struct WireBench : PartBench {
  WireBench()
  {
    table = &wire_table();
    DefMaker d(*table, "d1");
    const std::string pairs = d.add("test.pairs", {});
    d.out("coll", pairs);
    d.out("coll", add_span(d, pairs, {}));
    use_defs(*this, {&d});
  }
  /** Without definitions, a test gives them later. */
  explicit WireBench(const std::vector<const DefMaker *> &defs)
  {
    table = &wire_table();
    if (!defs.empty()) {
      use_defs(*this, defs);
    }
  }
  void give(PairTable pairs, const Hung &w)
  {
    pair_tables().resize(1);
    pair_tables()[0] = std::move(pairs);
    set("d1", 1, whole(0));
    set("d1", 1, whole(++rounds_), Kind::Param, 1);
    set("d1", 2, number(w.sag), Kind::Input, 1);
    set("d1", 2, number(w.radius), Kind::Input, 2);
    set("d1", 2, number(w.of_span), Kind::Input, 3);
    set("d1", 2, text_value(w.material), Kind::Input, 4);
  }
  /** The wires. */
  const Collection &of(PairTable pairs, const Hung &w)
  {
    give(std::move(pairs), w);
    run_ok();
    return coll(1);
  }
  bool refuses(PairTable pairs, const Hung &w, const char *part)
  {
    give(std::move(pairs), w);
    return fails(ErrorCode::OpFailed, part);
  }

private:
  int rounds_ = 0;
};

/* ---- Reading ---- */

inline const Body &body_of(const Collection &wires, int row)
{
  const Prototype &p = prototype_in(*wires.find(kPrototypeColumn), row);
  return static_cast<const Body &>(*p.content().object());
}
/** How many different prototypes the rows have. */
inline int prototypes_of(const Collection &wires)
{
  return int(wires.find(kPrototypeColumn)->prototypes().size());
}

/** The wire of a body that has only one edge, read from the complex itself. */
struct WireShape {
  const curves::Catenary3 *curve = nullptr;
  curves::Curve3 *eval = nullptr;
  double range[2] = {0, 0}; /**< Of the curve, from the first vertex of the edge to the second. */
  double ends[2][3] = {};   /**< The vertices, in metres. */
  double radius = 0;
  std::string material;

  explicit WireShape(const Body &body)
  {
    const auto &k = body.k;
    UT_CHECK(k.edges.live_count() == 1 && k.verts.live_count() == 2 && k.faces.live_count() == 0);
    curve = k.geom.template try_get<curves::Catenary3Pool>(k.edges.template get<".e.curve">()[0]);
    UT_CHECK(curve);
    if (!curve) {
      exit(1);
    }
    held_ = curve->evaluator();
    eval = held_.get();
    range[0] = k.edges.template get<".e.range">()[0][0];
    range[1] = k.edges.template get<".e.range">()[0][1];
    for (int end = 0; end < 2; end++) {
      const auto p = geom::to_double3<geom::Lattice>(k.pos(k.edge_verts(topo::EdgeRef(0))[end]));
      for (int i = 0; i < 3; i++) {
        ends[end][i] = p[i] * shape::kStep;
      }
    }
    radius = (*topo::attr::find<shape::WireRadius>(k.edges.group()))[0];
    material = body.materials[(*topo::attr::find<shape::WireMaterialName>(k.edges.group()))[0]].c_str();
  }
  /** The point at @p part of the way from the start of the curve to its end, in metres. */
  void at(double part, double out[3]) const
  {
    litestl::math::double3 p;
    eval->eval(part * curve->d, 0, &p);
    for (int i = 0; i < 3; i++) {
      out[i] = p[i] * shape::kStep;
    }
  }

private:
  litestl::util::UniquePtr<curves::Curve3> held_;
};

/** A catenary from (0, 0) to (along, up), found from its equations with libm:
 *
 *   up  = 2 a sinh(m) sinh(half / a),          m = (half - lowest) / a, half = along / 2
 *   sag = 2 a cosh(m) sinh(half / (2 a))^2,    cosh(m) = sqrt(1 + sinh(m)^2)
 *
 * The sag falls as a grows. */
struct ReferenceWire {
  double along, up, a = 0, middle = 0; /**< `middle` is m. */

  ReferenceWire(double along, double up, double sag) : along(along), up(up)
  {
    const double half = along / 2;
    double low = std::log(half / 650), high = std::log(along * along / sag * (1 + std::fabs(up) / along));
    for (int i = 0; i < 200; i++) {
      const double log_a = (low + high) / 2, tried = std::exp(log_a);
      const double slope = up / (2 * tried * std::sinh(half / tried)), s = std::sinh(half / (2 * tried));
      (2 * tried * std::sqrt(1 + slope * slope) * s * s > sag ? low : high) = log_a;
    }
    a = std::exp((low + high) / 2);
    middle = std::asinh(up / (2 * a * std::sinh(half / a)));
  }
  /** The height at @p x: 2 a sinh((x - 2 lowest) / (2 a)) sinh(x / (2 a)). */
  double height(double x) const
  {
    return 2 * a * std::sinh((x - along) / (2 * a) + middle) * std::sinh(x / (2 * a));
  }
  /** Where its lowest point is, which can be outside the span. */
  double lowest() const
  {
    return along / 2 - a * middle;
  }
  double depth() const
  {
    const double x = lowest();
    return x <= 0 ? 0 : -height(std::min(x, along));
  }
};

inline bool passes_full_check(const Body &body)
{
  const topo::ValidationReport report = topo::validate(body.k, topo::ValidateLevel::Global);
  if (!report.ok()) {
    report.print(stderr);
  }
  return report.ok();
}

/** How far the second end of a row's wire is from @p to, in metres. */
inline double miss_of(const Placements &wires, int row, const double to[3])
{
  const WireShape w(body_of(*wires.items, row));
  const double *own = w.ends[w.range[0] < w.range[1] ? 1 : 0];
  double p[3];
  wires.matrix(row).point(own, p);
  return std::sqrt((p[0] - to[0]) * (p[0] - to[0]) + (p[1] - to[1]) * (p[1] - to[1]) + (p[2] - to[2]) * (p[2] - to[2]));
}

/* ---- Bodies ---- */

/** `count` wires that start at one vertex, with the materials `copper` and `steel` in turn. */
inline shape::BodyParts fan_of_wires(int count)
{
  using C = geom::Lattice;
  shape::BodyParts parts;
  const auto point = [](double x, double y, double z) {
    const shape::StepPoint p = test::at(x, y, z);
    return geom::Point<C>(C(p.x), C(p.y), C(p.z));
  };
  parts.vertices.append(shape::BodyParts::Vertex{test_id("hub"), point(0, 0, 9)});
  for (int i = 0; i < count; i++) {
    parts.vertices.append(shape::BodyParts::Vertex{test_id("end", i), point(20 + i, 3 * i, 8)});
    shape::BodyParts::Wire wire;
    wire.id = test_id("wire", i);
    /* in both directions */
    wire.from = i % 2 == 0 ? 0 : uint32_t(i + 1);
    wire.to = i % 2 == 0 ? uint32_t(i + 1) : 0;
    wire.catenary = (50 + i) * 8192;
    wire.radius = 0.01 + 0.001 * i;
    wire.material = uint32_t(i % 2);
    wire.draw_key = ident::derive(ident::tag::ProcDraw, "fan", i);
    parts.wires.append(wire);
  }
  parts.materials.append("copper");
  if (count > 1) {
    parts.materials.append("steel");
  }
  return parts;
}

} // namespace ubertopo::test
