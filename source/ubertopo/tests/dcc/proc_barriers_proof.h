#pragma once

/* The three proof graphs of docs/plans/2026-12-24-barriers-and-power-lines/proof.md made in a document, node by node
 * and without reading any file. docs/design/procedural-barriers.md explains the order of the nodes. */

#include "proc_steps.h"

#include "../support/proc_barriers_proof.h"

namespace {

namespace test = ubertopo::test;

const Arg kAlong = lit(1.0, 0.0, 0.0), kLeft = lit(0.0, 1.0, 0.0), kUp = lit(0.0, 0.0, 1.0),
          kDown = lit(0.0, 0.0, -1.0);

/* A node that runs the group @p name. Its inputs get @p values in the order of their ids. The outputs are at(). */
int64_t use(Steps &s, const char *name, const std::vector<Arg> &values)
{
  std::vector<NamedArg> given;
  for (const Arg &v : values) {
    given.push_back({key(int64_t(given.size()) + 1), v});
  }
  s.d.group(++s.last, name, std::move(given));
  return s.last;
}
/* The inputs of a group, with the ids 1, 2, … */
void declare(RecipeDef &d, const std::vector<std::pair<const char *, const char *>> &inputs)
{
  int id = 0;
  for (const auto &[name, type] : inputs) {
    d.in(++id, name, type);
  }
}
/* The next output of a group. The first has the id 41. */
void give(RecipeDef &d, const char *name, const char *type, const Arg &value)
{
  const int64_t id = 41 + int64_t(d.results.size());
  d.out(id, name, type);
  d.result(id, value);
}
Arg math(Steps &s, const char *op, const Arg &a, const Arg &b)
{
  return s.add((std::string("math.") + op).c_str(), "value", {{"a", a}, {"b", b}});
}
Arg place(Steps &s, const Arg &x, const Arg &y, const Arg &z)
{
  return s.add("vec.make3", "value", {{"x", x}, {"y", y}, {"z", z}});
}
Arg identity(Steps &s)
{
  return s.add("frame.make", "frame", {{"at", lit(0.0, 0.0, 0.0)}});
}

struct SectionCorner {
  const char *key;
  Arg x, y;
  const char *name; /* the class */
};
/* section.make. Corners with links become nodes from @p first on. */
Arg section(Steps &s, int64_t first, bool closed, const std::vector<SectionCorner> &corners)
{
  std::vector<Entry> entries;
  for (const SectionCorner &c : corners) {
    entries.push_back({{"key", lit(c.key)}, {"x", c.x}, {"y", c.y}, {"class", lit(c.name)}});
  }
  const EntryList list = entry_list(s.d, first, "section_corner", "corners", entries);
  return s.add("section.make", "section", joined({{"closed", lit(closed)}}, list.before), {list.rest});
}
Arg solid(Steps &s, const Arg &shape)
{
  return s.add("body.finish", "body", {{"shape", shape}, {"inside", lit("solid")}}, {Steps::text("check", "quick")});
}
/* proto.make.body. Connectors with links become nodes from @p first on. */
Arg part(Steps &s, const Arg &body, int64_t first, const std::vector<Entry> &connectors)
{
  make_part(s.d, ++s.last, first, body, connectors);
  return at(s.last, "prototype");
}
/* A turned part around z. */
Arg turned(Steps &s, const Arg &outline, const Arg &segments, const Arg &material)
{
  return solid(s, s.add("revolve", "shape", {{"section", outline}, {"segments", segments}, {"material", material}}));
}
/* The table with one text in the column @p name of all rows. */
Arg with_text(Steps &s, const Arg &rows, const char *name, const Arg &v)
{
  return s.set(rows, name, s.add("column.text", "values", {{"rows", rows}, {"text", v}}));
}
/* A straight solid on an outline, whose faces all have the class @p name. */
Arg upright(Steps &s, const Arg &outline, const Arg &base, double height, const char *name, bool mirrored)
{
  const Arg rows = s.add("series", "items", {{"first", lit(0)}, {"count", lit(1)}});
  const Arg heights = s.add("column.math", "values", {{"a", s.get(rows, "number")}, {"number", lit(height)}},
                            {Steps::text("op", "add")});
  Arg shape =
      s.add("extrude", "shape",
            {{"profile", outline}, {"storeys", s.set(rows, "height", heights)}, {"base", base}, {"parapet", lit(0.0)}});
  if (mirrored) {
    shape = s.add("shape.mirror", "shape", {{"shape", shape}}, {Steps::text("plane", "yz")});
  }
  const Arg faces = s.add("shape.faces", "faces", {{"shape", shape}});
  return s.add("shape.set_faces", "shape", {{"shape", shape}, {"faces", with_text(s, faces, "class", lit(name))}});
}
Arg outline(Steps &s, int64_t first, const std::vector<std::pair<Arg, Arg>> &corners)
{
  std::vector<Entry> entries;
  for (const auto &[x, y] : corners) {
    const std::string name(1, char('a' + entries.size()));
    entries.push_back({{"key", lit(name.c_str())}, {"x", x}, {"y", y}, {"ring", lit(0)}});
  }
  const EntryList list = entry_list(s.d, first, "corner", "corners", entries);
  return s.add("profile.make", "profile", list.before, {list.rest});
}

struct Waypoint {
  const char *key;
  double x, y, z;
};
/* curve.polyline with the id @p id. */
Arg path(RecipeDef &d, int64_t id, const std::vector<Waypoint> &points, bool closed)
{
  std::vector<Entry> entries;
  for (const Waypoint &p : points) {
    entries.push_back({{"key", lit(p.key)}, {"x", lit(p.x)}, {"y", lit(p.y)}, {"z", lit(p.z)}});
  }
  d.node(id, "curve.polyline", {{"closed", lit(closed)}}, {entry_list(d, 0, "waypoint", "points", entries).rest});
  return at(id, "curve");
}

/* ---- The parts of a pole ---- */

/* A round pole that gets thinner, with a place for the cross-arm and one for the earth wire. */
void add_pole(Recipe &r)
{
  RecipeDef &d = r.def("pole");
  declare(d, {{"height", "float"}, {"radius", "float"}, {"segments", "int"}});
  const Arg height = from_in(1), radius = from_in(2);
  Steps s{d};
  const Arg top = math(s, "mul", radius, lit(0.6));
  const Arg side = section(s, 201, false,
                           {{"foot", lit(0.0), lit(0.0), "foot"},
                            {"edge", radius, lit(0.0), "pole"},
                            {"top", top, height, "top"},
                            {"end", lit(0.0), height, ""}});
  const Arg body = turned(s, side, from_in(3), lit(""));
  const Arg arm = place(s, lit(0.0), lit(0.0), math(s, "sub", height, lit(0.3)));
  const Arg earth = place(s, lit(0.0), lit(0.0), math(s, "sub", height, lit(1.2)));
  give(
      d, "prototype", "proto",
      part(s, body, 211, {connector("arm", "arm", arm, kAlong, kUp), connector("earth", "earth", earth, kAlong, kUp)}));
}

/* A bar that lies across the line, with narrower ends. It is made as one half and mirrored. */
void add_cross_arm(Recipe &r)
{
  RecipeDef &d = r.def("cross_arm");
  declare(d, {{"width", "float"}});
  Steps s{d};
  const Arg half = math(s, "mul", from_in(1), lit(0.5)), right = math(s, "sub", half, lit(0.1));
  const Arg plan =
      outline(s, 201, {{lit(0.0), lit(-0.06)}, {half, lit(-0.04)}, {half, lit(0.04)}, {lit(0.0), lit(0.06)}});
  const Arg body = solid(s, upright(s, plan, lit(0.0), 0.12, "arm", true));
  const auto seat = [&](const Arg &x) { return place(s, x, lit(0.0), lit(0.12)); };
  const Arg left = seat(math(s, "mul", right, lit(-1.0)));
  const Arg middle = seat(math(s, "mul", from_in(1), lit(0.15)));
  give(d, "prototype", "proto",
       part(s, body, 211,
            {connector("pole", "", lit(0.0, 0.0, 0.0), kLeft, kDown), connector("left", "insulator", left, kLeft, kUp),
             connector("middle", "insulator", middle, kLeft, kUp),
             connector("right", "insulator", seat(right), kLeft, kUp)}));
}

void add_insulator(Recipe &r)
{
  RecipeDef &d = r.def("insulator");
  declare(d, {{"material", "string"}});
  Steps s{d};
  const auto corner = [](const char *key, double x, double y, const char *name = "insulator") {
    return SectionCorner{key, lit(x), lit(y), name};
  };
  const Arg side =
      section(s, 0, false,
              {corner("a", 0, 0), corner("b", 0.03, 0), corner("c", 0.03, 0.05), corner("d", 0.07, 0.06),
               corner("e", 0.03, 0.09), corner("f", 0.06, 0.1), corner("g", 0.02, 0.14), corner("h", 0, 0.14, "")});
  give(d, "prototype", "proto",
       part(s, turned(s, side, lit(16), from_in(1)), 0,
            {connector("foot", "", lit(0.0, 0.0, 0.0), kAlong, kDown),
             connector("wire", "conductor", lit(0.0, 0.0, 0.14), kAlong, kUp)}));
}

/* An arm on each pole, and an insulator on each of its places for one. */
void add_equipment(Recipe &r)
{
  add_cross_arm(r);
  add_insulator(r);
  RecipeDef &d = r.def("equipment");
  declare(d, {{"poles", "coll"}, {"arm_width", "float"}, {"arm_material", "string"}, {"insulator_material", "string"}});
  Steps s{d};
  const Arg arm = at(use(s, "cross_arm", {from_in(2)}), 41), insulator = at(use(s, "insulator", {from_in(4)}), 41);
  const auto mate = [&](const Arg &items, const Arg &parents, const char *own) {
    return s.add("place.mate", "items", {{"items", items}, {"parents", parents}, {"connector", lit(own)}},
                 {Steps::text("type", "fastened")});
  };
  const Arg ends = s.add("place.connectors", "items", {{"items", from_in(1)}, {"name", lit("arm")}});
  Arg arms = mate(s.add("place.at", "items", {{"frames", ends}, {"prototype", arm}}), from_in(1), "pole");
  arms = with_text(s, arms, "material", from_in(3));
  const Arg places = s.add("place.connectors", "items", {{"items", arms}});
  const Arg seats =
      s.add("filter", "match", {{"items", places}, {"flags", s.is(s.get(places, "connector_kind"), lit("insulator"))}});
  const Arg insulators = mate(s.add("place.at", "items", {{"frames", seats}, {"prototype", insulator}}), arms, "foot");
  give(d, "arms", "coll", arms);
  give(d, "insulators", "coll", insulators);
}

/* Wires between the connectors of one kind, from each row to the one that its column `next` names. */
void add_conductors(Recipe &r)
{
  RecipeDef &d = r.def("conductors");
  declare(d, {{"items", "coll"},
              {"kind", "string"},
              {"sag", "float"},
              {"of_span", "float"},
              {"radius", "float"},
              {"material", "string"}});
  Steps s{d};
  const Arg all = s.add("place.connectors", "items", {{"items", from_in(1)}});
  const Arg ends =
      s.add("filter", "match", {{"items", all}, {"flags", s.is(s.get(all, "connector_kind"), from_in(2))}});
  const Arg has_next = s.add("column.has_ref", "flags", {{"a", s.get(ends, "next")}});
  const Arg starts = s.add("filter", "match", {{"items", ends}, {"flags", has_next}});
  const Arg pairs = s.add("attr.join", "items", {{"items", starts}, {"from", ends}},
                          {Steps::text("by", "next"), Steps::text("prefix", "to_")});
  give(d, "wires", "coll",
       s.add("wire.span", "items",
             {{"pairs", pairs},
              {"sag", from_in(3)},
              {"radius", from_in(5)},
              {"of_span", from_in(4)},
              {"material", from_in(6)}}));
}

/* ---- The line ---- */

/* The path with three corners, its stations, and a height of the ground for each of them. That stands for a terrain: a
 * curve of the third degree in the distance along the path. */
struct Site {
  Arg stations, ground;
};
Site add_site(Recipe &r, RecipeDef &root)
{
  RecipeDef &hills = r.def("hills");
  declare(hills, {{"stations", "coll"}, {"rise", "float"}});
  Steps s{hills};
  const auto math = [&](const char *op, const Arg &a, const NamedArg &b) {
    return s.add("column.math", "values", {{"a", a}, b}, {Steps::text("op", op)});
  };
  const Arg x = math("mul", s.get(from_in(1), "distance"), {"number", lit(0.01)});
  Arg y = math("mul", x, {"b", math("sub", x, {"number", lit(1.2)})});
  y = math("mul", y, {"b", math("sub", x, {"number", lit(2.6)})});
  give(hills, "ground", "column", math("mul", y, {"number", from_in(2)}));

  const Arg curve =
      path(root, test::kPathNode,
           {{"a", 0, 0, 0}, {"b", 72, 21, 0}, {"c", 132, 66, 0}, {"d", 204, 87, 0}, {"e", 264, 42, 0}}, false);
  root.node(test::kStationsNode, "curve.stations", {{"curve", curve}, {"spacing", lit(40.0)}, {"anchor", lit(0.0)}},
            {Steps::text("spread", "even")});
  const Arg stations = at(test::kStationsNode, "items");
  root.group(test::kHillsNode, "hills", {{key(1), stations}, {key(test::kRiseInput), lit(3.0)}});
  return {stations, at(test::kHillsNode, 41)};
}

/* The stations at the height of the ground. */
Arg on_ground(Steps &s, const Arg &stations, const Arg &ground)
{
  return s.add("place.offset", "items", {{"items", stations}, {"heights", ground}});
}

/* The inputs of the group `power_line`. */
inline std::vector<ProofInput> line_inputs(const Arg &stations, const Arg &ground)
{
  return {{test::kLineStations, "stations", "coll", stations},
          {test::kLineGround, "ground", "column", ground},
          {test::kPoleHeight, "pole_height", "float", lit(test::kLineHeight)},
          {test::kPoleRadius, "pole_radius", "float", lit(0.15)},
          {test::kPoleSegments, "pole_segments", "int", lit(12)},
          {test::kPoleMaterial, "pole_material", "string", lit("wood")},
          {test::kOtherMaterial, "other_material", "string", lit("concrete")},
          {test::kOtherShare, "other_share", "float", lit(0.5)},
          {test::kPoleSeed, "seed", "int", lit(1)},
          {test::kArmWidth, "arm_width", "float", lit(2.4)},
          {test::kArmMaterial, "arm_material", "string", lit("steel")},
          {test::kInsulatorMaterial, "insulator_material", "string", lit("porcelain")},
          {test::kSag, "sag", "float", lit(1.2)},
          {test::kOfSpan, "of_span", "float", lit(40.0)},
          {test::kWireRadius, "wire_radius", "float", lit(0.01)},
          {test::kEarthSag, "earth_sag", "float", lit(0.8)},
          {test::kEarthRadius, "earth_radius", "float", lit(0.006)},
          {test::kWireMaterial, "wire_material", "string", lit("wire")}};
}
/* The nodes of the group, which has its inputs already. The groups `pole`, `equipment` and `conductors` have to be
 * there. */
inline void fill_line(RecipeDef &d)
{
  const auto in = [](int id) { return from_in(id); };
  Steps s{d};
  const Arg pole = at(use(s, "pole", {in(test::kPoleHeight), in(test::kPoleRadius), in(test::kPoleSegments)}), 41);
  const Arg places = on_ground(s, in(test::kLineStations), in(test::kLineGround));
  Arg poles = s.add("place.at", "items", {{"frames", places}, {"prototype", pole}});
  const EntryList kinds = entry_list(d, 201, "choice", "choices",
                                     {{{"item", in(test::kPoleMaterial)}, {"weight", lit(1.0)}},
                                      {{"item", in(test::kOtherMaterial)}, {"weight", in(test::kOtherShare)}}});
  const Arg material =
      s.add("random.pick", "values", joined({{"items", poles}, {"seed", in(test::kPoleSeed)}}, kinds.before),
            {Steps::text("name", "pole_material"), kinds.rest});
  poles = s.set(poles, "material", material);
  const int64_t equipment =
      use(s, "equipment", {poles, in(test::kArmWidth), in(test::kArmMaterial), in(test::kInsulatorMaterial)});
  const Arg insulators = at(equipment, 42);
  const auto wires = [&](const Arg &items, const char *kind, int sag, int radius) {
    return at(use(s, "conductors", {items, lit(kind), in(sag), in(test::kOfSpan), in(radius), in(test::kWireMaterial)}),
              41);
  };
  give(d, "poles", "coll", poles);
  give(d, "arms", "coll", at(equipment, 41));
  give(d, "insulators", "coll", insulators);
  give(d, "conductors", "coll", wires(insulators, "conductor", test::kSag, test::kWireRadius));
  give(d, "earth_wires", "coll", wires(poles, "earth", test::kEarthSag, test::kEarthRadius));
}

inline Recipe power_line_recipe()
{
  Recipe r("site");
  add_pole(r);
  add_equipment(r);
  add_conductors(r);
  RecipeDef &d = r.def("power_line"), &root = r.def("site");
  const Site site = add_site(r, root);
  add_group(root, test::kGroupNode, d, line_inputs(site.stations, site.ground));
  fill_line(d);
  root.out(1, "stations", "coll");
  root.result(1, site.stations);
  for (int i = 2; i <= 6; i++) {
    root.out(i, d.sockets[d.sockets.size() - 7 + size_t(i)].name.c_str(), "coll");
    root.result(i, at(test::kGroupNode, 39 + i));
  }
  return r;
}

/* ---- One body for a pole with all its parts ---- */

/* The prototype of a pole that is joined with its arm and its insulators, with connectors for the wires. */
void add_joined_pole(Recipe &r)
{
  add_pole(r);
  add_equipment(r);
  RecipeDef &d = r.def("joined_pole");
  declare(d, {{"height", "float"},
              {"radius", "float"},
              {"segments", "int"},
              {"arm_width", "float"},
              {"pole_material", "string"},
              {"arm_material", "string"},
              {"insulator_material", "string"},
              {"cap", "bool"}});
  const Arg height = from_in(1), radius = from_in(2), width = from_in(4);
  Steps s{d};
  const Arg pole = at(use(s, "pole", {height, radius, from_in(3)}), 41);
  const Arg poles =
      with_text(s, s.add("place.set", "items", {{"prototype", pole}, {"frame", identity(s)}}), "material", from_in(5));
  const int64_t equipment = use(s, "equipment", {poles, width, from_in(6), from_in(7)});

  const Arg rim = math(s, "add", math(s, "mul", radius, lit(0.6)), lit(0.02));
  const Arg side = section(s, 201, false,
                           {{"a", lit(0.0), lit(0.0), "cap"},
                            {"b", rim, lit(0.0), "cap"},
                            {"c", rim, lit(0.02), "cap"},
                            {"d", lit(0.0), lit(0.06), ""}});
  const Arg cap = part(s, turned(s, side, from_in(3), lit("steel")), 0, {});
  const Arg on_top = s.add("frame.make", "frame", {{"at", place(s, lit(0.0), lit(0.0), height)}});
  const Arg caps = s.add("place.set", "items", {{"prototype", cap}, {"frame", on_top}});

  /* the first table keeps its volume where parts overlap */
  const auto add = [&](const Arg *before, const char *name, const Arg &items) {
    std::vector<NamedArg> in = {{"name", lit(name)}, {"items", items}};
    if (before) {
      in.push_back({"before", *before});
    }
    return s.add("assembly.add", "parts", in);
  };
  Arg parts = add(nullptr, "poles", poles);
  parts = add(&parts, "arms", at(equipment, 41));
  parts = add(&parts, "insulators", at(equipment, 42));
  const Arg with_cap = add(&parts, "caps", caps);
  parts = s.add("switch.assembly", "value", {{"choice", from_in(8)}, {"no", parts}, {"yes", with_cap}});
  const Arg body = s.add("body.realize", "body", {{"parts", parts}});

  /* Expected wire positions for the group `equipment`. The arm's x axis points along the pole's -y axis. */
  const Arg right = math(s, "sub", lit(0.1), math(s, "mul", width, lit(0.5)));
  const Arg z = math(s, "sub", height, lit(0.04)); /* -0.3, the arm's 0.12 and the insulator's 0.14 */
  const auto wire = [&](const char *name, const Arg &y) {
    return connector(name, "conductor", place(s, lit(0.0), y, z), kAlong, kUp);
  };
  const Arg earth = place(s, lit(0.0), lit(0.0), math(s, "sub", height, lit(1.2)));
  const std::vector<Entry> connectors = {connector("earth", "earth", earth, kAlong, kUp),
                                         wire("left", math(s, "mul", right, lit(-1.0))),
                                         wire("middle", math(s, "mul", width, lit(-0.15))), wire("right", right)};
  give(d, "prototype", "proto", part(s, body, 211, connectors));
  give(d, "bent", "int", at(body.node, "bent"));
}

inline Recipe joined_pole_recipe()
{
  Recipe r("site");
  add_joined_pole(r);
  add_conductors(r);
  RecipeDef &d = r.def("joined_line"), &root = r.def("site");
  const Site site = add_site(r, root);
  add_group(root, test::kGroupNode, d,
            {{test::kJoinedStations, "stations", "coll", site.stations},
             {test::kJoinedGround, "ground", "column", site.ground},
             {test::kJoinedHeight, "pole_height", "float", lit(test::kLineHeight)},
             {test::kJoinedRadius, "pole_radius", "float", lit(0.15)},
             {test::kJoinedSegments, "pole_segments", "int", lit(12)},
             {test::kJoinedArmWidth, "arm_width", "float", lit(2.4)},
             {test::kJoinedPoleMaterial, "pole_material", "string", lit("wood")},
             {test::kJoinedArmMaterial, "arm_material", "string", lit("steel")},
             {test::kJoinedInsulatorMaterial, "insulator_material", "string", lit("porcelain")},
             {test::kJoinedCap, "cap", "bool", lit(true)},
             {test::kJoinedSag, "sag", "float", lit(1.2)},
             {test::kJoinedOfSpan, "of_span", "float", lit(40.0)},
             {test::kJoinedWireRadius, "wire_radius", "float", lit(0.01)},
             {test::kJoinedEarthSag, "earth_sag", "float", lit(0.8)},
             {test::kJoinedEarthRadius, "earth_radius", "float", lit(0.006)},
             {test::kJoinedWireMaterial, "wire_material", "string", lit("wire")}});
  const auto in = [](int id) { return from_in(id); };
  Steps s{d};
  const int64_t pole = use(s, "joined_pole",
                           {in(test::kJoinedHeight), in(test::kJoinedRadius), in(test::kJoinedSegments),
                            in(test::kJoinedArmWidth), in(test::kJoinedPoleMaterial), in(test::kJoinedArmMaterial),
                            in(test::kJoinedInsulatorMaterial), in(test::kJoinedCap)});
  const Arg places = on_ground(s, in(test::kJoinedStations), in(test::kJoinedGround));
  const Arg poles = s.add("place.at", "items", {{"frames", places}, {"prototype", at(pole, 41)}});
  const auto wires = [&](const char *kind, int sag, int radius) {
    return at(use(s, "conductors",
                  {poles, lit(kind), in(sag), in(test::kJoinedOfSpan), in(radius), in(test::kJoinedWireMaterial)}),
              41);
  };
  give(d, "poles", "coll", poles);
  give(d, "conductors", "coll", wires("conductor", test::kJoinedSag, test::kJoinedWireRadius));
  give(d, "earth_wires", "coll", wires("earth", test::kJoinedEarthSag, test::kJoinedEarthRadius));
  give(d, "bent", "int", at(pole, 42));

  root.out(1, "stations", "coll");
  root.result(1, site.stations);
  const std::pair<const char *, const char *> outs[] = {
      {"poles", "coll"}, {"conductors", "coll"}, {"earth_wires", "coll"}, {"bent", "int"}};
  for (int i = 0; i < 4; i++) {
    root.out(2 + i, outs[i].first, outs[i].second);
    root.result(2 + i, at(test::kGroupNode, 41 + i));
  }
  return r;
}

/* ---- Barriers ---- */

/* The output of a group that makes one body in the coordinates of the site. It gives an instance, since a body on its
 * own would get new ids on its way out of the group. */
Arg placed_body(Steps &s, const Arg &body)
{
  return s.add("place.set", "items", {{"prototype", part(s, body, 0, {})}, {"frame", identity(s)}});
}

void add_fence(Recipe &r)
{
  RecipeDef &d = r.def("fence");
  const auto in = [](int id) { return from_in(id); };
  Steps s{d};
  const Arg upright =
      section(s, 201, false, {{"low", lit(0.0), lit(0.05), "fence"}, {"high", lit(0.0), in(test::kFenceHeight), ""}});
  const Arg sheet =
      s.add("sweep", "shape",
            {{"section", upright}, {"curve", in(test::kFenceCurve)}, {"material", in(test::kFenceMaterial)}});
  const Arg body = s.add("body.finish", "body", {{"shape", sheet}}, {Steps::text("check", "quick")});
  const Arg faces = s.add("shape.faces", "faces", {{"shape", sheet}});
  const Arg porosity =
      s.choose(s.is(s.get(faces, "class"), lit("fence")), {"no_number", lit(0.0)}, {"yes_number", in(test::kPorosity)});
  const Arg done = s.add("body.set_columns", "body", {{"body", body}, {"faces", s.set(faces, "porosity", porosity)}},
                         {entry_list(d, 0, "column_name", "columns", {{{"name", lit("porosity")}}}).rest});
  give(d, "fence", "coll", placed_body(s, done));

  const Arg height = math(s, "add", in(test::kFenceHeight), lit(0.1)), radius = in(test::kPostRadius);
  const Arg side = section(s, 211, false,
                           {{"foot", lit(0.0), lit(0.0), "foot"},
                            {"edge", radius, lit(0.0), "post"},
                            {"top", radius, height, "top"},
                            {"end", lit(0.0), height, ""}});
  const Arg post = part(s, turned(s, side, lit(8), in(test::kPostMaterial)), 0, {});
  const Arg stations =
      s.add("curve.stations", "items",
            {{"curve", in(test::kFenceCurve)}, {"spacing", in(test::kPostSpacing)}, {"anchor", lit(0.0)}},
            {Steps::text("spread", "even")});
  give(d, "posts", "coll", s.add("place.at", "items", {{"frames", stations}, {"prototype", post}}));
}

/* A wall with a coping or without one, and a sign on its left side every few metres. */
void add_noise_wall(Recipe &r)
{
  RecipeDef &d = r.def("noise_wall");
  const auto in = [](int id) { return from_in(id); };
  Steps s{d};
  const Arg x = math(s, "mul", in(test::kThickness), lit(0.5)), minus_x = math(s, "mul", x, lit(-1.0));
  const Arg wide = math(s, "mul", in(test::kCopingWidth), lit(0.5)), minus_wide = math(s, "mul", wide, lit(-1.0));
  const Arg y = in(test::kWallHeight), rim = math(s, "add", y, lit(0.1)), ridge = math(s, "add", y, lit(0.2));
  const Arg plain = section(s, 201, true,
                            {{"left", x, lit(0.0), "wall"},
                             {"top", x, y, "coping"},
                             {"right", minus_x, y, "wall"},
                             {"foot", minus_x, lit(0.0), "foot"}});
  const Arg with_coping = section(s, 211, true,
                                  {{"left", x, lit(0.0), "wall"},
                                   {"under_left", x, y, "coping"},
                                   {"edge_left", wide, y, "coping"},
                                   {"slope_left", wide, rim, "coping"},
                                   {"slope_right", lit(0.0), ridge, "coping"},
                                   {"edge_right", minus_wide, rim, "coping"},
                                   {"under_right", minus_wide, y, "coping"},
                                   {"right", minus_x, y, "wall"},
                                   {"foot", minus_x, lit(0.0), "foot"}});
  const Arg used =
      s.add("switch.section", "value", {{"choice", in(test::kCoping)}, {"no", plain}, {"yes", with_coping}});
  const Arg curve = in(test::kWallCurve);
  const Arg shape = s.add("sweep", "shape", {{"section", used}, {"curve", curve}, {"material", lit("")}});
  const Arg faces = s.add("shape.faces", "faces", {{"shape", shape}});
  const Arg material = s.choose(s.is(s.get(faces, "class"), lit("coping")), {"no_text", in(test::kNoiseMaterial)},
                                {"yes_text", in(test::kCopingMaterial)});
  const Arg done = s.add("shape.set_faces", "shape", {{"shape", shape}, {"faces", s.set(faces, "material", material)}});
  give(d, "wall", "coll", placed_body(s, solid(s, done)));

  const Arg front = math(s, "add", x, lit(0.02));
  const Arg plate = outline(s, 221, {{lit(-0.2), x}, {lit(0.2), x}, {lit(0.2), front}, {lit(-0.2), front}});
  const Arg sign = part(s, solid(s, upright(s, plate, lit(1.5), 0.3, "sign", false)), 0, {});
  const Arg stations =
      s.add("curve.stations", "items", {{"curve", curve}, {"spacing", in(test::kMarkerSpacing)}, {"anchor", lit(3.0)}},
            {Steps::text("spread", "exact")});
  const Arg signs = s.add("place.at", "items", {{"frames", stations}, {"prototype", sign}});
  give(d, "signs", "coll", with_text(s, signs, "material", lit("sign")));
}

inline Recipe barriers_recipe()
{
  Recipe r("site");
  RecipeDef &fence = r.def("fence"), &wall = r.def("noise_wall"), &root = r.def("site");
  const Arg around =
      path(root, test::kPathNode,
           {{"a", 0, 0, 0}, {"b", 24, 0, 0.6}, {"c", 30, 14, 1.5}, {"d", 12, 22, 1.8}, {"e", -4, 12, 0.6}}, true);
  /* it starts inside the fence and goes through it */
  const Arg along = path(root, test::kWallPathNode, {{"p", 24, 8, 1}, {"q", 40, 5, 1.5}, {"r", 56, 14, 2.6}}, false);
  /* the height of its end is calculated, so its corners are nodes */
  root.node(60, "math.mul", {{"a", lit(32.0)}, {"b", lit(0.05)}});
  root.node(61, "math.add", {{"a", lit(1.0)}, {"b", at(60, "value")}});
  const EntryList ends = entry_list(root, 62, "waypoint", "points",
                                    {{{"key", lit("p")}, {"x", lit(24.0)}, {"y", lit(8.0)}, {"z", lit(1.0)}},
                                     {{"key", lit("r")}, {"x", lit(56.0)}, {"y", lit(14.0)}, {"z", at(61, "value")}}});
  root.node(test::kStraightPathNode, "curve.polyline", joined({{"closed", lit(false)}}, ends.before), {ends.rest});
  const Arg straight = at(test::kStraightPathNode, "curve");
  root.node(test::kWallSwitchNode, "switch.curve", {{"choice", lit(false)}, {"no", along}, {"yes", straight}});
  add_group(root, test::kGroupNode, fence,
            {{test::kFenceCurve, "curve", "curve", around},
             {test::kFenceHeight, "height", "float", lit(2.0)},
             {test::kPostSpacing, "post_spacing", "float", lit(2.5)},
             {test::kPostRadius, "post_radius", "float", lit(0.04)},
             {test::kPorosity, "porosity", "float", lit(test::kFencePorosity)},
             {test::kFenceMaterial, "material", "string", lit("mesh")},
             {test::kPostMaterial, "post_material", "string", lit("steel")}});
  add_group(root, test::kWallNode, wall,
            {{test::kWallCurve, "curve", "curve", at(test::kWallSwitchNode, "value")},
             {test::kWallHeight, "height", "float", lit(3.0)},
             {test::kThickness, "thickness", "float", lit(0.2)},
             {test::kCoping, "coping", "bool", lit(true)},
             {test::kCopingWidth, "coping_width", "float", lit(0.4)},
             {test::kNoiseMaterial, "material", "string", lit("concrete")},
             {test::kCopingMaterial, "coping_material", "string", lit("stone")},
             {test::kMarkerSpacing, "sign_spacing", "float", lit(8.0)}});
  add_fence(r);
  add_noise_wall(r);

  Steps s{root, 110};
  const Arg items[] = {at(test::kGroupNode, 41), at(test::kGroupNode, 42), at(test::kWallNode, 41),
                       at(test::kWallNode, 42)};
  Arg parts = s.add("assembly.add", "parts", {{"name", lit("posts")}, {"items", items[1]}});
  parts = s.add("assembly.add", "parts", {{"before", parts}, {"name", lit("wall")}, {"items", items[2]}});
  parts = s.add("assembly.add", "parts", {{"before", parts}, {"name", lit("fence")}, {"items", items[0]}});
  const Arg body = s.add("body.realize", "body", {{"parts", parts}});
  const Arg joined_items = placed_body(s, body);
  const char *names[] = {"fence", "posts", "wall", "signs"};
  for (int i = 0; i < 4; i++) {
    root.out(1 + i, names[i], "coll");
    root.result(1 + i, items[i]);
  }
  root.out(5, "joined", "coll");
  root.result(5, joined_items);
  root.out(6, "bent", "int");
  root.result(6, at(body.node, "bent"));
  return r;
}

} // namespace
