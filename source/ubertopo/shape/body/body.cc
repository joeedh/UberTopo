/* The type `body`: how it is built, and the TypeFns. */

#include "ubertopo/shape/body/body.h"

#include "ubertopo/curves/catenary.h"
#include "ubertopo/curves/heightfield.h"
#include "ubertopo/proc/value/bytes.h"
#include "ubertopo/shape/body/body_curves.h"
#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/freeze.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/topo/validate.h"

#include "litestl/util/map.h"
#include "litestl/util/set.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ubertopo::shape {

using namespace proc;
using litestl::io::ByteReader;
using litestl::io::ByteWriter;
using litestl::util::Map;
using topo::FaceRef;
using Complex = topo::Complex<geom::Lattice>;

/* ---- Building ---- */

/* Why the builder refuses a face, to go behind its name. Null for what a checked shape can't have. */
static const char *face_fault_text(topo::BuildCode code)
{
  switch (code) {
  case topo::BuildCode::RepeatedVertexInLoop:
    return "goes through one point twice";
  case topo::BuildCode::VertexSharedBetweenLoops:
    return "has two loops that meet in a point";
  case topo::BuildCode::DegenerateLoop:
    return "has a loop without area";
  case topo::BuildCode::HoleOrientation:
    return "has a hole that runs the same way round as its outline";
  case topo::BuildCode::NotProjectable:
    return "isn't flat, and so bent that it can't be filled";
  default:
    return nullptr;
  }
}

static bool say_build_fault(const Complex &k, const topo::BuildReport &report, const FacePlaces &places,
                            BodyFault &fault)
{
  for (const topo::BuildIssue &issue : report.issues) {
    if (issue.code == topo::BuildCode::RadialTie) {
      if (fault.kind == BodyFault::Kind::None) {
        fault.kind = BodyFault::Kind::Overlap;
        k.for_each_radial(topo::EdgeRef(issue.key), [&](topo::CoedgeRef c) {
          fault.faces.append(places.lookup(k.face_id(k.face_of(c))));
        });
      }
      continue;
    }
    const char *text = topo::build_code_keys_face(issue.code) ? face_fault_text(issue.code) : nullptr;
    if (fault.kind == BodyFault::Kind::Face) {
      fault.others += text ? 1 : 0;
    }
    else if (text) {
      fault = BodyFault();
      fault.kind = BodyFault::Kind::Face;
      fault.faces.append(issue.key);
      fault.text = text;
    }
    else if (fault.kind != BodyFault::Kind::Other) {
      fault = BodyFault();
      fault.kind = BodyFault::Kind::Other;
      fault.text = string("the builder refuses it: ") + topo::build_code_name(issue.code);
    }
  }
  return fault.kind == BodyFault::Kind::None;
}

/* The regions can't be built. The global check finds which faces touch, if any do. It takes too long if there are
 * @p curved ones, so then there is only the reason. */
static void say_region_fault(const Complex &k, const topo::RegionReport &report, const FacePlaces &places, bool curved,
                             BodyFault &fault)
{
  fault.kind = BodyFault::Kind::Touching;
  topo::ValidationReport found;
  if (!curved) {
    found = topo::validate(k, topo::ValidateLevel::Global, topo::CrossingRule::Never);
  }
  for (const topo::ValidationIssue &issue : found.issues) {
    if (issue.code == topo::ValidateCode::FaceIntersection) {
      fault.faces.append(places.lookup(k.face_id(FaceRef(issue.index))));
      fault.faces.append(places.lookup(k.face_id(FaceRef(issue.other_face))));
      return;
    }
  }
  for (const topo::RegionIssue &issue : report.issues) {
    if (topo::region_code_is_error(issue.code)) {
      fault.text = topo::region_code_name(issue.code);
      return;
    }
  }
}

/* Whether the sides of the faces fit the rooms: each room but the outside has one space, which all sides in it state,
 * and no space is in two rooms. */
