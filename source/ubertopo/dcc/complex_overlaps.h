#pragma once

/** \file
 * `ubertopo.complex.overlaps`: which objects run into each other, and where
 * (plan 2026-12-24-overlap). It gathers the objects' solids (topo/query/filled.h)
 * and compares the pairs whose boxes meet (topo/query/overlap.h).
 *
 * - Read-only: NoUndo, and every input is NotRemembered.
 * - `objects` empty: every pair of the scene's objects. Else each of them
 *   against every object of the scene, or only against each other
 *   (`onlyEachOther`). Hidden objects count.
 * - An object of the scene whose data isn't a double complex is left out; one
 *   that is given is refused, as is one whose matrix can't be inverted.
 * - What can't be compared, or was judged, is said in `notes`. Out-of-date
 *   regions are rebuilt on a scratch copy: a query doesn't edit.
 * - Bounded: past kListed overlapping pairs the pairs are only decided, not
 *   measured, and once the pairs have used kWork in all, a pair that isn't
 *   decided soon is given up (`undecided`).
 * - A solid is placed when its first pair needs it, and freed after its last. */

#include "ubertopo/dcc/complex_clearance.h"
#include "ubertopo/topo/query/filled.h"
#include "ubertopo/topo/query/overlap.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ubertopo::dcc {

inline constexpr const char *kComplexOverlapsCommand = "ubertopo.complex.overlaps";

