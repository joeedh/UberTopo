/* extrude: storeys on an outline (docs/plans/2026-12-24-simple-building/ops.md). */

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/faces/shape_maker.h"
#include "ubertopo/shape/faces/shape_ops.h"
#include "ubertopo/shape/profile/profile.h"
#include "ubertopo/shape/units.h"

namespace ubertopo::shape {

using namespace proc;

namespace {

/* The inputs. */
constexpr int kProfile = 0, kStoreys = 1, kBase = 2, kParapet = 3;

struct Extrude {
  OpCall &call;
  const Profile &outline;
  const Collection &storeys;
  /* the storeys' columns */
  const Cells &heights, &numbers;

  ShapeMaker maker;
  /* in steps: the floor of each storey, then the roof */
  Vector<int32_t> levels;
  /* the outline, in steps */
  Vector<StepPoint> plan;
  /* the numbers of the points at the outline's corners, at the height that was made last and at the one below */
  Vector<int> above, below;

  bool find_levels();
  bool find_plan();
  template <typename MakeId> void add_level(int32_t z, const MakeId &make_id);
  /* The outline at the height made last, seen from above, or from below. */
  FaceLoops flat(bool from_above) const;
  /* The upright face over the side that starts at @p corner. */
  FaceLoops upright(int corner) const;
  PersistentId space(int storey) const
  {
    return storey < 0 || storey >= storeys.size() ? PersistentId() : spaces[storey];
  }
  FaceValues values(const char *name, int storey) const;
  void add_flat(PersistentId id, Hash128 draw_key, const char *name, int storey, int above_storey);
  void run();