static bool check_rooms(const Complex &k, const FacePlaces &places, BodyFault &fault)
{
  struct Room {
    bool seen = false;
    PersistentId space;
    uint32_t face = 0;
    int side = 0;
  };
  Vector<Room> rooms;
  rooms.resize(k.regions.capacity());
  const auto say = [&](BodyFault::Kind kind, std::initializer_list<std::pair<uint32_t, int>> sides,
                       std::initializer_list<PersistentId> spaces) {
    fault.kind = kind;
    for (const auto &[face, side] : sides) {
      fault.sides[fault.faces.size()] = side;
      fault.faces.append(places.lookup(k.face_id(FaceRef(face))));
    }
    std::copy(spaces.begin(), spaces.end(), fault.spaces);
    return false;
  };
  for (uint32_t face = 0; face < k.faces.capacity(); face++) {
    for (int side = 0; side < 2; side++) {
      const PersistentId space = k.side_hint(FaceRef(face), side);
      const topo::RegionRef region = k.region(FaceRef(face), side);
      if (region.i == 0) {
        if (!(space == ident::kNoId)) {
          return say(BodyFault::Kind::Open, {{face, side}}, {space});
        }
        continue;
      }
      Room &room = rooms[region.i];
      if (!room.seen) {
        room = Room{true, space, face, side};
      }
      else if (!(room.space == space)) {
        if (room.space == ident::kNoId) {
          return say(BodyFault::Kind::NoSpace, {{room.face, room.side}}, {space});
        }
        if (space == ident::kNoId) {
          return say(BodyFault::Kind::NoSpace, {{face, side}}, {room.space});
        }
        return say(BodyFault::Kind::OneRoom, {{room.face, room.side}, {face, side}}, {room.space, space});
      }
    }
  }
  Map<PersistentId, uint32_t> room_of;
  for (uint32_t r = 1; r < rooms.size(); r++) {
    const Room &room = rooms[r];
    if (!room.seen) {
      continue;
    }
    if (room.space == ident::kNoId) {
      return say(BodyFault::Kind::NoSpace, {{room.face, room.side}}, {});
    }
    if (const uint32_t *other = room_of.lookup_ptr(room.space)) {
      return say(BodyFault::Kind::TwoRooms, {{rooms[*other].face, rooms[*other].side}, {room.face, room.side}},
                 {room.space});
    }
    room_of.add(room.space, r);
  }
  return true;
}

/* The names of a graph's columns start with it. */
constexpr std::string_view kUserPrefix = "user.";

using FlagColumn = litestl::attr::BoolColumn;
using WholeColumn = litestl::attr::Column<int64_t>;
using NumberColumn = litestl::attr::Column<double>;

static bool set_user_column(Complex &k, const BodyParts::Column &column, const FacePlaces &places)
{
  const string name = make_string(kUserPrefix) + column.name;
  const Cells &cells = *column.cells;
  const auto write = [&](auto *out, const auto &value) {
    for (uint32_t i = 0; out && i < k.faces.capacity(); i++) {
      out->set(i, value(int(places.lookup(k.face_id(FaceRef(i))))));
    }
    return out != nullptr;
  };
  auto &group = k.faces.group();
  switch (cells.type()) {
  case CellType::Bool:
    return write(group.ensure<FlagColumn>(view(name)), [&](int row) { return uint8_t(cells.boolean(row) ? 1 : 0); });
  case CellType::Int:
    return write(group.ensure<WholeColumn>(view(name)), [&](int row) { return cells.whole(row); });
  case CellType::Float:
    return write(group.ensure<NumberColumn>(view(name)), [&](int row) { return cells.number(row); });
  default:
    return false;
  }
}

static bool set_columns(Complex &k, const BodyParts &parts, const FacePlaces &places)
{
  auto *name = topo::attr::ensure<FaceClassName>(k.faces.group());
  auto *material = topo::attr::ensure<FaceMaterialName>(k.faces.group());
  auto *thickness = topo::attr::ensure<FaceThickness>(k.faces.group());
  auto *draw_key = topo::attr::ensure<FaceDrawKey>(k.faces.group());
  if (!name || !material || !thickness || !draw_key) {
    return false;
  }
  for (uint32_t i = 0; i < k.faces.capacity(); i++) {
    const BodyParts::Face &face = parts.faces[places.lookup(k.face_id(FaceRef(i)))];
    name->set(i, face.name);
    material->set(i, face.material);
    thickness->set(i, face.thickness);
    draw_key->set(i, face.draw_key);
  }
  return std::all_of(parts.columns.begin(), parts.columns.end(),
                     [&](const BodyParts::Column &column) { return set_user_column(k, column, places); });
}