namespace overlaps_detail {

/** At most this many pairs are listed. */
inline constexpr size_t kListed = 1000;
/** The work of one call (topo::OverlapOptions::max_work), some 20 s, before pairs are cut short. */
inline constexpr uint64_t kWork = 100000000;
inline constexpr uint64_t kWorkAfter = 200000; /* of a pair, from then on */

inline coredcc::Status error(coredcc::StatusCode code, const std::string &what)
{
  return clearance_detail::error_of(kComplexOverlapsCommand, code, what);
}

/** What one complex block gives every object that shows it. */
struct Source {
  const ComplexBlock<double> *block = nullptr;
  bool read = false;
  topo::SurfaceSet<double> set;
  spatial::Box box; /* of the set's triangles, in the complex's frame */
  bool compared = false;
  std::string note;
};

struct Item {
  coredcc::BlockHandle ob;
  const coredcc::Datablock *object = nullptr;
  topo::Placement place;
  const ComplexBlock<double> *block = nullptr;
  bool asked = false;    /* one of the input's objects */
  std::string unplaced;  /* why it has no placement */
  Source *source = nullptr;
  spatial::Box box; /* in the world; a little too large */
  std::unique_ptr<topo::PlacedSolid> placed;
  int last = -1; /* the last pair that needs it */
  double coarse = 0; /* the tolerance that the pair's coordinates need, when above the requested tolerance */
};

struct Pair {
  int a, b;
};

struct Found {
  int a, b;
  double diameter;
  litestl::math::double3 centre;
  litestl::math::double3 shared; /* the size of the boxes' shared part */
};

/** Fills in an item from an object. False if it shows no live double complex. */
inline bool item_of(coredcc::Context &ctx, coredcc::BlockHandle ob, Item &out)
{
  coredcc::Library &lib = *ctx.library();
  const coredcc::Transformable t = lib.query<coredcc::Transformable>(ob);
  if (!t) {
    return false;
  }
  coredcc::ObjectInfo info;
  coredcc::ChannelBlock channels;
  t.read(info, channels);
  const coredcc::BlockHandle h = lib.find(info.data);
  const coredcc::Datablock *d = h ? lib.get(h) : nullptr;
  out.block = d && d->type() == complex_type<double>() ? complex_block<double>(lib, h) : nullptr;
  if (!out.block) {
    return false;
  }
  out.ob = ob;
  out.object = lib.get(ob);
  const coredcc::Scene *scene = ctx.scene() ? coredcc::Scene::of(lib, ctx.scene()) : nullptr;
  const coredcc::Result<coredcc::TransformState> st = coredcc::computeState(lib, ob, scene ? scene->time() : 0.0);
  litestl::math::mat4d inv;
  if (!st.ok()) {
    out.unplaced = st.status().message();
  }
  else if (!litestl::math::tryInverse(st->world, inv)) {
    out.unplaced = "its matrix can't be inverted";
  }
  else {
    const double *w = st->world;
    for (int r = 0; r < 3; r++) {
      for (int c = 0; c < 4; c++) {
        out.place.m[r][c] = w[4 * c + r];
      }
    }
  }
  return true;
}

/** The objects to compare: the ones asked for, then the scene's others. */
inline coredcc::Status gather(coredcc::Context &ctx, std::vector<Item> &items, bool &all)
{
  using coredcc::StatusCode;
  if (!ctx.library()) {
    return error(StatusCode::FailedPrecondition, "no library");
  }
  coredcc::Library &lib = *ctx.library();
  const double tol = ctx.inputs()->get("tolerance")->asFloat();
  if (!(tol >= 0) || !std::isfinite(tol)) {
    return error(StatusCode::InvalidArgument, "tolerance: it must be 0 or more, and finite");
  }
  const coredcc::PropValue *v = ctx.inputs()->get("objects");
  const size_t given = v && !v->isUndefined() ? v->listSize() : 0;
  std::vector<const coredcc::Datablock *> seen;
  for (size_t i = 0; i < given; i++) {
    const std::string name = "objects[" + std::to_string(i) + "]";
    const coredcc::PropValue one = v->listItem(i);
    const coredcc::StableRef *ref = one.tryPointer();
    if (!ref || ref->isNull()) {
      return error(StatusCode::InvalidArgument, name + ": no object given");
    }
    const coredcc::BlockHandle h =
        ref->owner.kind == coredcc::OwnerKey::Kind::Block ? lib.find(ref->owner.block) : coredcc::BlockHandle();
    const coredcc::Datablock *d = h ? lib.get(h) : nullptr;
    if (!d || d->state() != coredcc::BlockState::Live) {
      return error(StatusCode::FailedPrecondition, name + ": no such object");
    }
    Item it;
    if (!item_of(ctx, h, it)) {
      return error(StatusCode::TypeMismatch, name + ": this isn't an object that shows a complex");
    }
    if (!it.unplaced.empty()) {
      return error(StatusCode::FailedPrecondition, name + ": " + it.unplaced);
    }
    if (std::find(seen.begin(), seen.end(), it.object) == seen.end()) {
      seen.push_back(it.object);
      it.asked = true;
      items.push_back(std::move(it));
    }
  }
  all = given == 0;
  const bool only = ctx.inputs()->get("onlyEachOther")->asBool();
  if (all && only) {
    return error(StatusCode::InvalidArgument, "onlyEachOther: this needs objects. Leave it out to compare the whole scene");
  }
  if (only) {
    return items.size() > 1 ? coredcc::Status()
                            : error(StatusCode::InvalidArgument, "onlyEachOther: this needs two objects or more");
  }
  const coredcc::Scene *scene = ctx.scene() ? coredcc::Scene::of(lib, ctx.scene()) : nullptr;
  if (!scene) {
    return error(StatusCode::FailedPrecondition, "no scene");
  }
  std::sort(seen.begin(), seen.end());
  for (const coredcc::BlockHandle h : scene->objects(lib)) {
    Item it;
    if (!std::binary_search(seen.begin(), seen.end(), lib.get(h)) && item_of(ctx, h, it)) {
      it.asked = all;
      items.push_back(std::move(it));
    }
  }
  return coredcc::Status();
}

/** Whether a face side that was in a region stated solid or empty in @p old,
 * whose regions are out of date, is in one of no known occupancy in @p fresh. */
inline bool lost_statement(const topo::Complex<double> &old, const topo::Complex<double> &fresh)
{
  const auto *c = topo::occupancy_column(old);
  for (uint32_t f = 0; c && f < old.faces.capacity(); f++) {
    for (uint32_t s = 0; old.faces.live(f) && s < 2; s++) {
      const topo::RegionRef r = old.region(topo::FaceRef(f), s);
      if (r.i != 0 && r.i < old.regions.capacity() && old.regions.live(r.i) &&
          topo::occupancy_value((*c)[r.i]) != topo::Occupancy::Unknown &&
          topo::occupancy(fresh, fresh.region(topo::FaceRef(f), s)) == topo::Occupancy::Unknown)
      {
        return true;
      }
    }
  }
  return false;
}

inline void say(std::string &note, const std::string &what)
{
  note += (note.empty() ? "" : ". ") + what;
}

/** Reads a block's solid. */
inline void read(Source &s)
{
  s.read = true;
  const topo::Complex<double> &k = s.block->complex();
  const topo::TessCache<double> &tess = s.block->tess();
  std::optional<topo::Complex<double>> scratch;
  if (k.regions_dirty) {
    scratch.emplace(k);
    topo::RegionReport rr;
    if (!topo::build_regions(*scratch, rr)) {
      s.note = "Not compared: " + occupancy_detail::regions_why(rr);
      return;
    }
    if (lost_statement(k, *scratch)) {
      say(s.note, std::string("Its faces moved, so what was stated solid or empty was judged again. State it with ") +
                      kComplexSetOccupancyCommand);
    }
  }
  const topo::FilledSolid<double> f = topo::filled_solid<double>(scratch ? *scratch : k, tess);
  if (!f.solid.ok()) {
    s.note = "Not compared: it has no closed part that is solid. Its faces may leave a hole, which "
             "ubertopo.complex.validate doesn't count as a fault";
    return;
  }
  s.set = topo::surface_of_solid(f.solid);
  s.set.k = &k; /* rows are the same in both */
  if (!s.set.ok()) {
    s.note = s.set.status == topo::ShapeStatus::Incomplete
                 ? std::string("Not compared: a face has no triangles")
                 : std::string("Not compared: its solid can't be measured (") +
                       topo::shape_status_name(s.set.status) + ")";
    return;
  }
  if (f.loose_faces) {
    say(s.note, std::to_string(f.loose_faces) + " of its faces bound nothing closed, and weren't compared");
  }
  if (f.cavities) {
    say(s.note, std::to_string(f.cavities) + " closed " + (f.cavities == 1 ? "room or cavity" : "rooms or cavities") +
                    " inside it taken as empty");
  }
  if (f.panes) {
    say(s.note, std::string(f.panes == 1 ? "One of these is" : std::to_string(f.panes) + " of these are") +
                    " shut off from the outside only by faces without thickness, such as a window's pane. If solid, state so with " +
                    kComplexSetOccupancyCommand);
  }
  if (f.doubtful) {
    say(s.note, std::to_string(f.doubtful) + (f.doubtful == 1 ? " closed part" : " closed parts") +
                    " taken as solid could be a room. If it is empty, state so with " + kComplexSetOccupancyCommand);
  }
  for (const uint32_t side : s.set.sides) {
    const topo::TessFace<double> t = tess.face(side / 2);
    const double lo[3] = {t.box_min[0], t.box_min[1], t.box_min[2]};
    const double hi[3] = {t.box_max[0], t.box_max[1], t.box_max[2]};
    s.box.add(lo);
    s.box.add(hi);
  }
  s.compared = true;
}

/** The box of @p b placed by @p p, a little too large. */
inline spatial::Box placed_box(const spatial::Box &b, const topo::Placement &p)
{
  spatial::Box out;
  double lo[3], hi[3];
  for (int r = 0; r < 3; r++) {
    lo[r] = hi[r] = p.m[r][3];
    double size = std::fabs(p.m[r][3]);
    for (int c = 0; c < 3; c++) {
      const double x = p.m[r][c] * b.lo[c], y = p.m[r][c] * b.hi[c];
      lo[r] += std::min(x, y);
      hi[r] += std::max(x, y);
      size += std::max(std::fabs(x), std::fabs(y));
    }
    lo[r] -= size * 0x1p-40;
    hi[r] += size * 0x1p-40;
  }
  out.add(lo);
  out.add(hi);
  return out;
}

/** The pairs whose boxes meet and of which one was asked for, by the first's
 * number. */
inline void box_pairs(const std::vector<Item> &items, std::vector<Pair> &out)
{
  std::vector<int> order;
  for (int i = 0; i < int(items.size()); i++) {
    if (items[i].source->compared && items[i].unplaced.empty()) {
      order.push_back(i);
    }
  }
  std::sort(order.begin(), order.end(), [&](int a, int b) { return items[a].box.lo[0] < items[b].box.lo[0]; });
  for (size_t i = 0; i < order.size(); i++) {
    const Item &a = items[order[i]];
    for (size_t j = i + 1; j < order.size() && items[order[j]].box.lo[0] <= a.box.hi[0]; j++) {
      const Item &b = items[order[j]];
      if ((a.asked || b.asked) && a.box.overlaps(b.box)) {
        out.push_back({std::min(order[i], order[j]), std::max(order[i], order[j])});
      }
    }
  }
  std::sort(out.begin(), out.end(), [](const Pair &x, const Pair &y) { return x.a != y.a ? x.a < y.a : x.b < y.b; });
}

inline const topo::PlacedSolid &placed(Item &it)
{
  if (!it.placed) {
    it.placed = std::make_unique<topo::PlacedSolid>();
    topo::place_solid<double>(it.source->set, it.place, *it.placed);
  }
  return *it.placed;
}

/** objectA, objectB, nameA, nameB. */
inline litestl::util::Vector<coredcc::PropValue::Field> pair_fields(const coredcc::Library &lib, const Item &a,
                                                                    const Item &b)
{
  using coredcc::PropValue;
  litestl::util::Vector<PropValue::Field> f;
  f.append({"objectA", coredcc::detail::pointerTo(lib, a.ob)});
  f.append({"objectB", coredcc::detail::pointerTo(lib, b.ob)});
  f.append({"nameA", PropValue::ofString(a.object->name())});
  f.append({"nameB", PropValue::ofString(b.object->name())});
  return f;
}

inline coredcc::PropValue vec(const litestl::math::double3 &v)
{
  return coredcc::PropValue::ofVec3(v[0], v[1], v[2]);
}

} // namespace overlaps_detail

