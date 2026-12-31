/* terrain.grid, terrain.body and ground.height, and the table. The other ops are in follow.cc, level_ops.cc,
 * drape.cc, descend.cc and basin.cc. */

#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/gen/terrain/ground_body.h"
#include "ubertopo/gen/terrain/level_places.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/frame.h"
#include "ubertopo/shape/profile/profile.h"

#include <cmath>

namespace ubertopo::terrain {

using namespace proc;
using shape::BodyFault;
using shape::BodyParts;

/* ---- terrain.grid ---- */

static void terrain_grid(OpCall &call)
{
  constexpr int kSpacing = 0, kMargin = 1;
  const Grid &heights = call.grid(0);
  string why;
  ObjectPtr made = make_terrain(heights.rows(), heights.columns(), const_cast<Grid &>(heights).samples().data(),
                                call.number(kSpacing), call.input(kMargin).value().i, why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

/* ---- terrain.body ---- */

class NodeIds final : public GroundIds {
public:
  explicit NodeIds(OpCall &call) : call_(call) {}
  PersistentId block(int row, int column) override
  {
    return call_.make_id("block", row, column);
  }
  PersistentId corner(int row, int column) override
  {
    return call_.make_id("corner", row, column);
  }
  PersistentId side(int side) override
  {
    return call_.make_id("side", side);
  }
  PersistentId low_corner(int side) override
  {
    return call_.make_id("low_corner", side);
  }
  PersistentId bottom() override
  {
    return call_.make_id("bottom");
  }
  PersistentId space() override
  {
    return call_.make_id("earth");
  }

private:
  OpCall &call_;
};

/* What build_body() has against the parts. The blocks are checked before, so this is rare: a surface that is so steep
 * that it can't be drawn within the tolerances. */
static void append_fault(string &out, const BodyFault &fault, int rows, int columns)
{
  for (int i = 0; i < int(fault.faces.size()); i++) {
    const int face = int(fault.faces[i]);
    append(out, i > 0 ? ", " : "");
    if (face < rows * columns) {
      append(out, "the block in row ");
      append_int(out, face / columns);
      append(out, ", column ");
      append_int(out, face % columns);
    }
    else {
      constexpr const char *kNames[] = {"the south side", "the east side", "the north side", "the west side"};
      const int side = face - rows * columns;
      append(out, side < kSides ? kNames[side] : "the bottom");
    }
  }
  append(out, fault.faces.size() > 0 ? ": " : "");
  append(out, fault.text.size() > 0 ? view(fault.text) : std::string_view("the faces don't enclose one space"));
}

static void terrain_body(OpCall &call)
{
  constexpr int kTerrain = 0, kBlock = 1, kMaterial = 2, kDepth = 3, kEarth = 4;
  const Terrain &terrain = call.object<Terrain>(kTerrain);
  const int64_t block = call.input(kBlock).value().i;
  int rows = 0, columns = 0;
  string why;
  if (!count_blocks(terrain, block, rows, columns, why)) {
    return call.fail(op_says(call) + why);
  }
  const int64_t faces = int64_t(rows) * columns + kSides + 1;
  if (!check_row_count(call, faces + int64_t(rows + 1) * (columns + 1) + kSides + 1)) {
    return;
  }
  GroundSpec spec;
  spec.block = int(block);
  spec.material = call.input(kMaterial).value().s;
  spec.earth = call.input(kEarth).value().s;
  spec.depth = call.number(kDepth);
  NodeIds ids(call);
  BodyParts parts;
  if (!ground_parts(terrain, spec, ids, parts, why)) {
    return call.fail(op_says(call) + why);
  }
  shape::Body body;
  uint32_t bent = 0;
  BodyFault fault;
  if (!shape::build_body(std::move(parts), body, bent, fault)) {
    string message = op_says(call);
    append_fault(message, fault, rows, columns);
    return call.fail(std::move(message), kTerrain);
  }
  call.give(0, make_object(std::move(body)));
}

/* ---- ground.height ---- */

static void ground_height(OpCall &call)
{
  constexpr int kTerrain = 0, kAt = 1;
  const curves::Heightfield &field = call.object<Terrain>(kTerrain).field();
  const Cells *frames = typed_column(call, kAt, "frame", CellType::Frame);
  if (!frames) {
    return;
  }
  const IdArrayPtr &rows = call.object<Collection>(kAt).ids();
  const int count = frames->size();
  const curves::HeightfieldView ground(&field);
  CellsBuilder heights(CellType::Float, count), normals(CellType::Vec3, count);
  for (int row = 0; row < count; row++) {
    const Frame frame = frame_in(*frames, row);
    /* the origin is in the middle of the samples; the products are exact */
    const double x = frame.at[0] * kSteps, y = frame.at[1] * kSteps;
    if (!(std::fabs(x) <= -field.x0 && std::fabs(y) <= -field.y0)) {
      string what = "is at x ";
      append_float(what, frame.at[0]);
      append(what, " and y ");
      append_float(what, frame.at[1]);
      append(what, " m, outside the samples of the terrain, which go to ");
      append_float(what, -field.x0 / kSteps);
      append(what, " and ");
      append_float(what, -field.y0 / kSteps);
      append(what, " m on both sides of the middle");
      if (const Cells *keys = keys_of(call.object<Collection>(kAt))) {
        string message = op_says(call) + "the place ";
        append_excerpt(message, keys->text(row));
        return call.fail(message + " " + what, kAt);
      }
      return fail_row(call, *rows, row, view(what), kAt);
    }
    std::array<std::array<double, 4>, 4> d;
    ground.partials(x, y, 1, d);
    heights.add_float(d[0][0] / kSteps);
    const double length = std::sqrt(d[1][0] * d[1][0] + d[0][1] * d[0][1] + 1);
    /* 0 - v and not -v, which can be -0 */
    const double normal[3] = {(0 - d[1][0]) / length, (0 - d[0][1]) / length, 1 / length};
    normals.add_vector(normal);
  }
  string why;
  CellsPtr height = heights.finish(why), normal = normals.finish(why);
  if (!height || !normal) {
    return call.fail(op_says(call) + why, kAt);
  }
  give_column(call, 0, rows, std::move(height));
  give_column(call, 1, rows, std::move(normal));
}

/* ---- The table ---- */

bool add_terrain_ops(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), column = table.find_type(kColumnType);
  const TypeId body = table.find_type(shape::kBodyType), curve = table.find_type(shape::kCurveType);
  const TypeId frame = table.find_type(kFrameType), profile = table.find_type(shape::kProfileType);
  if (coll == kNoType || column == kNoType || body == kNoType || curve == kNoType || frame == kNoType ||
      profile == kNoType)
  {
    why = "the ops on terrain need the types coll, column, frame, profile, body and curve in the table first";
    return false;
  }
  TypeDef type;
  type.name = kTerrainType;
  type.fns = terrain_fns();
  const TypeId terrain = table.add_type(std::move(type), why);
  if (terrain < 0) {
    return false;
  }
  TypeDef heights;
  heights.name = kHeightGridType;
  heights.kind = TypeKind::Grid;
  const TypeId grid = table.add_type(std::move(heights), why);
  if (grid < 0) {
    return false;
  }
  const auto in = [](const char *name, TypeId of, Value value = Value()) {
    value.type = value.type == kNoType ? kNoType : of;
    return InputDef{name, of, false, std::move(value)};
  };
  const auto optional = [](const char *name, TypeId of) { return InputDef{name, of, true, Value()}; };
  const auto whole = [](int64_t v) {
    Value out;
    out.type = kInt;
    out.i = v;
    return out;
  };
  const auto number = [](double v) {
    Value out;
    out.type = kFloat;
    out.f[0] = v;
    return out;
  };
  Value earth;
  earth.type = kString;
  earth.s = "earth";
  const auto add = [&](const char *name, Vector<InputDef> inputs, Vector<OutputDef> outputs, OpFn fn) {
    OpDef op;
    op.name = name;
    op.inputs = std::move(inputs);
    op.outputs = std::move(outputs);
    op.fn = fn;
    op.tier = OpTier::Exact;
    if (op.inputs[0].type != terrain) {
      op.params.append(ParamDef{"heights", grid, false, Value()});
    }
    return table.add_op(std::move(op), why) >= 0;
  };
  return add("terrain.grid", {in("spacing", kFloat), in("margin", kInt, whole(10))}, {OutputDef{"terrain", terrain}},
             terrain_grid) &&
         add("terrain.body",
             {in("terrain", terrain), in("block", kInt, whole(10)), in("material", kString),
              in("depth", kFloat, number(20)), in("earth", kString, earth)},
             {OutputDef{"body", body}}, terrain_body) &&
         add("ground.height", {in("terrain", terrain), in("at", coll)},
             {OutputDef{"height", column}, OutputDef{"normal", column}}, ground_height) &&
         add("ground.follow",
             {in("terrain", terrain), in("curve", curve), in("spacing", kFloat, number(200)),
              in("above", kFloat, number(0.3))},
             {OutputDef{"curve", curve}}, ground_follow) &&
         add("terrain.level",
             {in("terrain", terrain), in("places", coll), in("widths", column), in("depths", column),
              in("slope", kFloat, number(0.5))},
             {OutputDef{"terrain", terrain}, OutputDef{"deepest_cut", kFloat}, OutputDef{"highest_fill", kFloat}},
             terrain_level) &&
         add("terrain.level_along",
             {in("terrain", terrain), in("curve", curve), in("width", kFloat, number(5)),
              in("slope", kFloat, number(0.5)), in("above", kFloat, number(0)), optional("keep", coll),
              optional("keep_widths", column), optional("keep_depths", column)},
             {OutputDef{"terrain", terrain}, OutputDef{"deepest_cut", kFloat}, OutputDef{"highest_fill", kFloat}},
             terrain_level_along) &&
         add("ground.drape",
             {in("terrain", terrain), in("curve", curve), in("step", kFloat, number(2)),
              in("above", kFloat, number(0))},
             {OutputDef{"curve", curve}}, ground_drape) &&
         add("ground.descend",
             {in("terrain", terrain), in("curve", curve), in("width", kFloat, number(10)),
              in("spacing", kFloat, number(50)), in("below", kFloat, number(0.5)),
              in("least_fall", kFloat, number(0.0005)), in("lowest", kFloat, number(-kMostMetres))},
             {OutputDef{"curve", curve}}, ground_descend) &&
         add("terrain.basin",
             {in("terrain", terrain), in("area", profile), in("frame", frame), in("depth", kFloat, number(2)),
              in("slope", kFloat, number(0.3))},
             {OutputDef{"terrain", terrain}}, terrain_basin);
}

} // namespace ubertopo::terrain