static bool is_wire(const Complex &k, uint32_t edge)
{
  return k.edge_coedge(topo::EdgeRef(edge)).is_none();
}

/* In steps, about 1 mm: where the topology wants straight pieces, they are this close to a wire. What a complex has
 * without it is meant for metres. */
constexpr double kWireTolerance = 8;

/* Writes the curves of the wires, and their columns. The editor could do it too, but is slow. Null if all is well. */
static const char *set_wires(Complex &k, const BodyParts &parts)
{
  if (parts.wires.size() == 0) {
    return nullptr;
  }
  auto *radius = topo::attr::ensure<WireRadius>(k.edges.group());
  auto *material = topo::attr::ensure<WireMaterialName>(k.edges.group());
  auto *draw_key = topo::attr::ensure<WireDrawKey>(k.edges.group());
  if (!radius || !material || !draw_key) {
    return "the edges have other columns with the names of those of a wire";
  }
  Map<PersistentId, uint32_t> places;
  for (uint32_t i = 0; i < parts.wires.size(); i++) {
    places.add(parts.wires[i].id, i);
  }
  k.global.template get<".g.skeleton_tol">().set(0, kWireTolerance);
  const uint32_t pool = curves::pool_id(curves::catenary3_kind());
  for (uint32_t e = 0; e < k.edges.capacity(); e++) {
    if (!is_wire(k, e)) {
      continue;
    }
    const BodyParts::Wire &wire = parts.wires[places.lookup(k.edge_id(topo::EdgeRef(e)))];
    const auto from = geom::to_double3<geom::Lattice>(parts.vertices[wire.from].at);
    const auto to = geom::to_double3<geom::Lattice>(parts.vertices[wire.to].at);
    const double ends[2][3] = {{from[0], from[1], from[2]}, {to[0], to[1], to[2]}};
    curves::Catenary3 curve;
    if (const char *error = curves::Catenary3::make(ends[0], ends[1], wire.catenary, curve)) {
      return error;
    }
    if (!(curve.evaluator()->eval_error() < kWireTolerance)) {
      return "it is so steep, with so much sag, that its points can't be calculated to 1 mm";
    }
    /* the edge may run the other way than the curve */
    const bool same_way = k.vert_id(k.edge_verts(topo::EdgeRef(e))[0]) == parts.vertices[wire.from].id;
    using litestl::math::double2;
    k.edges.template get<".e.range">().set(e, same_way ? double2(0, curve.d) : double2(curve.d, 0));
    k.edges.template get<".e.curve">().set(e, k.geom.template intern<curves::Catenary3Pool>(pool, curve));
    radius->set(e, wire.radius);
    material->set(e, wire.material);
    draw_key->set(e, wire.draw_key);
  }
  return nullptr;
}

