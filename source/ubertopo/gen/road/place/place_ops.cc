#include "ubertopo/gen/road/place/place_ops.h"

#include "ubertopo/gen/road/place/place_corridor.h"
#include "ubertopo/proc/nodes/columns/column_call.h"

namespace ubertopo::road {

using namespace proc;

namespace {

class NodeIds final : public PlaceIds {
public:
  explicit NodeIds(OpCall &call) : call_(call) {}
  PersistentId make(const PlaceName &name) override
  {
    static const Station kNone;
    const Station &station = name.station ? *name.station : kNone;
    return call_.make_id(name.what, int(station.after_bend), view(station.bend), station.number, name.key, name.number,
                         name.of);
  }

private:
  OpCall &call_;
};

} // namespace

/* The one table of the faces that were made. */
static ObjectPtr table_of(const PlacedRoad &road, string &why)
{
  const int count = int(road.faces.size());
  Rows rows(count);
  CellsBuilder classes(CellType::String, count), materials(CellType::String, count), keys(CellType::String, count),
      numbers(CellType::Int, count);
  for (const PlacedFace &face : road.faces) {
    rows.add(face.id, face.draw_key);
    classes.add_text(view(face.face_class));
    materials.add_text(view(face.material));
    keys.add_text(view(face.key));
    numbers.add_int(face.number);
  }
  Collection out(std::move(rows));
  for (const auto &[name, cells] : {std::pair<const char *, CellsPtr>{"class", classes.finish(why)},
                                    {"material", materials.finish(why)},
                                    {"key", keys.finish(why)},
                                    {"number", numbers.finish(why)}})
  {
    if (!cells) {
      return ObjectPtr();
    }
    out.set(name, cells);
  }
  return make_object(std::move(out));
}

void corridor_place(OpCall &call)
{
  constexpr int kGround = 0, kCorridor = 1;
  constexpr int kFull = 1; /* the item of the parameter `check` */
  const Corridor &corridor = call.object<Corridor>(kCorridor);
  string why;
  Ground ground;
  const auto refuse_ground = [&](std::string_view what) {
    call.fail(op_says(call) + "`ground` " + make_string(what), kGround);
  };
  if (!read_ground(call.object<shape::Body>(kGround), ground, why)) {
    return refuse_ground(view(why));
  }
  /* the hash that the terrain had as an input of corridor.fit */
  const Datum terrain(call.table(), call.table().find_type(terrain::kTerrainType), ground.terrain, IdBook(), false);
  if (!(terrain.content_hash() == corridor.terrain)) {
    return refuse_ground("belongs to another terrain than `corridor`");
  }
  if (!check_row_count(call, count_ids(corridor))) {
    return;
  }
  NodeIds ids(call);
  PlacedRoad road;
  if (!place_corridor(std::move(ground), corridor, ids, road, why)) {
    return call.fail(op_says(call) + why, kCorridor);
  }
  shape::Body body;
  if (!build_placed(road, call.param(0).i == kFull, body, why)) {
    return call.fail(op_says(call) + why, kCorridor);
  }
  ObjectPtr table = table_of(road, why);
  if (!table) {
    return call.fail(op_says(call) + why, kCorridor);
  }
  call.give(0, make_object(std::move(body)));
  call.give(1, std::move(table));
}

} // namespace ubertopo::road