/** Changes nothing (see the file comment). */
struct ComplexOverlaps {
  static constexpr const char *kLabel = kComplexOverlapsCommand;

  coredcc::Status canRun(coredcc::Context &ctx) const
  {
    std::vector<overlaps_detail::Item> items;
    bool all = false;
    return overlaps_detail::gather(ctx, items, all);
  }
  coredcc::Status exec(coredcc::Context &ctx)
  {
    namespace od = overlaps_detail;
    std::vector<od::Item> items;
    bool all = false;
    CDCC_TRY(od::gather(ctx, items, all));
    /* one source a block */
    std::vector<const ComplexBlock<double> *> blocks;
    for (const od::Item &it : items) {
      blocks.push_back(it.block);
    }
    std::sort(blocks.begin(), blocks.end());
    blocks.erase(std::unique(blocks.begin(), blocks.end()), blocks.end());
    std::vector<od::Source> sources(blocks.size());
    int64_t asked = 0, compared = 0;
    for (od::Item &it : items) {
      od::Source &s = sources[std::lower_bound(blocks.begin(), blocks.end(), it.block) - blocks.begin()];
      it.source = &s;
      if (!s.read) {
        s.block = it.block;
        od::read(s);
      }
      if (s.compared && it.unplaced.empty()) {
        it.box = od::placed_box(s.box, it.place);
        compared++;
        asked += it.asked;
      }
    }
    std::vector<od::Pair> pairs;
    od::box_pairs(items, pairs);
    for (int i = 0; i < int(pairs.size()); i++) {
      items[pairs[i].a].last = i;
      items[pairs[i].b].last = i;
    }
    topo::OverlapOptions opt;
    opt.tolerance = ctx.inputs()->get("tolerance")->asFloat();
    double tolerance = opt.tolerance;
    std::vector<od::Found> found;
    std::vector<od::Pair> undecided;
    uint64_t work = 0;
    for (int i = 0; i < int(pairs.size()); i++) {
      const od::Pair p = pairs[i];
      const topo::PlacedSolid &a = od::placed(items[p.a]), &b = od::placed(items[p.b]);
      const topo::Overlap o = topo::overlap(a, b, opt);
      tolerance = std::max(tolerance, o.tolerance);
      for (const int x : {p.a, p.b}) {
        const double least = topo::overlap_slack(*items[x].placed, *items[x].placed);
        items[x].coarse = least > opt.tolerance ? least : 0;
      }
      work += o.work;
      if (work > od::kWork) {
        opt.max_work = opt.measure_work = od::kWorkAfter;
      }
      if (o.status == topo::OverlapStatus::Undecided) {
        undecided.push_back(p);
      }
      else if (o.status == topo::OverlapStatus::Overlapping) {
        od::Found f{p.a, p.b, o.diameter, o.centre, {}};
        for (int c = 0; c < 3; c++) {
          f.shared[c] = std::min(a.bounds.hi[c], b.bounds.hi[c]) - std::max(a.bounds.lo[c], b.bounds.lo[c]);
        }
        found.push_back(f);
        if (found.size() >= od::kListed) {
          opt.measure = 0;
        }
      }
      for (const int x : {p.a, p.b}) {
        if (items[x].last == i) {
          items[x].placed.reset();
        }
      }
    }
    std::stable_sort(found.begin(), found.end(),
                     [](const od::Found &x, const od::Found &y) { return x.diameter > y.diameter; });
    /* pairs with one asked for: all, less those among the others */
    const int64_t others = compared - asked;
    const int64_t count = compared * (compared - 1) / 2 - others * (others - 1) / 2;
    return write(ctx, items, found, undecided, count, compared, tolerance);
  }
  /* coredcc wants these of every command; NoUndo keeps this one out of the history */
  void undo(coredcc::Context &)
  {
  }
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard()
  {
  }