bool build_body(BodyParts parts, Body &out, uint32_t &bent, BodyFault &fault)
{
  topo::Builder<geom::Lattice> builder;
  for (const BodyParts::Vertex &v : parts.vertices) {
    builder.vertex(v.id, v.at);
  }
  FacePlaces places;
  places.reserve(parts.faces.size());
  size_t corner = 0, loop = 0;
  for (uint32_t i = 0; i < parts.faces.size(); i++) {
    const BodyParts::Face &face = parts.faces[i];
    size_t count = 0;
    for (uint32_t j = 0; j < face.loops; j++) {
      count += parts.loop_sizes[loop + j];
    }
    const uint32_t key =
        builder.face(face.id, std::span<const uint32_t>(parts.corners.data() + corner, count),
                     std::span<const uint32_t>(parts.loop_sizes.data() + loop, face.loops), face.side[0], face.side[1]);
    if (!face.surface.none() && parts.geometry.try_get<curves::HeightfieldPool>(face.surface)) {
      builder.prefer_axis(key, 2);
    }
    places.add(face.id, i);
    corner += count;
    loop += face.loops;
  }
  for (const BodyParts::Wire &wire : parts.wires) {
    builder.wire(wire.id, wire.from, wire.to);
  }
  topo::BuildReport built;
  topo::BuildPolicy policy;
  policy.allow_projectable_faces = true;
  builder.build(out.k, built, policy);
  if (!say_build_fault(out.k, built, places, fault)) {
    return false;
  }
  bent = built.projected_faces;
  if (const char *error = set_wires(out.k, parts)) {
    fault.kind = BodyFault::Kind::Other;
    fault.text = string("a wire can't hang there: ") + error;
    return false;
  }
  if (!set_curves(out.k, parts, places, fault)) {
    return false;
  }
  topo::RegionReport regions;
  if (!topo::build_regions(out.k, regions)) {
    say_region_fault(out.k, regions, places, states_curves(parts), fault);
    return false;
  }
  if (!check_rooms(out.k, places, fault)) {
    return false;
  }
  if (!topo::state_occupancy(out.k, std::span(parts.inside.data(), parts.inside.size())) ||
      !set_columns(out.k, parts, places) || topo::freeze(out.k) != topo::FreezeResult::Ok)
  {
    fault.kind = BodyFault::Kind::Other;
    fault.text = "the complex can't be finished";
    return false;
  }
  out.classes = std::move(parts.classes);
  out.materials = std::move(parts.materials);
  return true;
}

/* The columns that a graph has added. False if a number isn't finite. One of another type
 * isn't taken, so what is built from the parts differs, and read_body() finds that. */
static bool user_columns(const Complex &k, BodyParts &out)
{
  const auto &group = k.faces.group();
  const auto add = [&](std::string_view name, CellType type, const auto &add_value) {
    CellsBuilder cells(type, int(out.faces.size()));
    k.faces.for_each_live([&](uint32_t i) { add_value(cells, i); });
    string why;
    CellsPtr made = cells.finish(why);
    const bool good = bool(made);
    if (good) {
      out.columns.append(BodyParts::Column{make_string(name.substr(kUserPrefix.size())), std::move(made)});
    }
    return good;
  };
  bool good = true;
  for (uint32_t c = 0; good && c < group.column_count(); c++) {
    const std::string_view name = group.name(c);
    if (!name.starts_with(kUserPrefix)) {
      continue;
    }
    const litestl::attr::ColumnBase &column = group.column(c);
    if (&column.type() == &FlagColumn::static_type()) {
      const auto &flags = static_cast<const FlagColumn &>(column);
      good = add(name, CellType::Bool, [&](CellsBuilder &cells, uint32_t i) { cells.add_bool(flags[i] != 0); });
    }
    else if (&column.type() == &WholeColumn::static_type()) {
      const auto &wholes = static_cast<const WholeColumn &>(column);
      good = add(name, CellType::Int, [&](CellsBuilder &cells, uint32_t i) { cells.add_int(wholes[i]); });
    }
    else if (&column.type() == &NumberColumn::static_type()) {
      const auto &numbers = static_cast<const NumberColumn &>(column);
      good = add(name, CellType::Float, [&](CellsBuilder &cells, uint32_t i) { cells.add_float(numbers[i]); });
    }
  }
  return good;
}

