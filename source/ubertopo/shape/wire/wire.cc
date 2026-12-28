/* wire.span: a wire between two frames for each row, as an instance of a body with one edge. */

#include "ubertopo/shape/wire/wire.h"

#include "ubertopo/curves/catenary.h"
#include "ubertopo/proc/nodes/place/placement.h"
#include "ubertopo/shape/body/body.h"
#include "ubertopo/shape/units.h"

#include "litestl/math/detmath.h"
#include "litestl/util/map.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

constexpr int kPairs = 0, kSag = 1, kRadius = 2, kOfSpan = 3, kMaterial = 4;
constexpr const char *kToFrame = "to_frame";
constexpr std::string_view kToPrefix = "to_";
/* What curve.stations calls the ref to the next row. */
constexpr std::string_view kNextColumn = "next";

/* ---- One wire ---- */

/** All that a wire's shape depends on, in steps: how far the second end is from the first in plan and in height, and
 * the sag. */
struct Hang {
  int64_t along = 0, up = 0, sag = 0;

  /** The straight line between the ends. */
  double span() const
  {
    return std::sqrt(double(along) * double(along) + double(up) * double(up));
  }
  Hash128 hash() const
  {
    Hasher128 h(ident::tag::ProcColumn);
    h.str("wire").i64(along).i64(up).i64(sag);
    return h.finish();
  }
};

/** What all wires of a call have in common. The ids are the same in all prototypes, so equal wires are equal bodies.
 * With a Hang it is all that a wire depends on, so what is added here has to go into hash() too. */
struct WireKind {
  PersistentId wire, ends[2];
  double radius = 0;
  string material;
  TypeId type = kNoType;
  /** The definition that the op is in, which the ids belong to. */
  IdBook book;

  Hash128 hash() const
  {
    Hasher128 h(ident::tag::ProcColumn);
    h.str("wire kind").h128(wire).h128(ends[0]).h128(ends[1]).f64_bits(radius).str(view(material)).i32(book.depth);
    return h.finish();
  }
};

/* How far the curve goes below its first end, in steps. */
static double depth_of(const curves::Catenary3 &curve)
{
  if (!(curve.c > 0)) {
    return 0;
  }
  const double s = litestl::math::detmath::sinh(std::min(curve.c, curve.d) / (2 * curve.a));
  /* without the lowest point, the second end is the lowest one */
  return curve.c < curve.d ? 2 * curve.a * s * s : std::max(0.0, curve.A[2] - curve.B[2]);
}

/* Null, with a reason, if there is no such wire. */
static ObjectPtr make_wire(const OpTable &table, const WireKind &kind, const Hang &hang, string &why)
{
  constexpr double kGrid = 0x1p26 - 2; /* steps. A point of the curve is rounded, so it needs some room */
  const double from[3] = {0, 0, 0}, to[3] = {double(hang.along), 0, double(hang.up)};
  curves::Catenary3 curve;
  if (const char *error = curves::Catenary3::from_sag(from, to, double(hang.sag), curve)) {
    why = string("its curve can't be found: ") + error;
    return ObjectPtr();
  }
  if (const double depth = depth_of(curve); !(depth <= kGrid)) {
    why = "it would hang down to ";
    append_float(why, depth * kStep);
    append(why, " m below its first end, but a body only has room for 8192 m");
    return ObjectPtr();
  }
  using C = geom::Lattice;
  BodyParts parts;
  parts.vertices.append(BodyParts::Vertex{kind.ends[0], geom::Point<C>(C(0), C(0), C(0))});
  parts.vertices.append(
      BodyParts::Vertex{kind.ends[1], geom::Point<C>(C(int32_t(hang.along)), C(0), C(int32_t(hang.up)))});
  BodyParts::Wire wire;
  wire.id = kind.wire;
  wire.from = 0;
  wire.to = 1;
  wire.catenary = curve.a;
  wire.radius = kind.radius;
  wire.draw_key = ident::derive(ident::tag::ProcDraw, "wire");
  parts.wires.append(wire);
  parts.materials.append(kind.material);
  Body body;
  uint32_t bent = 0;
  BodyFault fault;
  if (!build_body(std::move(parts), body, bent, fault)) {
    why = fault.text;
    return ObjectPtr();
  }
  Datum content(table, kind.type, make_object(std::move(body)), kind.book, true);
  return make_object(Prototype(table, std::move(content), {}));
}

