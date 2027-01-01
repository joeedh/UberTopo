#pragma once

/* For the tests of body.realize: a table with the op, parts made of a few points and faces, tables of instances that a
 * test writes, and functions that read the result. */

#include "shape_wires.h"

#include "ubertopo/proc/text/text.h"
#include "ubertopo/shape/join/realize.h"

#include <array>

namespace ubertopo::test {

using shape::BodyParts;
using topo::Occupancy;

/* ---- Parts ---- */

/** A part as a test writes it, in metres. */
struct Mesh {
  struct Face {
    std::vector<std::vector<int>> loops;
    /** Gives the front and back space numbers, where 0 means outside and 1 means the first entry of `spaces`. */
    int front = 0, behind = 1;
    std::string name = "side";
  };
  std::vector<std::array<double, 3>> points;
  std::vector<Face> faces;
  std::vector<Occupancy> spaces = {Occupancy::Solid};
  std::string material;
  double thickness = 0;
  /** Columns of a graph, with a value for all faces. */
  std::map<std::string, double> numbers;
  std::map<std::string, int64_t> wholes;

  void add(std::vector<int> loop, const char *name = "side")
  {
    faces.push_back({{std::move(loop)}, 0, 1, name});
  }
};

/** With the ids of test_id(). */
inline BodyParts parts_from(const Mesh &m)
{
  using C = geom::Lattice;
  BodyParts out;
  for (int i = 0; i < int(m.points.size()); i++) {
    const auto &p = m.points[i];
    const geom::Point<C> at(C(shape::to_steps(p[0])), C(shape::to_steps(p[1])), C(shape::to_steps(p[2])));
    out.vertices.append(BodyParts::Vertex{test_id("point", i), at});
  }
  std::vector<PersistentId> spaces = {PersistentId()};
  for (int i = 0; i < int(m.spaces.size()); i++) {
    spaces.push_back(test_id("space", i));
    if (m.spaces[i] != Occupancy::Unknown) {
      out.inside.append({spaces.back(), m.spaces[i]});
    }
  }
  std::set<std::string> names;
  for (const Mesh::Face &f : m.faces) {
    names.insert(f.name);
  }
  for (const std::string &name : names) {
    out.classes.append(name.c_str());
  }
  out.materials.append(m.material.c_str());
  for (int i = 0; i < int(m.faces.size()); i++) {
    const Mesh::Face &f = m.faces[i];
    BodyParts::Face face;
    face.id = test_id("face", i);
    face.side[0] = spaces[size_t(f.front)];
    face.side[1] = spaces[size_t(f.behind)];
    face.loops = uint32_t(f.loops.size());
    face.name = uint32_t(std::distance(names.begin(), names.find(f.name)));
    face.thickness = m.thickness;
    face.draw_key = ident::derive(ident::tag::ProcDraw, "mesh", i);
    out.faces.append(face);
    for (const std::vector<int> &loop : f.loops) {
      out.loop_sizes.append(uint32_t(loop.size()));
      for (const int corner : loop) {
        out.corners.append(uint32_t(corner));
      }
    }
  }
  const auto add_column = [&](const std::string &name, CellType type, const auto &add) {
    CellsBuilder cells(type, int(m.faces.size()));
    for (size_t i = 0; i < m.faces.size(); i++) {
      add(cells);
    }
    string why;
    out.columns.append(BodyParts::Column{name.c_str(), cells.finish(why)});
  };
  for (const auto &[name, value] : m.numbers) {
    add_column(name, CellType::Float, [&](CellsBuilder &cells) { cells.add_float(value); });
  }
  for (const auto &[name, value] : m.wholes) {
    add_column(name, CellType::Int, [&](CellsBuilder &cells) { cells.add_int(value); });
  }
  return out;
}

using Plan = std::vector<std::array<double, 2>>;
/** An outline, counter-clockwise from above, between two heights. */
inline Mesh prism(const Plan &plan, double low, double high)
{
  Mesh m;
  const int n = int(plan.size());
  for (const double z : {low, high}) {
    for (const auto &p : plan) {
      m.points.push_back({p[0], p[1], z});
    }
  }
  std::vector<int> bottom, top;
  for (int i = 0; i < n; i++) {
    const int j = (i + 1) % n;
    m.add({i, j, n + j, n + i});
    bottom.push_back(n - 1 - i);
    top.push_back(n + i);
  }
  m.add(bottom, "bottom");
  m.add(top, "top");
  return m;
}
inline Mesh box(std::array<double, 3> low, std::array<double, 3> high)
{
  return prism({{low[0], low[1]}, {high[0], low[1]}, {high[0], high[1]}, {low[0], high[1]}}, low[2], high[2]);
}

/** Corners of a circle with the radius 1: 8, 12 or 16, found without libm. */
inline Plan circle(int corners)
{
  const double root = std::sqrt(2.0);
  const double c = corners == 8 ? root / 2 : corners == 12 ? std::sqrt(3.0) / 2 : std::sqrt(2 + root) / 2;
  const double s = corners == 8 ? root / 2 : corners == 12 ? 0.5 : std::sqrt(2 - root) / 2;
  Plan out = {{1, 0}};
  while (int(out.size()) < corners) {
    const double x = out.back()[0], y = out.back()[1];
    out.push_back({x * c - y * s, x * s + y * c});
  }
  return out;
}
/** A profile of radii and heights, from the bottom up, turned about the z axis. */
inline Mesh turned(const Plan &profile, int corners)
{
  Mesh m;
  const Plan around = circle(corners);
  for (const auto &[radius, height] : profile) {
    for (const auto &p : around) {
      m.points.push_back({radius * p[0], radius * p[1], height});
    }
  }
  const int rings = int(profile.size());
  for (int ring = 0; ring + 1 < rings; ring++) {
    for (int i = 0; i < corners; i++) {
      const int j = (i + 1) % corners, a = ring * corners;
      m.add({a + i, a + j, a + corners + j, a + corners + i});
    }
  }
  std::vector<int> bottom, top;
  for (int i = 0; i < corners; i++) {
    bottom.push_back(corners - 1 - i);
    top.push_back((rings - 1) * corners + i);
  }
  m.add(bottom, "cap");
  m.add(top, "cap");
  return m;
}
/** Single faces that stand on a line, with the outside on both sides. */
inline Mesh standing_sheet(const Plan &line, double low, double high)
{
  Mesh m;
  m.spaces.clear();
  const int n = int(line.size());
  for (const double z : {low, high}) {
    for (const auto &p : line) {
      m.points.push_back({p[0], p[1], z});
    }
  }
  for (int i = 0; i + 1 < n; i++) {
    m.faces.push_back({{{i, i + 1, n + i + 1, n + i}}, 0, 0, "sheet"});
  }
  return m;
}
/** A box whose walls are solid, with a room in it. */
inline Mesh hollow_box(std::array<double, 3> low, std::array<double, 3> high, double wall)
{
  Mesh m = box(low, high);
  const Mesh room =
      box({low[0] + wall, low[1] + wall, low[2] + wall}, {high[0] - wall, high[1] - wall, high[2] - wall});
  m.points.insert(m.points.end(), room.points.begin(), room.points.end());
  for (const Mesh::Face &f : room.faces) {
    std::vector<int> loop;
    for (const int corner : f.loops[0]) {
      loop.push_back(corner + 8);
    }
    m.faces.push_back({{loop}, 1, 2, "inner"}); /* out of the room, into the wall */
  }
  m.spaces = {Occupancy::Solid, Occupancy::Empty};
  return m;
}
inline Mesh made_of(Mesh m, const char *material)
{
  m.material = material;
  return m;
}

/* ---- Instances ---- */

struct Placed {
  /** Its id and its draw key come from it. */
  int key = 0;
  Frame frame;
  bool mirrored = false;
};
inline Frame turned_by(Frame f, std::array<double, 4> turn)
{
  std::copy(turn.begin(), turn.end(), f.turn);
  return f;
}
/** Rows with the keys 0, 1, … */
inline std::vector<Placed> placed_at(const std::vector<std::array<double, 3>> &places)
{
  std::vector<Placed> out;
  for (const auto &p : places) {
    out.push_back({int(out.size()), frame_at(p[0], p[1], p[2])});
  }
  return out;
}
/** One table: a prototype and its instances. */
struct PartRows {
  std::string name;
  std::function<BodyParts()> body;
  std::vector<Placed> rows;
  /** For the column `material`, if it isn't empty. */
  std::string material;
  /** Changes the table before the op gives it. */
  std::function<void(Collection &)> change;