/* False if a wire isn't one that set_wires() writes. Small differences are found later, by building the body again. */
static bool wires_of(const Complex &k, const Vector<uint32_t> &number, BodyParts &out)
{
  const auto *radius = topo::attr::find<WireRadius>(k.edges.group());
  const auto *material = topo::attr::find<WireMaterialName>(k.edges.group());
  const auto *draw_key = topo::attr::find<WireDrawKey>(k.edges.group());
  bool good = true;
  k.edges.for_each_live([&](uint32_t e) {
    if (!good || !is_wire(k, e)) {
      return;
    }
    const auto *curve = k.geom.template try_get<curves::Catenary3Pool>(k.edges.template get<".e.curve">()[e]);
    good = curve && radius && material && draw_key;
    if (!good) {
      return;
    }
    const auto range = k.edges.template get<".e.range">()[e];
    const auto ends = k.edge_verts(topo::EdgeRef(e));
    const int first = range[0] < range[1] ? 0 : 1;
    BodyParts::Wire wire;
    wire.id = k.edge_id(topo::EdgeRef(e));
    wire.from = number[ends[first].i];
    wire.to = number[ends[1 - first].i];
    wire.catenary = curve->a;
    wire.radius = (*radius)[e];
    wire.material = (*material)[e];
    wire.draw_key = (*draw_key)[e];
    out.wires.append(wire);
  });
  return good;
}

bool parts_of(const Body &body, BodyParts &out)
{
  const Complex &k = body.k;
  const auto *name = topo::attr::find<FaceClassName>(k.faces.group());
  const auto *material = topo::attr::find<FaceMaterialName>(k.faces.group());
  const auto *thickness = topo::attr::find<FaceThickness>(k.faces.group());
  const auto *draw_key = topo::attr::find<FaceDrawKey>(k.faces.group());
  if (!name || !material || !thickness || !draw_key) {
    return false;
  }
  Vector<uint32_t> number; /* by vertex */
  number.resize(k.verts.capacity());
  k.verts.for_each_live([&](uint32_t i) {
    number[i] = uint32_t(out.vertices.size());
    out.vertices.append(BodyParts::Vertex{k.vert_id(topo::VertRef(i)), k.pos(topo::VertRef(i))});
  });
  Map<PersistentId, bool> stated;
  k.faces.for_each_live([&](uint32_t i) {
    const FaceRef f(i);
    BodyParts::Face face;
    face.id = k.face_id(f);
    for (int side = 0; side < 2; side++) {
      face.side[side] = k.side_hint(f, side);
      if (!(face.side[side] == ident::kNoId) && stated.add(face.side[side], true)) {
        const topo::Occupancy inside = topo::occupancy(k, k.region(f, side));
        if (inside != topo::Occupancy::Unknown) {
          out.inside.append({face.side[side], inside});
        }
      }
    }
    k.for_each_loop(f, [&](topo::LoopRef l) {
      uint32_t size = 0;
      k.for_each_coedge(l, [&](topo::CoedgeRef c) {
        out.corners.append(number[k.start_vert(c).i]);
        size++;
      });
      out.loop_sizes.append(size);
      face.loops++;
    });
    face.name = (*name)[i];
    face.material = (*material)[i];
    face.thickness = (*thickness)[i];
    face.draw_key = (*draw_key)[i];
    out.faces.append(face);
  });
  out.classes = body.classes;
  out.materials = body.materials;
  if (!wires_of(k, number, out)) {
    return false;
  }
  curves_of(k, number, out);
  return user_columns(k, out);
}

/* ---- The estimate for the cache ---- */

/* What every body takes besides the pages of its columns and its own block: the columns themselves, the pools of
 * its geometry, the sets of free slots. Measured with test_shape_body --measure. */
constexpr int64_t kComplexBytes = 14500;
/* And what wires take: the pool of their curves, and each curve in it. */
constexpr int64_t kWirePoolBytes = 10200, kWireBytes = 240;

/* The allocated pages, not the rows: a body of 8 vertices has pages for 16 of each element. */
static int64_t column_bytes(const litestl::attr::ColumnBase &c)
{
  constexpr int64_t kPageHeader = kBlockBytes + 32; /* RcBuffer's header and alignment */
  int64_t sum = c.page_count() > 1 ? kBlockBytes + int64_t(c.resize_bytes(c.size())) : 0;
  const int64_t page = int64_t(1) << c.page_shift();
  for (uint32_t p = 0; p < c.page_count(); p++) {
    if (c.page_state(p) != litestl::attr::PageState::Dense) {
      continue;
    }
    int64_t rows = page;
    if (p + 1 == c.page_count()) {
      rows = std::min<int64_t>(litestl::attr::kTailMinCapacity, page);
      while (rows < int64_t(c.size()) - int64_t(p) * page) {
        rows *= 2;
      }
    }
    sum += kPageHeader + rows * c.elem_size();
  }
  return sum;
}