  Vector<PersistentId> spaces;
};

} // namespace

static Hash128 key_of(std::string_view what, Hash128 a)
{
  return ident::derive(ident::tag::ProcDraw, what, a);
}

/* False if it is beyond the grid. */
static bool on_grid(double metres, int32_t &out)
{
  constexpr double kMost = double(kMaxSteps) * kStep;
  if (!(metres >= -kMost && metres <= kMost)) {
    return false;
  }
  out = int32_t(to_steps(metres));
  return true;
}

bool Extrude::find_levels()
{
  double height = call.number(kBase);
  for (int i = 0; i <= storeys.size(); i++) {
    int32_t level = 0;
    if (!on_grid(height, level)) {
      string message = op_says(call) + "a level is at ";
      append_float(message, height);
      append(message, " m, but a shape ends 8192 m above and below 0");
      call.fail(std::move(message), i == 0 ? kBase : kStoreys);
      return false;
    }
    levels.append(level);
    if (i == storeys.size()) {
      break;
    }
    if (!(heights.as_float(i) >= kLeastLength)) {
      string message = op_says(call) + "storey ";
      append_int(message, numbers.whole(i));
      append(message, " (row ");
      append_int(message, i);
      append(message, ") has the height ");
      append_float(message, heights.as_float(i));
      append(message, ", but it has to be at least 0.01 m");
      call.fail(std::move(message), kStoreys);
      return false;
    }
    height += heights.as_float(i);
  }
  const double parapet = call.number(kParapet);
  if (parapet != 0 && !(parapet >= kLeastLength)) {
    string message = op_says(call) + "the parapet is ";
    append_float(message, parapet);
    append(message, " m high, but it has to be at least 0.01 m, or 0 for none");
    call.fail(std::move(message), kParapet);
    return false;
  }
  if (parapet != 0) {
    int32_t rim = 0;
    if (!on_grid(height + parapet, rim)) {
      call.fail(op_says(call) + "the parapet ends more than 8192 m above 0", kParapet);
      return false;
    }
    levels.append(rim);
  }
  return true;
}

bool Extrude::find_plan()
{
  for (int i = 0; i < outline.size(); i++) {
    StepPoint p;
    if (!on_grid(outline.x(i), p.x) || !on_grid(outline.y(i), p.y)) {
      string message = op_says(call) + "the corner ";
      append_excerpt(message, outline.key(i));
      append(message, " is more than 8192 m from the origin; frame.fit moves an outline there");
      call.fail(std::move(message), kProfile);
      return false;
    }
    plan.append(p);
  }
  return true;
}

template <typename MakeId> void Extrude::add_level(int32_t z, const MakeId &make_id)
{
  below = above;
  above.clear();
  for (int i = 0; i < outline.size(); i++) {
    above.append(maker.point(make_id(outline.id(i)), StepPoint{plan[i].x, plan[i].y, z}));
  }
}

FaceLoops Extrude::flat(bool from_above) const
{
  FaceLoops out;
  for (int ring = 0; ring < outline.rings(); ring++) {
    const int from = outline.start(ring), end = outline.start(ring + 1);
    Vector<int> loop;
    for (int i = from; i < end; i++) {
      loop.append(above[from_above ? i : end - 1 - (i - from)]);
    }
    out.append(std::move(loop));
  }
  return out;
}

FaceLoops Extrude::upright(int corner) const
{
  const int next = outline.next(corner);
  Vector<int> loop;
  for (const int point : {below[corner], below[next], above[next], above[corner]}) {
    loop.append(point);
  }
  FaceLoops out;
  out.append(std::move(loop));
  return out;
}

FaceValues Extrude::values(const char *name, int storey) const
{
  FaceValues v;
  v.name = name;
  v.storey = (*storeys.ids())[storey];
  v.number = numbers.whole(storey);
  return v;
}

/* A floor or the roof. Its front is up: there is the storey @p above_storey, and below it the one before. */
void Extrude::add_flat(PersistentId id, Hash128 draw_key, const char *name, int storey, int above_storey)
{
  FaceValues v = values(name, storey);
  v.side[0] = space(above_storey);
  v.side[1] = space(above_storey - 1);
  maker.add_face(id, draw_key, std::move(v), flat(true));
}

void Extrude::run()
{
  const int count = storeys.size(), corners = outline.size();
  for (int i = 0; i < count; i++) {
    const PersistentId storey = (*storeys.ids())[i];
    spaces.append(call.make_id("space", storey));
    SpaceValues v;
    v.storey = storey;
    v.number = numbers.whole(i);
    maker.add_space(spaces[i], key_of("space", (*storeys.draw_keys())[i]), std::move(v));
  }
  const auto add_floor_points = [&](int storey) {
    const PersistentId id = (*storeys.ids())[storey];
    add_level(levels[storey], [&](PersistentId corner) { return call.make_id("bottom", corner, id); });
  };
  add_floor_points(0);
  for (int i = 0; i < count; i++) {
    const PersistentId storey = (*storeys.ids())[i];
    const Hash128 storey_key = (*storeys.draw_keys())[i];
    add_flat(call.make_id("floor", storey), key_of("floor", storey_key), "floor", i, i);
    if (i + 1 < count) {
      add_floor_points(i + 1);
    }
    else {
      add_level(levels[count], [&](PersistentId corner) { return call.make_id("top", corner); });
    }
    for (int c = 0; c < corners; c++) {
      FaceValues v = values("wall", i);
      v.corner = make_string(outline.key(c));
      v.side[1] = spaces[i];
      maker.add_face(call.make_id("wall", outline.id(c), storey),
                     ident::derive(ident::tag::ProcDraw, "wall", outline.draw_key(c), storey_key), std::move(v),
                     upright(c));
    }
  }
  add_flat(call.make_id("roof"), ident::derive(ident::tag::ProcDraw, "roof"), "roof", count - 1, count);
  if (int(levels.size()) > count + 1) {
    add_level(levels[count + 1], [&](PersistentId corner) { return call.make_id("rim", corner); });
    for (int c = 0; c < corners; c++) {
      FaceValues v = values("parapet", count - 1);
      v.corner = make_string(outline.key(c));
      maker.add_face(call.make_id("parapet", outline.id(c)), key_of("parapet", outline.draw_key(c)), std::move(v),
                     upright(c));
    }
  }
  string why;
  ObjectPtr made = maker.finish(why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

void extrude(OpCall &call)
{
  const Profile &outline = call.object<Profile>(kProfile);
  const Collection &storeys = call.object<Collection>(kStoreys);
  const Cells *heights = number_column(call, kStoreys, "height");
  const Cells *numbers = heights ? typed_column(call, kStoreys, "number", CellType::Int) : nullptr;
  if (!numbers) {
    return;
  }
  if (storeys.size() == 0) {
    return call.fail(op_says(call) + "there are no storeys", kStoreys);
  }
  /* the points and the faces of each storey, and its space; the same again covers the roof and the parapet */
  if (!check_row_count(call, (int64_t(storeys.size()) + 2) * (2 * int64_t(outline.size()) + 2))) {
    return;
  }
  Extrude e{call, outline, storeys, *heights, *numbers, {}, {}, {}, {}, {}, {}};
  if (e.find_levels() && e.find_plan()) {
    e.run();
  }
}

} // namespace ubertopo::shape