  PartRows(std::string name, Mesh mesh, std::vector<Placed> rows, std::string material = "")
      : name(std::move(name)), body([mesh] { return parts_from(mesh); }), rows(std::move(rows)),
        material(std::move(material))
  {
  }
};
/** What the op `test.parts` gives, by its parameter `table`. */
inline std::vector<PartRows> &part_tables()
{
  static std::vector<PartRows> tables;
  return tables;
}

/** The ops `test.parts`, assembly.add and body.realize as well, and prototypes with shapes. */
inline const OpTable &join_table()
{
  static const OpTable table = [] {
    OpTable t = wire_table();
    string why;
    UT_CHECK(add_assembly_ops(t, why) && shape::add_realize_ops(t, why));
    UT_CHECK(add_prototypes(t, t.find_type(shape::kShapeType), why) >= 0);
    OpDef op;
    op.name = "test.parts";
    op.inputs.append(InputDef{"prototype", t.find_type(kProtoType), false, Value()});
    op.outputs.append(OutputDef{"items", t.find_type(kCollType)});
    op.params.append(ParamDef{"table", kInt, false, Value()});
    op.tier = OpTier::Exact;
    op.fn = [](OpCall &call) {
      const PartRows &from = part_tables()[size_t(call.param(0).i)];
      const int count = int(from.rows.size());
      Rows rows(count);
      CellsBuilder frames(CellType::Frame, count), prototypes(CellType::Prototype, count);
      CellsBuilder mirrored(CellType::Bool, count), materials(CellType::String, count);
      for (const Placed &p : from.rows) {
        rows.add(call.make_id("instance", p.key), ident::derive(ident::tag::ProcDraw, "instance", p.key));
        add_frame(frames, p.frame);
        prototypes.add_prototype(call.input(0).shared_object());
        mirrored.add_bool(p.mirrored);
        materials.add_text(from.material);
      }
      string why;
      Collection out(std::move(rows));
      out.set(kFrameColumn, frames.finish(why));
      out.set(kPrototypeColumn, prototypes.finish(why));
      out.set(kMirroredColumn, mirrored.finish(why));
      if (!from.material.empty()) {
        out.set("material", materials.finish(why));
      }
      if (from.change) {
        from.change(out);
      }
      call.give(0, make_object(std::move(out)));
    };
    UT_CHECK(t.add_op(std::move(op), why) >= 0);
    UT_CHECK(why.size() == 0);
    return t;
  }();
  return table;
}

/** The assembly of tables with those names. */
inline std::string add_assembly_of(DefMaker &d, const std::vector<std::pair<std::string, std::string>> &tables)
{
  std::string out;
  for (const auto &[name, items] : tables) {
    std::map<std::string, From> given = {{"name", text_value(name.c_str())}, {"items", items}};
    if (!out.empty()) {
      given.emplace("before", out);
    }
    out = d.add("assembly.add", given);
  }
  return out;
}

/** Adds a table's prototype to @p d. */
inline std::string add_prototype_of(DefMaker &d, const PartRows &table)
{
  body_makers().push_back(table.body);
  return d.add("proto.make.body",
               {{"content", d.add("test.body", {{"body", whole(int64_t(body_makers().size()) - 1)}})}});
}
/** Adds a table's instances to @p d, of the prototype @p prototype. */
inline std::string add_instances_of(DefMaker &d, const PartRows &table, const std::string &prototype)
{
  part_tables().push_back(table);
  return d.add("test.parts", {{"prototype", prototype}, {"table", whole(int64_t(part_tables().size()) - 1)}});
}
/** Adds tables with their prototypes to @p d, and gives the assembly. */
inline std::string add_parts(DefMaker &d, const std::vector<PartRows> &tables)
{
  std::vector<std::pair<std::string, std::string>> names;
  for (const PartRows &table : tables) {
    names.push_back({table.name, add_instances_of(d, table, add_prototype_of(d, table))});
  }
  return add_assembly_of(d, names);
}

/** Joins what a test writes. The outputs: the body, how many of its faces are bent, and the assembly. */
struct JoinBench : PartBench {
  JoinBench()
  {
    table = &join_table();
  }
  /** Forgets what earlier graphs used. */
  void start()
  {
    part_tables().clear();
    body_makers().clear();
    cache.clear();
    state = State();
  }
  /** @p nested: the outputs 3 to 5 are the same from the inside of a group. */
  void give(const std::vector<PartRows> &tables, bool nested = false)
  {
    start();
    DefMaker d(*table, "d1");
    const std::string assembly = add_parts(d, tables), made = d.add("body.realize", {{"parts", assembly}});
    d.out("body", made);
    d.out("int", other_output(made, "bent"));
    d.out("assembly", assembly);
    if (nested) {
      use_two_depths(*this, d, {"body", "int", "assembly"});
    }
    else {
      use_defs(*this, {&d});
    }
  }
  const Body &of(const std::vector<PartRows> &tables, bool nested = false)
  {
    give(tables, nested);
    run_ok();
    return body(0);
  }
  bool refuses(const std::vector<PartRows> &tables, const char *part)
  {
    give(tables);
    return fails(ErrorCode::OpFailed, part);
  }
  /** Of an instance, by the table and the place in it. */
  PersistentId instance(int table, int row) const
  {
    return (*value<AssemblyTables>(2, kAssemblyType).items(table).ids())[row];
  }
};

/* ---- Reading a body ---- */

struct Space {
  Occupancy inside = Occupancy::Unknown;
  /** In cubic metres. */
  double volume = 0;
  /** By the names of the materials: how many sides of faces with it the space has. */
  std::map<std::string, int> materials;
};

/** What a body has, by its ids. */
struct BodyFacts {
  struct Face {
    std::string name, material;
    double thickness = 0;
    PersistentId draw_key;
    PersistentId side[2];
    std::vector<std::array<int64_t, 3>> corners; /**< Of all loops, in steps, sorted. */
    bool operator==(const Face &) const = default;
  };
  BodyParts parts;
  std::map<PersistentId, Face> faces;
  std::map<PersistentId, std::array<int64_t, 3>> points;
  std::map<PersistentId, Space> spaces;