static int64_t body_bytes(const Body &body)
{
  const Complex &k = body.k;
  int64_t sum = kBlockBytes + int64_t(sizeof(Body)) + kComplexBytes;
  for (const litestl::attr::AttrGroup *g :
       {&k.verts.group(), &k.edges.group(), &k.coedges.group(), &k.loops.group(), &k.faces.group(),
        &k.faces.sides().group(), &k.shells.group(), &k.regions.group(), &k.global.group()})
  {
    for (uint32_t i = 0; i < g->column_count(); i++) {
      sum += column_bytes(g->column(i));
    }
  }
  if (topo::attr::find<WireRadius>(k.edges.group())) {
    uint32_t wires = 0;
    k.edges.for_each_live([&](uint32_t e) { wires += is_wire(k, e); });
    sum += kWirePoolBytes + kWireBytes * int64_t(wires);
  }
  else {
    sum += geometry_bytes(k);
  }
  const topo::FrozenCaches &c = k.caches;
  for (const litestl::util::Vector<uint32_t> *v : {&c.v2e_off, &c.v2e, &c.shell_off, &c.shell_sides, &c.face_incl_off,
                                                   &c.face_incl, &c.region_incl_off, &c.region_incl})
  {
    sum += heap_bytes(*v);
  }
  for (const Vector<string, 1> *names : {&body.classes, &body.materials}) {
    sum += heap_bytes(*names);
    for (const string &name : *names) {
      sum += heap_bytes(name);
    }
  }
  return sum;
}

/* ---- The saved form ---- */

static const Body &as_body(const Object &v)
{
  return static_cast<const Body &>(v);
}

/* The two lists of names, then the complex as topo/io.h writes it. */
static bool write_body(const Body &body, ByteWriter &w)
{
  for (const Vector<string, 1> *names : {&body.classes, &body.materials}) {
    w.u32(uint32_t(names->size()));
    for (const string &name : *names) {
      w.str(view(name));
    }
  }
  return topo::try_write(body.k, w);
}

static bool read_names(ByteReader &r, Vector<string, 1> &out)
{
  const uint32_t count = r.u32();
  for (uint32_t i = 0; i < count && !r.failed(); i++) {
    out.append(make_string(r.str()));
  }
  return !r.failed();
}

/* What the builder doesn't check: the names, the thicknesses, the radii and the ids. */
static bool check_parts(const BodyParts &parts, string &why)
{
  litestl::util::Set<PersistentId> ids;
  bool good = true;
  const auto take = [&](PersistentId id) { good = good && !(id == ident::kNoId) && ids.add(id); };
  for (const BodyParts::Vertex &v : parts.vertices) {
    take(v.id);
  }
  Vector<uint8_t> used[2];
  used[0].resize(parts.classes.size());
  used[1].resize(parts.materials.size());
  for (Vector<uint8_t> &flags : used) {
    std::fill(flags.begin(), flags.end(), uint8_t(0));
  }
  for (const BodyParts::Face &face : parts.faces) {
    take(face.id);
    good = good && std::isfinite(face.thickness) && face.name < used[0].size() && face.material < used[1].size();
    if (!good) {
      why = "a face or a vertex of a body has a wrong id, thickness or name";
      return false;
    }
    used[0][face.name] = 1;
    used[1][face.material] = 1;
  }
  for (const BodyParts::Wire &wire : parts.wires) {
    take(wire.id);
    good = good && std::isfinite(wire.radius) && wire.radius > 0 && wire.material < used[1].size();
    if (!good) {
      why = "a wire of a body has a wrong id, radius or name";
      return false;
    }
    used[1][wire.material] = 1;
  }
  const Vector<string, 1> *lists[2] = {&parts.classes, &parts.materials};
  for (int list = 0; list < 2; list++) {
    for (int i = 0; i < int(lists[list]->size()); i++) {
      good = good && used[list][i] && (i == 0 || view((*lists[list])[i - 1]) < view((*lists[list])[i]));
    }
  }
  if (!good) {
    why = "the names of a body aren't sorted, or nothing has one of them";
  }
  return good;
}

