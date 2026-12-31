/* water.body */

#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/gen/water/water_body.h"
#include "ubertopo/gen/water/water_ops.h"
#include "ubertopo/proc/nodes/columns/column_call.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::water {

using namespace proc;
using shape::BodyFault;
using shape::BodyParts;
using terrain::append_metres;
using terrain::Terrain;

namespace {

class NodeIds final : public WaterIds {
public:
  explicit NodeIds(OpCall &call) : call_(call) {}
  PersistentId surface(PersistentId lake, const BodyCells::Part &part) override
  {
    return call_.make_id("surface", lake, part.block_row, part.block_column, part.number);
  }
  PersistentId bed(PersistentId lake, const BodyCells::Part &part) override
  {
    return call_.make_id("bed", lake, part.block_row, part.block_column, part.number);
  }
  PersistentId side(int row, int column, bool north) override
  {
    return call_.make_id("side", row, column, int(north));
  }
  PersistentId corner(int row, int column) override
  {
    return call_.make_id("corner", row, column);
  }
  PersistentId low_corner(int row, int column) override
  {
    return call_.make_id("low_corner", row, column);
  }
  PersistentId space(PersistentId lake, int number) override
  {
    return call_.make_id("water", lake, number);
  }

private:
  OpCall &call_;
};

} // namespace

/* ---- Messages ---- */

/* `the lake "north"`, or one without a key by its id. */
static void append_lake(string &out, const Water &water, int source)
{
  const WaterSource &lake = water.sources()[source - 1];
  if (lake.key.size() > 0) {
    append(out, "the lake ");
    append_excerpt(out, view(lake.key));
    return;
  }
  append(out, "the lake with the id ");
  append_hash(out, lake.id);
}

/* ` near x 12.5 m and y -3 m` */
static void append_near(string &out, double x, double y)
{
  append(out, " near x ");
  append_metres(out, x);
  append(out, " and y ");
  append_metres(out, y);
}

static void fail_close(OpCall &call, const Terrain &terrain, const Water &water, int steps, const CellConflict &conflict)
{
  const bool swap = water.sources()[conflict.b - 1].level < water.sources()[conflict.a - 1].level;
  const double gap = terrain.spacing() / steps;
  string message = op_says(call);
  append_lake(message, water, swap ? conflict.b : conflict.a);
  append(message, " and ");
  append_lake(message, water, swap ? conflict.a : conflict.b);
  append(message, " have different levels and are too close together");
  append_near(message, (conflict.column + 0.5 - (water.columns() - 1) * steps / 2.0) * gap,
              (conflict.row + 0.5 - (water.rows() - 1) * steps / 2.0) * gap);
  append(message, " for steps = ");
  append_int(message, steps);
  append(message, ": the water of each goes up to ");
  append_metres(message, 3 * gap);
  append(message, " into the land between them");
  append(message, steps < kFine ? ". With steps = 4 it goes half as far, and there is room for both" : "");
  call.fail(std::move(message), 1);
}

/* What build_body() has against the parts. Nothing is known that leads to this. */
static void fail_fault(OpCall &call, const BodyFault &fault, const Vector<std::pair<double, double>> &places)
{
  string message = op_says(call) + "no body can be made of the water";
  if (fault.faces.size() > 0) {
    const auto &[x, y] = places[int(fault.faces[0])];
    append_near(message, x, y);
  }
  append(message, ": ");
  append(message, fault.text.size() > 0 ? view(fault.text) : std::string_view("its faces don't enclose it"));
  call.fail(std::move(message), 1);
}

/* The first corner of each face, in metres. */
static Vector<std::pair<double, double>> places_of(const BodyParts &parts)
{
  Vector<std::pair<double, double>> out;
  int corner = 0, loop = 0;
  for (const BodyParts::Face &face : parts.faces) {
    const auto &at = parts.vertices[int(parts.corners[corner])].at;
    out.append({double(at[0].raw) / terrain::kSteps, double(at[1].raw) / terrain::kSteps});
    for (uint32_t l = 0; l < face.loops; l++) {
      corner += int(parts.loop_sizes[loop++]);
    }
  }
  return out;
}

/* ---- The op ---- */

void water_body(OpCall &call)
{
  constexpr int kTerrain = 0, kWater = 1, kStepsInput = 2, kMaterial = 3;
  const Terrain &terrain = call.object<Terrain>(kTerrain);
  const Water &water = call.object<Water>(kWater);
  const int64_t steps = call.input(kStepsInput).value().i;
  if (steps != 2 && steps != kFine) {
    string message = op_says(call) + "steps is ";
    append_int(message, steps);
    append(message, ", and it has to be 4, or 2 for very large lakes");
    return call.fail(std::move(message), kStepsInput);
  }
  if (!check_ground(call, kWater, terrain)) {
    return;
  }
  BodyCells cells;
  CellConflict conflict;
  if (!cells.make(water, int(steps), conflict)) {
    return fail_close(call, terrain, water, int(steps), conflict);
  }
  if (cells.pieces().size() == 0) {
    return call.fail(op_says(call) + (water.sources().size() == 0 ?
                                          "there is no lake in the water, and a body needs one" :
                                          "all of the water is beyond the edge of the tile"),
                     kWater);
  }
  const WaterLines lines = find_lines(cells);
  if (!check_row_count(call, lines.count(cells))) {
    return;
  }
  NodeIds ids(call);
  BodyParts parts;
  string why;
  if (!water_parts(terrain, water, cells, lines, call.input(kMaterial).value().s, ids, parts, why)) {
    return call.fail(op_says(call) + why, kWater);
  }
  const Vector<std::pair<double, double>> places = places_of(parts);
  shape::Body body;
  uint32_t bent = 0;
  BodyFault fault;
  if (!shape::build_body(std::move(parts), body, bent, fault)) {
    return fail_fault(call, fault, places);
  }
  call.give(0, make_object(std::move(body)));
}

} // namespace ubertopo::water