  explicit BodyFacts(const Body &body) : BodyFacts(parts_in(body))
  {
  }
  explicit BodyFacts(BodyParts from) : parts(std::move(from))
  {
    std::vector<std::array<int64_t, 3>> at;
    for (const BodyParts::Vertex &v : parts.vertices) {
      const auto p = geom::to_double3<geom::Lattice>(v.at);
      at.push_back({int64_t(p[0]), int64_t(p[1]), int64_t(p[2])});
      UT_CHECK(points.emplace(v.id, at.back()).second);
    }
    for (const auto &[id, inside] : parts.inside) {
      spaces[id].inside = inside;
    }
    size_t corner = 0, loop = 0;
    for (const BodyParts::Face &f : parts.faces) {
      Face face = {parts.classes[f.name].c_str(), parts.materials[f.material].c_str(), f.thickness, f.draw_key,
                   {f.side[0], f.side[1]}, {}};
      double sum = 0; /* six times the volume between the face and the origin */
      for (const size_t end = loop + f.loops; loop < end; loop++) {
        const size_t size = parts.loop_sizes[loop];
        const auto point = [&](size_t i) { return at[parts.corners[corner + i]]; };
        for (size_t i = 0; i < size; i++) {
          face.corners.push_back(point(i));
        }
        for (size_t i = 1; i + 1 < size; i++) {
          double a[3], b[3], c[3];
          for (int k = 0; k < 3; k++) {
            a[k] = double(point(0)[k]) * shape::kStep;
            b[k] = double(point(i)[k]) * shape::kStep;
            c[k] = double(point(i + 1)[k]) * shape::kStep;
          }
          sum += a[0] * (b[1] * c[2] - b[2] * c[1]) + a[1] * (b[2] * c[0] - b[0] * c[2]) +
                 a[2] * (b[0] * c[1] - b[1] * c[0]);
        }
        corner += size;
      }
      std::sort(face.corners.begin(), face.corners.end());
      for (int side = 0; side < 2; side++) {
        if (!(f.side[side] == PersistentId())) {
          Space &space = spaces[f.side[side]];
          space.volume += (side == 0 ? -sum : sum) / 6;
          space.materials[face.material]++;
        }
      }
      UT_CHECK(faces.emplace(f.id, std::move(face)).second);
    }
  }