static ObjectPtr read_body(const ReadContext &, std::string_view bytes, string &why)
{
  Body read;
  ByteReader r(bytes.data(), bytes.size());
  if (!read_names(r, read.classes) || !read_names(r, read.materials)) {
    why = "a body's names go beyond the end";
    return ObjectPtr();
  }
  topo::ReadOptions options;
  options.validate = true;
  /* no element takes less than a byte */
  options.limits.max_elements = uint32_t(std::min(bytes.size(), size_t(options.limits.max_elements)));
  const char *error = nullptr;
  if (!topo::read(read.k, r, options, &error) || !r.at_end()) {
    why = string("not a complex: ") + (error ? error : "bytes are left over");
    return ObjectPtr();
  }
  BodyParts parts;
  if (!parts_of(read, parts)) {
    why = "a complex without the columns of a body, or with a number in one that isn't finite, or with an edge without "
          "faces that isn't a wire";
    return ObjectPtr();
  }
  if (!check_parts(parts, why)) {
    return ObjectPtr();
  }
  /* A correct hash doesn't say that body.finish made it. So it is made again. */
  Body made;
  uint32_t bent = 0;
  BodyFault fault;
  ByteWriter w;
  if (!build_body(std::move(parts), made, bent, fault) || !write_body(made, w) || w.size() != bytes.size() ||
      memcmp(w.data(), bytes.data(), bytes.size()) != 0)
  {
    why = "a complex that body.finish doesn't make";
    if (fault.text.size() > 0) {
      append(why, ": ");
      append(why, view(fault.text));
    }
    return ObjectPtr();
  }
  return make_object(std::move(made));
}

/* ---- The functions ---- */

static ObjectPtr rename_body(const Object &v, const IdMap &map, string &why)
{
  BodyParts parts;
  parts_of(as_body(v), parts); /* every body has the columns */
  const auto rename = [&](PersistentId &id) { id = id == ident::kNoId ? id : map(id); };
  for (BodyParts::Vertex &vertex : parts.vertices) {
    rename(vertex.id);
  }
  for (BodyParts::Face &face : parts.faces) {
    rename(face.id);
    rename(face.side[0]);
    rename(face.side[1]);
  }
  for (BodyParts::Wire &wire : parts.wires) {
    rename(wire.id);
  }
  for (auto &stated : parts.inside) {
    rename(stated.first);
  }
  Body out;
  uint32_t bent = 0;
  BodyFault fault;
  if (!build_body(std::move(parts), out, bent, fault)) {
    why = "the body can't be built with other ids";
    return ObjectPtr();
  }
  return make_object(std::move(out));
}

TypeFns body_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) {
    const Body &body = as_body(v);
    h.h128(topo::content_hash(body.k));
    for (const Vector<string, 1> *names : {&body.classes, &body.materials}) {
      h.u64(names->size());
      for (const string &name : *names) {
        h.str(view(name));
      }
    }
  };
  f.ids = [](const Object &v, IdList &out) {
    const Complex &k = as_body(v).k;
    k.verts.for_each_live([&](uint32_t i) { out.element(k.vert_id(topo::VertRef(i))); });
    k.faces.for_each_live([&](uint32_t i) {
      out.element(k.face_id(FaceRef(i)));
      out.mention(k.side_hint(FaceRef(i), 0));
      out.mention(k.side_hint(FaceRef(i), 1));
    });
    k.edges.for_each_live([&](uint32_t i) {
      if (is_wire(k, i)) {
        out.element(k.edge_id(topo::EdgeRef(i)));
      }
    });
  };
  f.rename = rename_body;
  f.write = [](const Object &v, string &out) {
    ByteWriter w;
    write_body(as_body(v), w);
    append(out, std::string_view(reinterpret_cast<const char *>(w.data()), w.size()));
  };
  f.read = read_body;
  f.bytes = [](const Object &v) { return body_bytes(as_body(v)); };
  return f;
}

} // namespace ubertopo::shape