/* ---- The spans ---- */

/** The sag of the op's inputs. */
struct Sag {
  double metres = 0;
  /** The span that it holds for, or 0: every span has it. */
  double of_span = 0;
};

static void append_metres(string &out, const char *before, double metres, const char *after)
{
  append(out, before);
  append_float(out, metres);
  append(out, after);
}

/* The inputs that are the same for all wires. */
static bool check_inputs(OpCall &call, const Sag &sag, double radius)
{
  string message = op_says(call);
  int blamed = -1;
  if (!(radius > 0)) {
    append_metres(message, "radius is ", radius, ", but has to be above 0");
    blamed = kRadius;
  }
  else if (sag.of_span != 0 && !(sag.of_span >= kLeastLength && sag.of_span <= kMostSpan)) {
    append_metres(message, "of_span is ", sag.of_span, ", but has to be 0 or from 0.01 to 8000 m");
    blamed = kOfSpan;
  }
  else if (!(sag.metres >= kLeastSag)) {
    append_metres(message, "sag is ", sag.metres, ", but has to be at least 0.001 m");
    blamed = kSag;
  }
  else if (sag.of_span != 0 && sag.metres > sag.of_span) {
    append_metres(message, "sag is ", sag.metres, " m");
    append_metres(message, ", which is more than of_span, ", sag.of_span, " m");
    blamed = kSag;
  }
  else {
    return true;
  }
  call.fail(std::move(message), blamed);
  return false;
}

/* The wire from @p from to @p to, and the frame of its instance. False, with a reason, if there is none. */
static bool find_hang(const double from[3], const double to[3], const Sag &sag, Hang &out, Frame &frame, string &why)
{
  const double x = to[0] - from[0], y = to[1] - from[1], z = to[2] - from[2];
  const double flat = std::sqrt(x * x + y * y), straight = std::sqrt(flat * flat + z * z);
  if (!(straight <= kMostSpan + kStep)) { /* also if it is too large for a number */
    why = "its ends are more than 8000 m apart";
    return false;
  }
  out.along = to_steps(flat);
  out.up = to_steps(z);
  if (out.along < to_steps(kLeastLength)) {
    append_metres(why, "its ends are ", flat, " m apart in plan, which is less than 1 cm");
    return false;
  }
  const double span = out.span();
  if (span > kMostSpan / kStep + 0.5) {
    why = "its ends are more than 8000 m apart";
    return false;
  }
  if (sag.of_span == 0) {
    if (!(sag.metres <= straight + kStep)) {
      append_metres(why, "its span is ", straight, " m");
      append_metres(why, ", which is less than the sag, ", sag.metres, " m");
      return false;
    }
    /* the rounded ends can be a little closer than the real ones */
    out.sag = std::min(to_steps(sag.metres), to_steps(span * kStep));
  }
  else {
    const double ratio = span * kStep / sag.of_span;
    out.sag = to_steps(std::clamp(sag.metres * ratio * ratio, kLeastSag, span * kStep));
  }
  const double ahead[3] = {x, y, 0}, up[3] = {0, 0, 1};
  if (const DirectionFault fault = frame_from_directions(from, ahead, up, frame); fault != DirectionFault::None) {
    why = direction_fault_text(fault);
    return false;
  }
  return true;
}

/* ---- The op ---- */

/* The columns of the pairs that also hold for the wires. The others describe the connectors at the ends, and a host
 * would report a wire with them as being in the wrong place, or give it the size of a pole. */
static bool is_kept(std::string_view name)
{
  constexpr const char *kDropped[] = {
      kFrameColumn,         kPrototypeColumn,     kMirroredColumn,   kConnectorOfColumn,
      kConnectorColumn,     kConnectorKindColumn, kAttachedToColumn, kAttachedConnectorColumn,
      kMateConnectorColumn, kMateOffsetColumn,    kScaleColumn,      kMateColumn,
      kMateValueColumn,     kMateMinColumn,       kMateMaxColumn,    kMateNameColumn};
  return !name.starts_with(kToPrefix) &&
         std::none_of(std::begin(kDropped), std::end(kDropped), [&](const char *dropped) { return name == dropped; });
}

/* A ref to a pair becomes one to its wire. Any other stays, as it may name a row of another collection. But `next`
 * names the next connector, so without a wire there it becomes null. */