  /** The spaces from the largest to the smallest, a line for each: `solid 0.24 wood 6, zinc 1`. The volume is in
   * cubic metres. */
  std::string text() const
  {
    std::vector<std::pair<double, std::string>> lines;
    for (const auto &[id, space] : spaces) {
      constexpr const char *kInside[] = {"unknown", "solid", "empty"};
      static_assert(int(Occupancy::Unknown) == 0 && int(Occupancy::Solid) == 1 && int(Occupancy::Empty) == 2);
      char volume[40];
      snprintf(volume, sizeof(volume), " %.4g", space.volume);
      std::string line = kInside[int(space.inside)] + std::string(volume);
      for (const auto &[material, count] : space.materials) {
        line += " " + (material.empty() ? "-" : material) + " " + std::to_string(count);
      }
      lines.push_back({-std::round(space.volume * 1e6), line});
    }
    std::sort(lines.begin(), lines.end());
    std::string out;
    for (const auto &[volume, line] : lines) {
      out += (out.empty() ? "" : "\n") + line;
    }
    return out;
  }
  double volume(Occupancy inside) const
  {
    double sum = 0;
    for (const auto &[id, space] : spaces) {
      sum += space.inside == inside ? space.volume : 0;
    }
    return sum;
  }
  /** How many faces have a draw key that another one has too. */
  int equal_draw_keys() const
  {
    std::set<PersistentId> keys;
    int equal = 0;
    for (const auto &[id, face] : faces) {
      equal += keys.insert(face.draw_key).second ? 0 : 1;
    }
    return equal;
  }
  static BodyParts parts_in(const Body &body)
  {
    BodyParts out;
    UT_CHECK(shape::parts_of(body, out));
    return out;
  }
  /** Everything but the ids. */
  std::multiset<std::string> without_ids() const
  {
    std::multiset<std::string> out;
    for (const auto &[id, face] : faces) {
      string line = (face.name + " " + face.material).c_str();
      append_hash(line, face.draw_key);
      for (const auto &corner : face.corners) {
        for (const int64_t x : corner) {
          append(line, " ");
          append_int(line, x);
        }
      }
      out.insert(line.c_str());
    }
    return out;
  }
};

/** The body as JSON, in the form that shape_dump.h gives a shape. */
inline bool dump_body(const Body &body, const std::string &file)
{
  BodyParts parts;
  shape::parts_of(body, parts);
  string out = "{\"points\": [";
  for (size_t i = 0; i < parts.vertices.size(); i++) {
    const auto p = geom::to_double3<geom::Lattice>(parts.vertices[i].at);
    append(out, i > 0 ? ",\n[" : "\n[");
    for (int k = 0; k < 3; k++) {
      append(out, k > 0 ? ", " : "");
      append_float(out, p[k] * shape::kStep);
    }
    append(out, "]");
  }
  append(out, "],\n\"faces\": [");
  size_t corner = 0, loop = 0;
  for (size_t i = 0; i < parts.faces.size(); i++) {
    const BodyParts::Face &f = parts.faces[i];
    append(out, i > 0 ? ",\n{\"loops\": [" : "\n{\"loops\": [");
    for (size_t l = 0; l < f.loops; l++, loop++) {
      append(out, l > 0 ? ", [" : "[");
      for (size_t c = 0; c < parts.loop_sizes[loop]; c++, corner++) {
        append(out, c > 0 ? ", " : "");
        append_int(out, parts.corners[corner]);
      }
      append(out, "]");
    }
    append(out, "], \"class\": ");
    append_quoted(out, view(parts.classes[f.name]));
    append(out, ", \"material\": ");
    append_quoted(out, view(parts.materials[f.material]));
    append(out, ", \"number\": 0}");
  }
  append(out, "]}\n");
  FILE *f = fopen(file.c_str(), "wb");
  if (!f) {
    fprintf(stderr, "can't write %s\n", file.c_str());
    return false;
  }
  const bool good = fwrite(out.c_str(), 1, out.size(), f) == out.size();
  return fclose(f) == 0 && good;
}

/* ---- A pole with an arm and insulators ---- */

inline const Plan kPoleProfile = {{0.15, 0}, {0.09, 9}};
inline const Plan kInsulatorProfile = {{0.03, 0}, {0.03, 0.05}, {0.07, 0.06}, {0.03, 0.09}, {0.06, 0.1}, {0.02, 0.14}};
/** 2.4 m long and 0.12 m high, with narrower ends. */
inline Mesh cross_arm()
{
  return prism({{0, -0.06}, {1.2, -0.04}, {1.2, 0.04}, {0, 0.06}, {-1.2, 0.04}, {-1.2, -0.04}}, 0, 0.12);
}
/** A pole at each place, with an arm and three insulators, in one table for each kind of part. */
inline std::vector<PartRows> poles_at(const std::vector<std::array<double, 3>> &places, const char *arm = "wood")
{
  std::vector<PartRows> out = {{"poles", made_of(turned(kPoleProfile, 12), "wood"), placed_at(places)},
                               {"arms", cross_arm(), {}, arm},
                               {"insulators", made_of(turned(kInsulatorProfile, 16), "glass"), {}}};
  for (int i = 0; i < int(places.size()); i++) {
    const auto &p = places[i];
    out[1].rows.push_back({i, frame_at(p[0], p[1], p[2] + 8.7)});
    out[2].rows.push_back({3 * i, frame_at(p[0] - 1.1, p[1], p[2] + 8.82)});
    out[2].rows.push_back({3 * i + 1, frame_at(p[0] + 1.1, p[1], p[2] + 8.82)});
    out[2].rows.push_back({3 * i + 2, frame_at(p[0], p[1], p[2] + 9)});
  }
  return out;
}

} // namespace ubertopo::test