  static coredcc::lbt::Struct<ComplexOverlaps> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<ComplexOverlaps>("ubertopo::dcc::ComplexOverlaps", sizeof(ComplexOverlaps));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }

private:
  static coredcc::Status write(coredcc::Context &ctx, const std::vector<overlaps_detail::Item> &items,
                               const std::vector<overlaps_detail::Found> &found,
                               const std::vector<overlaps_detail::Pair> &undecided, int64_t pairs, int64_t compared,
                               double tolerance)
  {
    using coredcc::PropValue;
    namespace od = overlaps_detail;
    const coredcc::Library &lib = *ctx.library();
    litestl::util::Vector<PropValue> list, open, notes;
    for (size_t i = 0; i < std::min(found.size(), od::kListed); i++) {
      const od::Found &x = found[i];
      auto f = od::pair_fields(lib, items[x.a], items[x.b]);
      f.append({"ballDiameter", PropValue::ofFloat(x.diameter)});
      f.append({"point", od::vec(x.centre)});
      f.append({"sharedBox", od::vec(x.shared)});
      list.append(PropValue::ofStruct(std::move(f)));
    }
    for (size_t i = 0; i < std::min(undecided.size(), od::kListed); i++) {
      open.append(PropValue::ofStruct(od::pair_fields(lib, items[undecided[i].a], items[undecided[i].b])));
    }
    for (const od::Item &it : items) {
      const bool placed = it.unplaced.empty();
      std::string note = placed ? it.source->note : "Not compared: " + it.unplaced;
      if (it.coarse > 0) {
        char text[160];
        std::snprintf(text, sizeof(text),
                      "Its numbers are too coarse for the tolerance, so overlaps with it under %.3g wide weren't found",
                      it.coarse);
        od::say(note, text);
      }
      if (note.empty()) {
        continue;
      }
      litestl::util::Vector<PropValue::Field> f;
      f.append({"object", coredcc::detail::pointerTo(lib, it.ob)});
      f.append({"name", PropValue::ofString(it.object->name())});
      f.append({"compared", PropValue::ofBool(placed && it.source->compared)});
      f.append({"note", PropValue::ofString(note)});
      notes.append(PropValue::ofStruct(std::move(f)));
    }
    coredcc::PropertyBag &out = *ctx.outputs();
    CDCC_TRY(out.set("overlapCount", PropValue::ofInt(int64_t(found.size()))));
    CDCC_TRY(out.set("undecidedCount", PropValue::ofInt(int64_t(undecided.size()))));
    CDCC_TRY(out.set("pairCount", PropValue::ofInt(pairs)));
    CDCC_TRY(out.set("objectCount", PropValue::ofInt(compared)));
    CDCC_TRY(out.set("overlaps", PropValue::ofList(std::move(list))));
    CDCC_TRY(out.set("undecided", PropValue::ofList(std::move(open))));
    CDCC_TRY(out.set("notes", PropValue::ofList(std::move(notes))));
    return out.set("tolerance", PropValue::ofFloat(tolerance));
  }
};

