#pragma once

/* The two proof graphs of docs/plans/2026-12-24-simple-building/proof.md made in a document, node by node and without
 * reading any file. docs/design/procedural-buildings.md explains the order of the nodes. */

#include "proc_generators.h"

#include "../support/proc_building_proof.h"

namespace {

namespace test = ubertopo::test;

/* Adds nodes to a definition, with ids from 101 up. */
struct Steps {
  RecipeDef &d;
  int64_t last = 100;

  Arg add(const char *op, const char *output, std::vector<NamedArg> inputs, std::vector<NamedValue> params = {})
  {
    d.node(++last, op, std::move(inputs), std::move(params));
    return at(last, output);
  }
  Arg get(const Arg &items, const char *name)
  {
    return add("attr.get", "values", {{"items", items}}, {text("name", name)});
  }
  Arg set(const Arg &items, const char *name, const Arg &values)
  {
    return add("attr.set", "items", {{"items", items}, {"values", values}}, {text("name", name)});
  }
  Arg is(const Arg &column, const Arg &value)
  {
    return add("column.is", "flags", {{"a", column}, {"text", value}});
  }
  Arg equal(const Arg &column, const Arg &number)
  {
    return add("column.compare", "flags", {{"a", column}, {"number", number}}, {text("op", "equal")});
  }
  Arg logic(const char *kind, const Arg &a, const Arg &b)
  {
    return add("logic", "flags", {{"a", a}, {"b", b}}, {text("kind", kind)});
  }
  /* The rows whose class is one of these. */
  Arg any(const Arg &classes, const std::vector<const char *> &names)
  {
    Arg out = is(classes, lit(names[0]));
    for (size_t i = 1; i < names.size(); i++) {
      out = logic("or", out, is(classes, lit(names[i])));
    }
    return out;
  }
  /* @p no and @p yes are the names of two inputs of select, and what they get. */
  Arg choose(const Arg &choice, const NamedArg &no, const NamedArg &yes)
  {
    return add("select", "values", {{"choice", choice}, no, yes});
  }
  /* Whether the number of the level of detail is above @p level. */
  Arg above(const Arg &detail, int level)
  {
    return add("math.compare", "flag", {{"a", detail}, {"b", lit(level)}}, {text("op", "greater")});
  }
  Arg detail(const Arg &flag, const Arg &no, const Arg &yes)
  {
    return add("switch.shape", "value", {{"choice", flag}, {"no", no}, {"yes", yes}});
  }
  static NamedValue text(const char *name, const char *v)
  {
    return {name, cd::PropValue::ofString(v)};
  }
};

/* A row for each storey, with its number and height. @p ground is the height of storey 0. */
Arg add_storeys(Steps &s, const Arg &count, const Arg &ground, const Arg &height)
{
  const Arg rows = s.add("series", "items", {{"first", lit(0)}, {"count", count}});
  const Arg is_ground = s.equal(s.get(rows, "number"), lit(0.0));
  return s.set(rows, "height", s.choose(is_ground, {"no_number", height}, {"yes_number", ground}));
}

struct Finish {
  Arg wall_material, roof_material, wall_thickness, floor_thickness;
};
/* Materials and thickness by class, and the finished and placed body as the outputs. */
void add_finish(Steps &s, const Arg &shape, const Arg &frame, const Finish &f)
{
  const Arg faces = s.add("shape.faces", "faces", {{"shape", shape}});
  const Arg classes = s.get(faces, "class");
  const Arg wall = s.any(classes, {"wall", "parapet", "gable"}), reveal = s.is(classes, lit("reveal"));
  const Arg glass = s.any(classes, {"window", "tall_window"}), door = s.is(classes, lit("door"));
  const Arg roof = s.is(classes, lit("roof"));
  Arg material = s.choose(s.logic("or", wall, reveal), {"no_text", lit("concrete")}, {"yes_text", f.wall_material});
  material = s.choose(roof, {"no", material}, {"yes_text", f.roof_material});
  material = s.choose(glass, {"no", material}, {"yes_text", lit("glass")});
  material = s.choose(door, {"no", material}, {"yes_text", lit("wood")});
  Arg thickness = s.choose(wall, {"no_number", f.floor_thickness}, {"yes_number", f.wall_thickness});
  thickness = s.choose(reveal, {"no", thickness}, {"yes_number", lit(0.0)});
  thickness = s.choose(glass, {"no", thickness}, {"yes_number", lit(0.02)});
  thickness = s.choose(door, {"no", thickness}, {"yes_number", lit(0.05)});
  const Arg rows = s.set(s.set(faces, "material", material), "thickness", thickness);
  const Arg done = s.add("shape.set_faces", "shape", {{"shape", shape}, {"faces", rows}});
  const Arg body = s.add("body.finish", "body", {{"shape", done}}, {Steps::text("check", "quick")});
  const Arg bent = at(body.node, "bent");
  const Arg prototype = s.add("proto.make.body", "prototype", {{"content", body}});
  const Arg items = s.add("place.set", "items", {{"prototype", prototype}, {"frame", frame}});
  s.d.out(31, "items", "coll");
  s.d.out(32, "bent", "int");
  s.d.result(31, items);
  s.d.result(32, bent);
}

struct ProofInput {
  int id;
  const char *name, *type;
  Arg value;
};
/* A root with the one group @p name, which gives it these values. */
RecipeDef &add_root(Recipe &r, RecipeDef &group, const std::vector<ProofInput> &inputs)
{
  std::vector<NamedArg> given;
  for (const ProofInput &in : inputs) {
    group.in(in.id, in.name, in.type);
    given.push_back({key(in.id), in.value});
  }
  RecipeDef &root = r.def(r.root.c_str());
  root.group(test::kGroupNode, group.name.c_str(), given);
  root.out(1, "items", "coll");
  root.out(2, "bent", "int");
  root.result(1, at(test::kGroupNode, 31));
  root.result(2, at(test::kGroupNode, 32));
  return root;
}

/* The corners of an L in the world. The turn is exact but for the last rounding: cos and sin are 35/37 and 12/37. */
Arg add_ell(RecipeDef &root)
{
  const std::pair<const char *, std::array<double, 2>> corners[] = {{"a", {0, 0}},  {"b", {12, 0}}, {"c", {12, 5}},
                                                                    {"d", {5, 5}},  {"e", {5, 11}}, {"f", {0, 11}}};
  Arg last;
  int64_t id = 51;
  for (const auto &[name, p] : corners) {
    const double x = (35 * p[0] - 12 * p[1]) / 37 + 100.25, y = (12 * p[0] + 35 * p[1]) / 37 - 40.5;
    std::vector<NamedArg> in = {{"key", lit(name)}, {"x", lit(x)}, {"y", lit(y)}, {"ring", lit(0)}};
    if (id > 51) {
      in.push_back({"before", last});
    }
    root.node(id, "corner.add", in);
    last = at(id++, "items");
  }
  return last;
}

inline Recipe building_recipe()
{
  Recipe r("site");
  RecipeDef &d = r.def("building");
  const Arg outline = add_ell(r.def("site"));
  add_root(r, d,
           {{test::kOutline, "outline", "corner", outline},
            {test::kStoreys, "storeys", "int", lit(3)},
            {test::kGroundHeight, "ground_height", "float", lit(test::kGround)},
            {test::kStoreyHeight, "storey_height", "float", lit(test::kOther)},
            {test::kParapet, "parapet", "float", lit(test::kParapetHeight)},
            {test::kDoorCorner, "door_corner", "string", lit("a")},
            {test::kDoorAt, "door_at", "float", lit(0.25)},
            {test::kDoorWidth, "door_width", "float", lit(1.1)},
            {test::kDoorHeight, "door_height", "float", lit(2.2)},
            {test::kWindowSpacing, "window_spacing", "float", lit(2.5)},
            {test::kWindowMargin, "window_margin", "float", lit(0.5)},
            {test::kWindowWidth, "window_width", "float", lit(1.2)},
            {test::kWindowHeight, "window_height", "float", lit(1.4)},
            {test::kWindowSill, "window_sill", "float", lit(0.9)},
            {test::kTallShare, "tall_share", "float", lit(0.5)},
            {test::kTallHeight, "tall_height", "float", lit(2.1)},
            {test::kTallSill, "tall_sill", "float", lit(0.2)},
            {test::kSeed, "seed", "int", lit(1)},
            {test::kReveal, "reveal", "float", lit(0.15)},
            {test::kOpenStorey, "open_storey", "int", lit(-1)},
            {test::kWallMaterial, "wall_material", "string", lit("brick")},
            {test::kWallThickness, "wall_thickness", "float", lit(0.36)},
            {test::kFloorThickness, "floor_thickness", "float", lit(0.25)},
            {test::kDetail, "detail", "int", lit(1)}});
  const auto in = [](int id) { return from_in(id); };
  Steps s{d};

  /* the block */
  const Arg plan = s.add("profile.make", "profile", {{"before", in(test::kOutline)}});
  const Arg fitted = s.add("frame.fit", "profile", {{"profile", plan}});
  const Arg frame = at(fitted.node, "frame");
  const Arg storeys = add_storeys(s, in(test::kStoreys), in(test::kGroundHeight), in(test::kStoreyHeight));
  const Arg parapet = in(test::kParapet);
  const Arg block = s.add("extrude", "shape",
                          {{"profile", fitted}, {"storeys", storeys}, {"base", lit(0.0)}, {"parapet", parapet}});

  /* the walls, and the one with the door */
  const Arg faces = s.add("shape.faces", "faces", {{"shape", block}});
  const Arg walls =
      s.add("filter", "match", {{"items", faces}, {"flags", s.is(s.get(faces, "class"), lit("wall"))}});
  const Arg on_ground = s.equal(s.get(walls, "number"), lit(0.0));
  const Arg at_corner = s.is(s.get(walls, "corner"), in(test::kDoorCorner));
  const Arg door_wall =
      s.add("filter", "match", {{"items", walls}, {"flags", s.logic("and", on_ground, at_corner)}});
  const Arg other_walls = at(door_wall.node, "rest");

  /* the windows, of two kinds */
  Arg windows = s.add("layout.grid", "openings",
                      {{"walls", other_walls},
                       {"spacing", in(test::kWindowSpacing)},
                       {"margin", in(test::kWindowMargin)},
                       {"width", in(test::kWindowWidth)},
                       {"height", in(test::kWindowHeight)},
                       {"sill", in(test::kWindowSill)}});
  const Arg grid = windows;
  const EntryList kinds = entry_list(d, 201, "choice", "choices",
                                     {{{"item", lit("window")}, {"weight", lit(1.0)}},
                                      {{"item", lit("tall_window")}, {"weight", in(test::kTallShare)}}});
  const Arg kind = s.add("random.pick", "values", joined({{"items", windows}, {"seed", in(test::kSeed)}}, kinds.before),
                         {Steps::text("name", "window"), kinds.rest});
  const Arg tall = s.is(kind, lit("tall_window"));
  windows = s.set(windows, "class", kind);
  windows = s.set(windows, "y", s.choose(tall, {"no", s.get(grid, "y")}, {"yes_number", in(test::kTallSill)}));
  const Arg heights = s.choose(tall, {"no", s.get(grid, "height")}, {"yes_number", in(test::kTallHeight)});
  windows = s.set(windows, "height", heights);
  const Arg of_wall = s.add("attr.join", "items", {{"items", grid}, {"from", walls}},
                            {Steps::text("by", "wall"), Steps::text("prefix", "wall_")});
  windows = s.set(windows, "open", s.equal(s.get(of_wall, "wall_number"), in(test::kOpenStorey)));

  /* the door: the first bay of a grid, moved to its place */
  const Arg bays = s.add("layout.grid", "openings",
                         {{"walls", door_wall},
                          {"spacing", in(test::kDoorWidth)},
                          {"margin", lit(0.0)},
                          {"width", in(test::kDoorWidth)},
                          {"height", in(test::kDoorHeight)},
                          {"sill", lit(0.02)}});
  const Arg first = s.add("filter", "match", {{"items", bays}, {"flags", s.equal(s.get(bays, "number"), lit(0.0))}});
  const Arg with_wall = s.add("attr.join", "items", {{"items", first}, {"from", walls}},
                              {Steps::text("by", "wall"), Steps::text("prefix", "wall_")});
  const Arg middle = s.add("column.math", "values",
                           {{"a", s.get(with_wall, "wall_length")}, {"number", in(test::kDoorAt)}},
                           {Steps::text("op", "mul")});
  Arg door = s.set(first, "x", middle);
  door = s.set(door, "class", s.add("column.text", "values", {{"rows", door}, {"text", lit("door")}}));

  const Arg with_windows = s.add("face.openings", "shape",
                                 {{"shape", block}, {"openings", windows}, {"depth", in(test::kReveal)}});
  const Arg with_door = s.add("face.openings", "shape",
                              {{"shape", with_windows}, {"openings", door}, {"depth", in(test::kReveal)}});
  const Arg shape = s.detail(s.above(in(test::kDetail), 0), block, with_door);
  add_finish(s, shape, frame,
             {in(test::kWallMaterial), lit("bitumen"), in(test::kWallThickness), in(test::kFloorThickness)});
  return r;
}

inline Recipe house_recipe()
{
  Recipe r("site");
  RecipeDef &d = r.def("house");
  RecipeDef &root = r.def("site");
  root.node(51, "frame.make",
            {{"at", lit(-20.0, 8.0, 0.5)}, {"x", lit(4.0, 3.0, 0.0)}, {"z", lit(0.0, 0.0, 1.0)}});
  add_root(r, d,
           {{test::kPlace, "place", "frame", at(51, "frame")},
            {test::kWidth, "width", "float", lit(11.0)},
            {test::kDepth, "depth", "float", lit(7.5)},
            {test::kHouseStoreys, "storeys", "int", lit(2)},
            {test::kHouseStoreyHeight, "storey_height", "float", lit(2.8)},
            {test::kRoofKind, "roof", "roof_kind", lit("gable")},
            {test::kPitch, "pitch", "float", lit(0.8)},
            {test::kHouseSpacing, "window_spacing", "float", lit(2.6)},
            {test::kHouseWallMaterial, "wall_material", "string", lit("plaster")},
            {test::kHouseRoofMaterial, "roof_material", "string", lit("tiles")},
            {test::kHouseThickness, "wall_thickness", "float", lit(0.3)},
            {test::kHouseDetail, "detail", "int", lit(2)}});
  const auto in = [](int id) { return from_in(id); };
  Steps s{d};
  const Arg plan = s.add("profile.rect", "profile", {{"width", in(test::kWidth)}, {"depth", in(test::kDepth)}});
  const Arg height = in(test::kHouseStoreyHeight);
  const Arg storeys = add_storeys(s, in(test::kHouseStoreys), height, height);
  const Arg block = s.add("extrude", "shape",
                          {{"profile", plan}, {"storeys", storeys}, {"base", lit(0.0)}, {"parapet", lit(0.0)}});
  const Arg roofed = s.add("roof.pitched", "shape",
                           {{"shape", block}, {"kind", in(test::kRoofKind)}, {"pitch", in(test::kPitch)}});
  const Arg faces = s.add("shape.faces", "faces", {{"shape", roofed}});
  const Arg walls =
      s.add("filter", "match", {{"items", faces}, {"flags", s.is(s.get(faces, "class"), lit("wall"))}});
  Arg windows = s.add("layout.grid", "openings",
                      {{"walls", walls},
                       {"spacing", in(test::kHouseSpacing)},
                       {"margin", lit(0.6)},
                       {"width", lit(1.0)},
                       {"height", lit(1.3)},
                       {"sill", lit(0.9)}});
  windows = s.set(windows, "class", s.add("column.text", "values", {{"rows", windows}, {"text", lit("window")}}));
  const Arg open = s.add("face.openings", "shape", {{"shape", roofed}, {"openings", windows}, {"depth", lit(0.12)}});
  const Arg detail = in(test::kHouseDetail);
  const Arg shape = s.detail(s.above(detail, 0), block, s.detail(s.above(detail, 1), roofed, open));
  add_finish(s, shape, in(test::kPlace),
             {in(test::kHouseWallMaterial), in(test::kHouseRoofMaterial), in(test::kHouseThickness), lit(0.25)});
  return r;
}

} // namespace