static CellsPtr refs_to_wires(const Cells &refs, bool is_next, const litestl::util::Map<PersistentId, int> &places,
                              const Collection &out)
{
  CellsBuilder made(CellType::Ref, out.size());
  for (const PersistentId &id : refs.refs()->all()) {
    const int *row = places.lookup_ptr(id);
    made.add_ref(row ? (*out.ids())[*row] : is_next ? ident::kNoId : id);
  }
  string why;
  return made.finish(why); /* refs are always good */
}

static void wire_span(OpCall &call)
{
  const Placements pairs = read_placements(call, kPairs, PlacementRows::FramesOnly);
  const Cells *to_frames = pairs ? typed_column(call, kPairs, kToFrame, CellType::Frame) : nullptr;
  const Sag sag = {call.number(kSag), call.number(kOfSpan)};
  if (!to_frames || !check_inputs(call, sag, call.number(kRadius)) || !check_row_count(call, pairs.size())) {
    return;
  }
  const int count = pairs.size();
  WireKind kind;
  kind.wire = call.make_id("wire");
  kind.ends[0] = call.make_id("end", 0);
  kind.ends[1] = call.make_id("end", 1);
  kind.radius = call.number(kRadius);
  kind.material = call.input(kMaterial).value().s;
  kind.type = call.table().find_type(kBodyType);
  kind.book.depth = call.input(kPairs).book().depth;

  const Hash128 kind_hash = kind.hash();
  const TypeId proto = call.table().find_type(kProtoType);

  Rows rows(count);
  CellsBuilder frames(CellType::Frame, count), prototypes(CellType::Prototype, count);
  litestl::util::Map<Hash128, ObjectPtr> made;
  litestl::util::Map<PersistentId, int> places;
  places.reserve(size_t(count));
  for (int row = 0; row < count; row++) {
    Hang hang;
    Frame frame;
    string why;
    if (!find_hang(pairs.frame(row).at, frame_in(*to_frames, row).at, sag, hang, frame, why)) {
      return fail_placement(call, pairs, row, view(why), kPairs);
    }
    const Hash128 key = hang.hash();
    const ObjectPtr *prototype = made.lookup_ptr(key);
    if (!prototype) {
      const Hash128 kept_as = Hasher128(ident::tag::ProcColumn).h128(kind_hash).h128(key).finish();
      ObjectPtr wire = call.find_kept("wire", kept_as).shared_object();
      if (!wire) {
        wire = make_wire(call.table(), kind, hang, why);
        if (!wire) {
          return fail_placement(call, pairs, row, view(why), kPairs);
        }
        call.keep("wire", kept_as, Datum(call.table(), proto, wire, IdBook(), false));
      }
      made.add(key, std::move(wire));
      prototype = made.lookup_ptr(key);
    }
    rows.add(call.make_id(pairs.id(row)),
             ident::derive(ident::tag::ProcDraw, "wire", (*pairs.items->draw_keys())[row]));
    places.insert(pairs.id(row), row);
    add_frame(frames, frame);
    prototypes.add_prototype(*prototype);
  }
  Collection out(std::move(rows));
  for (const Collection::Column &column : pairs.items->columns()) {
    const std::string_view name = view(column.name);
    if (is_kept(name)) {
      const bool is_ref = column.cells->type() == CellType::Ref;
      out.set(name, is_ref ? refs_to_wires(*column.cells, name == kNextColumn, places, out) : column.cells);
    }
  }
  string why;
  CellsPtr finished = frames.finish(why);
  if (!finished) {
    return call.fail(op_says(call) + why, kPairs);
  }
  out.set(kFrameColumn, std::move(finished));
  out.set(kPrototypeColumn, prototypes.finish(why));
  call.give(0, make_object(std::move(out)));
}

bool add_wire_ops(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType);
  if (coll == kNoType || table.find_type(kFrameType) == kNoType || table.find_type(kProtoType) == kNoType ||
      table.find_type(kBodyType) == kNoType)
  {
    why = "wires need the types coll, frame, proto and body in the table first";
    return false;
  }
  const auto in = [](const char *name, TypeId type) { return InputDef{name, type, false, Value()}; };
  return add_place_op(
      table, "wire.span",
      {in("pairs", coll), in("sag", kFloat), in("radius", kFloat), in("of_span", kFloat), in("material", kString)},
      wire_span, why);
}

} // namespace ubertopo::shape