/** Registers `ubertopo.complex.overlaps`. */
inline coredcc::Status register_complex_overlaps(coredcc::Runtime &rt)
{
  using coredcc::PropAccess;
  using coredcc::PropertyDef;
  using coredcc::PropValue;
  const auto object = [](const char *n, const char *what) {
    return PropertyDef::pointerProp(n, coredcc::StructId()).access(PropAccess::Optional).description(what);
  };
  const auto name = [](const char *n, const char *what) { return PropertyDef::stringProp(n).description(what); };
  coredcc::CommandDef def(kComplexOverlapsCommand);
  def.uiName("Overlaps")
      .description("Finds objects that run into each other: every pair of the scene, or the given objects against the "
                   "scene. Objects that only touch, such as a chair standing on a floor, don't overlap. Compares "
                   "solids: an object inside another's walls or body overlaps it, one in a closed room of it doesn't. "
                   "Read notes for objects that couldn't be compared. Parts within one object aren't compared with "
                   "each other. Changes nothing")
      .flags(coredcc::CommandFlags::NoUndo)
      .input(PropertyDef::listProp("objects", PropertyDef::pointerProp("object", coredcc::StructId())
                                                  .access(PropAccess::Optional))
                 .defaultValue(PropValue::ofList({}))
                 .description("The objects to check, each against every object of the scene, hidden ones too. Empty: all "
                              "objects of the scene")
                 .access(PropAccess::NotRemembered))
      .input(PropertyDef::boolProp("onlyEachOther")
                 .defaultValue(PropValue::ofBool(false))
                 .description("Compare the given objects only with each other. Needs objects")
                 .access(PropAccess::NotRemembered))
      .input(PropertyDef::floatProp("tolerance")
                 .defaultValue(PropValue::ofFloat(1e-6))
                 .description("Ignore overlaps in which no ball wider than this fits, in world units. Raise it for round "
                              "parts that fit into each other, such as a pin in a hole: they are compared as flat "
                              "facets, which overlap a little")
                 .access(PropAccess::NotRemembered))
      .output(PropertyDef::intProp("overlapCount").description("How many pairs overlap"))
      .output(PropertyDef::intProp("pairCount").description("How many pairs were compared"))
      .output(PropertyDef::intProp("objectCount").description("How many objects were compared"))
      .output(PropertyDef::listProp(
                  "overlaps",
                  PropertyDef::structProp(
                      "overlap",
                      {object("objectA", "One object"), object("objectB", "The other object"),
                       name("nameA", "The name of objectA"), name("nameB", "The name of objectB"),
                       PropertyDef::floatProp("ballDiameter")
                           .description("The diameter of the widest ball found inside both: how thick the shared part is "
                                        "at least. It isn't how far to move one of them"),
                       PropertyDef::vecProp("point", 3).description("That ball's centre, in the world: a point in both"),
                       PropertyDef::vecProp("sharedBox", 3)
                           .description("The size along x, y and z of what the objects' bounding boxes share. The overlap "
                                        "is no larger than this")}))
                  .description("The pairs that overlap, the thickest first; at most 1000. Once that many are found, the "
                               "others aren't measured, so their ballDiameter is only over the tolerance"))
      .output(PropertyDef::intProp("undecidedCount")
                  .description("How many pairs were given up without an answer. Raise tolerance or check fewer objects"))
      .output(PropertyDef::listProp("undecided",
                                    PropertyDef::structProp("pair", {object("objectA", "One object"),
                                                                     object("objectB", "The other object"),
                                                                     name("nameA", "The name of objectA"),
                                                                     name("nameB", "The name of objectB")}))
                  .description("The pairs that were given up; at most 1000"))
      .output(PropertyDef::listProp(
                  "notes", PropertyDef::structProp(
                               "note", {object("object", "The object"), name("name", "Its name"),
                                        PropertyDef::boolProp("compared")
                                            .description("False if it was left out of every pair"),
                                        name("note", "What was left out or assumed")}))
                  .description("Objects that weren't compared, or only in part or coarsely, and closed rooms that were "
                               "taken as empty"))
      .output(PropertyDef::floatProp("tolerance")
                  .description("The largest tolerance used: more than the input if some objects' numbers are too coarse "
                               "for it, far from the origin. Notes name them"));
  return coredcc::addNativeCommand<ComplexOverlaps>(rt, std::move(def)).status();
}

} // namespace ubertopo::dcc
