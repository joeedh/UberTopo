/* body.realize: the bodies of all instances of an assembly as one body. Parts that touch are joined, and the others are
 * copied. */

#include "ubertopo/shape/realize.h"

#include "ubertopo/proc/nodes/assembly.h"
#include "ubertopo/proc/nodes/column_call.h"
#include "ubertopo/shape/join_parts.h"
#include "ubertopo/shape/shape_maker.h"
#include "ubertopo/topo/validate.h"

#include "litestl/util/map.h"

#include <algorithm>

namespace ubertopo::shape {

using namespace proc;
using ident::kNoId;
using litestl::util::Map;

constexpr int kParts = 0;
constexpr const char *kMaterialColumn = "material";

/* ---- The parts ---- */

/** One of the tables. */
struct PartTable {
  std::string_view name;
  Placements rows;
  /** Null without such a column. */
  const Cells *materials = nullptr;
};

/** An instance. */
struct Part {
  int table = 0, row = 0;
  /** In Assembled::bodies. */
  int body = 0;
};

/** The parts of one or more instances, joined if there are several. */
struct Group {
  /** Where they are, in the space of the result. */
  const PlacedPart *placed = nullptr;
  /** The number of its only part, or -1. */
  int only = -1;
  /** If there are several: what came out, and the same as a part that stays where it is. */
  JoinedParts joined;
  PartFaces faces;
  PlacedPart kept;
  /** By piece: the gap of another group that the piece is in, as an id of the result. */
  Vector<PersistentId> around;
};

/** Everything that the op works on. The functions that return a bool return false after an error, which they have
 * reported. */
struct Assembled {
  OpCall &call;
  Vector<PartTable, 1> tables;
  Vector<Part> parts;
  /** One for each body that a prototype holds. */
  Vector<PartFaces, 1> bodies;
  /** By part. */
  Vector<PlacedPart> placed;
  Vector<Group, 1> groups;

  explicit Assembled(OpCall &c) : call(c)
  {
  }
  PersistentId id(uint32_t part) const
  {
    return tables[parts[part].table].rows.id(parts[part].row);
  }
  const BodyParts &body(uint32_t part) const
  {
    return bodies[parts[part].body].parts;
  }

  bool fail(uint32_t part, std::string_view text);
  bool fail(std::span<const uint32_t> blamed, std::string_view text);
  bool fail(const Vector<FaceFrom> &from, const Vector<uint32_t> &faces, std::string_view what);
  bool read_tables();
  bool read_parts();
  bool check_columns();
  bool place();
  bool join();
  bool check_groups();
  void find_gaps();
  void finish();
};

/* `row 3 (id …) of "poles"` */
static void append_part(string &out, const Assembled &all, uint32_t part)
{
  const PartTable &table = all.tables[all.parts[part].table];
  append_row(out, *table.rows.items->ids(), all.parts[part].row);
  append(out, " of ");
  append_excerpt(out, table.name);
}

/* The run ends with `OP: PART, PART and PART: TEXT`. */
bool Assembled::fail(std::span<const uint32_t> blamed, std::string_view text)
{
  constexpr size_t kMost = 6;
  string message = op_says(call);
  const size_t named = std::min(blamed.size(), kMost);
  for (size_t i = 0; i < named; i++) {
    append(message, i == 0 ? "" : i + 1 == blamed.size() ? " and " : ", ");
    append_part(message, *this, blamed[i]);
  }
  if (blamed.size() > named) {
    append(message, " and ");
    append_int(message, int64_t(blamed.size() - named));
    append(message, " more");
  }
  append(message, ": ");
  append(message, text);
  call.fail(std::move(message), kParts);
  return false;
}

bool Assembled::fail(uint32_t part, std::string_view text)
{
  return fail(std::span<const uint32_t>(&part, 1), text);
}

/* Faces that come from @p from aren't those of a valid body. Without any @p faces, all parts there are to blame. */
bool Assembled::fail(const Vector<FaceFrom> &from, const Vector<uint32_t> &faces, std::string_view what)
{
  Vector<uint32_t> blamed;
  for (const uint32_t face : faces) {
    blamed.append(from[face].part);
  }
  for (size_t i = 0; faces.size() == 0 && i < from.size(); i++) {
    blamed.append(from[i].part);
  }
  std::sort(blamed.begin(), blamed.end());
  blamed.resize(size_t(std::unique(blamed.begin(), blamed.end()) - blamed.begin()));
  string text = blamed.size() == 1 ? "it isn't a valid body where it stands, with its points on the grid: " :
                                     "they aren't a valid body where they stand, with their points on the grid: ";
  append(text, what);
  return fail(std::span<const uint32_t>(blamed.data(), blamed.size()), view(text));
}

bool Assembled::read_tables()
{
  for (const AssemblyTable &from : call.object<AssemblyTables>(kParts).views()) {
    PartTable table;
    table.name = from.name;
    string why;
    if (!read_placements(*from.items, from.name, PlacementRows::Instances, table.rows, why)) {
      call.fail(op_says(call) + why, kParts);
      return false;
    }
    table.materials = from.items->find(kMaterialColumn);
    if (table.materials && table.materials->type() != CellType::String) {
      string message = op_says(call);
      append(message, "the column \"material\" of ");
      append_excerpt(message, from.name);
      append(message, " has values of the type ");
      append(message, cell_type_name(table.materials->type()));
      append(message, ", but it has to be string");
      call.fail(std::move(message), kParts);
      return false;
    }
    tables.append(table);
  }
  return true;
}

/* Lists the instances and reads each body once. */
bool Assembled::read_parts()
{
  Map<const Object *, int> known;
  int64_t ids = 0;
  for (int table = 0; table < int(tables.size()); table++) {
    const Placements &rows = tables[table].rows;
    for (int row = 0; row < rows.size(); row++) {
      const Prototype &prototype = rows.prototype(row);
      const uint32_t number = uint32_t(parts.size());
      parts.append(Part{table, row, -1});
      if (view(prototype.type_name()) != kBodyType) {
        string text = "its prototype is of the type ";
        append(text, view(prototype.type_name()));
        append(text, ", but has to be a body");
        return fail(number, view(text));
      }
      const Object *content = prototype.content().object();
      const int *place = known.lookup_ptr(content);
      if (!place) {
        BodyParts read;
        parts_of(static_cast<const Body &>(*content), read); /* every body has the columns */
        if (read.wires.size() > 0) {
          return fail(number, "it is a body with wires, which can't be part of another body");
        }
        known.add(content, int(bodies.size()));
        bodies.append(PartFaces(std::move(read)));
        place = known.lookup_ptr(content);
      }
      parts.last().body = *place;
      const BodyParts &own = bodies[*place].parts;
      ids += int64_t(own.vertices.size() + own.faces.size() + own.inside.size());
      if (ids > call.max_ids()) {
        string message = op_says(call);
        append(message, "the parts have more points and faces than the ");
        append_int(message, call.max_ids());
        append(message, " ids that a value may have");
        call.fail(std::move(message), kParts);
        return false;
      }
    }
  }
  return true;
}

/* Columns of a graph with one name have to have one type in all parts. */
bool Assembled::check_columns()
{
  struct Seen {
    std::string_view name;
    CellType type;
    uint32_t part;
  };
  Vector<Seen, 1> seen;
  int next = 0; /* bodies have their numbers in the order of the parts */
  for (uint32_t i = 0; i < parts.size(); i++) {
    if (parts[i].body < next) {
      continue;
    }
    next++;
    for (const BodyParts::Column &column : body(i).columns) {
      const auto same = std::find_if(seen.begin(), seen.end(),
                                     [&](const Seen &other) { return other.name == view(column.name); });
      if (same == seen.end()) {
        seen.append(Seen{view(column.name), column.cells->type(), i});
      }
      else if ((*same).type != column.cells->type()) {
        const uint32_t both[2] = {(*same).part, i};
        string text = "their faces have a column ";
        append_excerpt(text, view(column.name));
        append(text, ", but the first has values of the type ");
        append(text, cell_type_name((*same).type));
        append(text, " there and the second ");
        append(text, cell_type_name(column.cells->type()));
        return fail(both, view(text));
      }
    }
  }
  return true;
}

bool Assembled::place()
{
  placed.resize(parts.size());
  for (uint32_t i = 0; i < parts.size(); i++) {
    const Placements &rows = tables[parts[i].table].rows;
    const int row = parts[i].row;
    if (!place_part(bodies[parts[i].body], rows.matrix(row), rows.is_mirrored(row), placed[i])) {
      return fail(i, "it reaches farther than 8192 m from the origin along an axis, and a body has no room there");
    }
  }
  return true;
}

/* ---- Groups ---- */

bool Assembled::join()
{
  const Vector<int> first = find_groups(std::span<const PlacedPart>(placed.data(), placed.size()));
  Vector<int> group_of; /* by part */
  Vector<Vector<uint32_t, 1>, 1> members;
  for (uint32_t i = 0; i < parts.size(); i++) {
    if (first[i] == int(i)) {
      group_of.append(int(members.size()));
      members.append(Vector<uint32_t, 1>());
    }
    else {
      group_of.append(int(group_of[first[i]]));
    }
    members[group_of[i]].append(i);
  }
  groups.resize(members.size()); /* they don't move any more, as they point into themselves */
  for (size_t g = 0; g < groups.size(); g++) {
    Group &group = groups[g];
    if (members[g].size() == 1) {
      group.only = int(members[g][0]);
      group.placed = &placed[group.only];
      continue;
    }
    Vector<PartToJoin> list;
    for (const uint32_t part : members[g]) {
      list.append(PartToJoin{id(part), part, &placed[part]});
    }
    JoinFault fault;
    if (!join_parts(std::span<const PartToJoin>(list.data(), list.size()), group.joined, fault)) {
      string text = fault.parts.size() == 1 ?
                        "it isn't a valid body where it stands, with its points on the grid: " :
                        "they touch, but can't be joined: ";
      append(text, view(fault.text));
      return fail(std::span<const uint32_t>(fault.parts.data(), fault.parts.size()), view(text));
    }
    group.faces = PartFaces(std::move(group.joined.parts));
    keep_part(group.faces, group.kept);
    group.placed = &group.kept;
  }
  return true;
}

/* Whether parts make a valid body. If not, @p faces and @p why say what is wrong. */
static bool is_valid(BodyParts parts, Vector<uint32_t> &faces, string &why)
{
  Map<PersistentId, uint32_t> places;
  for (uint32_t i = 0; i < parts.faces.size(); i++) {
    places.add(parts.faces[i].id, i);
  }
  Body made;
  uint32_t bent = 0;
  BodyFault fault;
  if (!build_body(std::move(parts), made, bent, fault)) {
    faces = std::move(fault.faces);
    why = body_fault_text(fault);
    return false;
  }
  const topo::ValidationReport report = topo::validate(made.k, topo::ValidateLevel::Global);
  if (report.ok()) {
    return true;
  }
  const topo::ValidationIssue &issue = report.issues[0];
  if (issue.kind == ident::ElemKind::Face) {
    faces.append(places.lookup(made.k.face_id(topo::FaceRef(issue.index))));
    if (issue.other_face != ident::NONE) {
      faces.append(places.lookup(made.k.face_id(topo::FaceRef(issue.other_face))));
    }
  }
  why = issue_text(report);
  return false;
}

/* Checks each group alone. Faces of two groups don't touch, so that is enough for all of them together. An instance
 * that is only shifted, mirrored and turned by quarters is as valid as its body, which is checked once. */
bool Assembled::check_groups()
{
  Vector<uint8_t> checked; /* by body */
  checked.resize(bodies.size());
  std::fill(checked.begin(), checked.end(), uint8_t(0));
  for (const Group &group : groups) {
    if (group.only >= 0 && placed[group.only].exact) {
      uint8_t &done = checked[parts[group.only].body];
      if (done) {
        continue;
      }
      done = 1;
    }
    Vector<uint32_t> faces;
    string why;
    if (!is_valid(placed_parts(*group.placed), faces, why)) {
      Vector<FaceFrom> alone;
      if (group.only >= 0) {
        alone.append(FaceFrom{uint32_t(group.only), 0, 0});
        faces.clear();
      }
      return fail(group.only >= 0 ? alone : group.joined.from, faces, view(why));
    }
  }
  return true;
}

/* A gap that joined parts enclose is a space of the result. Another group can stand in it without touching any of
 * them, and what was the outside for that group is the gap then. */
void Assembled::find_gaps()
{
  for (Group &group : groups) {
    group.around.resize(group.placed->own->point_of.size());
    std::fill(group.around.begin(), group.around.end(), kNoId);
  }
  Vector<Vector<int64_t>, 1> starts; /* by group and piece: where the gap found so far starts */
  starts.resize(groups.size());
  for (const Group &outer : groups) {
    const Vector<PersistentId> &gaps = outer.joined.gaps;
    if (gaps.size() == 0) {
      continue;
    }
    Vector<int64_t> start; /* by gap: its least x */
    Vector<PersistentId> names;
    for (const PersistentId &gap : gaps) {
      start.append(INT64_MAX);
      names.append(call.make_id("joined space", gap));
      for (size_t face = 0; face < outer.faces.parts.faces.size(); face++) {
        const PersistentId *side = outer.faces.parts.faces[face].side;
        if (side[0] == gap || side[1] == gap) {
          start.last() = std::min(start.last(), outer.kept.boxes[face].lo[0]);
        }
      }
    }
    for (size_t g = 0; g < groups.size(); g++) {
      Group &inner = groups[g];
      if (&inner == &outer || !inner.placed->box.touches(outer.placed->box)) {
        continue;
      }
      if (starts[g].size() == 0) {
        starts[g].resize(inner.around.size());
        std::fill(starts[g].begin(), starts[g].end(), INT64_MIN);
      }
      for (size_t piece = 0; piece < inner.around.size(); piece++) {
        const PersistentId space = space_at(*outer.placed, inner.placed->at[inner.placed->own->point_of[piece]]);
        const auto gap = std::find(gaps.begin(), gaps.end(), space);
        const size_t at = size_t(gap - gaps.begin());
        /* of two gaps, one around the other, the inner one starts later */
        if (gap != gaps.end() && start[at] > starts[g][piece]) {
          starts[g][piece] = start[at];
          inner.around[piece] = names[at];
        }
      }
    }
  }
}

/* ---- The result ---- */

/** The parts of the result, as they are put together. */
struct Result {
  BodyParts parts;
  /** By face. */
  Vector<FaceFrom> from;
};

/* Adds what is in a group, under the ids that the op makes. */
static void add_group(Assembled &all, const Group &group, Result &out)
{
  const bool alone = group.only >= 0;
  const PersistentId instance = alone ? all.id(uint32_t(group.only)) : kNoId;
  const auto element = [&](const PersistentId &id) {
    return alone ? all.call.make_id("part", instance, id) : all.call.make_id("joined", id);
  };
  Map<PersistentId, PersistentId> spaces;
  const auto space = [&](const PersistentId &id) {
    if (const PersistentId *known = spaces.lookup_ptr(id)) {
      return *known;
    }
    const PersistentId made =
        alone ? all.call.make_id("part space", instance, id) : all.call.make_id("joined space", id);
    spaces.add(id, made);
    return made;
  };
  const BodyParts parts = placed_parts(*group.placed);
  const uint32_t first = uint32_t(out.parts.vertices.size());
  for (const BodyParts::Vertex &v : parts.vertices) {
    out.parts.vertices.append(BodyParts::Vertex{element(v.id), v.at});
  }
  for (uint32_t i = 0; i < parts.faces.size(); i++) {
    BodyParts::Face face = parts.faces[i];
    face.id = element(face.id);
    for (PersistentId &side : face.side) {
      side = side == kNoId ? group.around[group.placed->own->piece_of[i]] : space(side);
    }
    out.parts.faces.append(face);
    out.from.append(alone ? FaceFrom{uint32_t(group.only), i, 0} : group.joined.from[i]);
  }
  for (const uint32_t corner : parts.corners) {
    out.parts.corners.append(first + corner);
  }
  for (const uint32_t size : parts.loop_sizes) {
    out.parts.loop_sizes.append(size);
  }
  for (const auto &[id, inside] : parts.inside) {
    out.parts.inside.append({space(id), inside});
  }
}

/* Sorts the names and gives each face the number of its own. */
static void number_names(const Vector<std::string_view> &names, Vector<string, 1> &list, Vector<uint32_t> &numbers)
{
  Vector<std::string_view> sorted;
  for (size_t i = 0; i < names.size(); i++) {
    if (i == 0 || names[i] != names[i - 1]) {
      sorted.append(names[i]);
    }
  }
  std::sort(sorted.begin(), sorted.end());
  const auto end = std::unique(sorted.begin(), sorted.end());
  for (auto it = sorted.begin(); it != end; ++it) {
    list.append(make_string(*it));
  }
  for (const std::string_view name : names) {
    numbers.append(uint32_t(std::lower_bound(sorted.begin(), end, name) - sorted.begin()));
  }
}

/* What the faces have from the parts that they come from: names, thickness, draw keys. */
static void set_values(const Assembled &all, Result &out)
{
  Vector<std::string_view> classes, materials;
  for (size_t i = 0; i < out.from.size(); i++) {
    const FaceFrom &from = out.from[i];
    const Part &part = all.parts[from.part];
    const PartTable &table = all.tables[part.table];
    const BodyParts &own = all.body(from.part);
    const BodyParts::Face &face = own.faces[from.face];
    const std::string_view material = view(own.materials[face.material]);
    classes.append(view(own.classes[face.name]));
    materials.append(material.size() == 0 && table.materials ? std::string_view(table.materials->text(part.row)) :
                                                               material);
    PersistentId key = ident::derive(ident::tag::ProcDraw, "part", table.name,
                                     (*table.rows.items->draw_keys())[part.row], face.draw_key);
    if (from.piece > 0) {
      key = ident::derive(ident::tag::ProcDraw, "piece", key, from.piece);
    }
    out.parts.faces[i].thickness = face.thickness;
    out.parts.faces[i].draw_key = key;
  }
  Vector<uint32_t> numbers[2];
  number_names(classes, out.parts.classes, numbers[0]);
  number_names(materials, out.parts.materials, numbers[1]);
  for (size_t i = 0; i < out.from.size(); i++) {
    out.parts.faces[i].name = numbers[0][i];
    out.parts.faces[i].material = numbers[1][i];
  }
}

/* The columns that a graph has added, sorted by name. A face of a part without one gets 0. */
static void set_columns(const Assembled &all, Result &out)
{
  struct Name {
    std::string_view text;
    CellType type;
  };
  Vector<Name, 1> names;
  for (const PartFaces &body : all.bodies) {
    for (const BodyParts::Column &column : body.parts.columns) {
      names.append(Name{view(column.name), column.cells->type()});
    }
  }
  std::sort(names.begin(), names.end(), [](const Name &a, const Name &b) { return a.text < b.text; });
  for (size_t i = 0; i < names.size(); i++) {
    const Name name = names[i];
    if (i > 0 && names[i - 1].text == name.text) {
      continue;
    }
    Vector<const Cells *, 1> by_body;
    for (const PartFaces &body : all.bodies) {
      by_body.append(nullptr);
      for (const BodyParts::Column &column : body.parts.columns) {
        by_body.last() = view(column.name) == name.text ? column.cells.get() : by_body.last();
      }
    }
    const auto source = [&](int face) {
      const FaceFrom &from = out.from[face];
      return CellSource{by_body[all.parts[from.part].body], int(from.face)};
    };
    string why; /* numbers always have an empty value */
    CellsPtr cells = gather_cells(name.type, int(out.from.size()), source, why);
    out.parts.columns.append(BodyParts::Column{make_string(name.text), std::move(cells)});
  }
}

void Assembled::finish()
{
  Result out;
  for (const Group &group : groups) {
    add_group(*this, group, out);
  }
  set_values(*this, out);
  set_columns(*this, out);
  Body made;
  uint32_t bent = 0;
  BodyFault fault;
  if (!build_body(std::move(out.parts), made, bent, fault)) {
    fail(out.from, fault.faces, view(body_fault_text(fault)));
    return;
  }
  Value count;
  count.type = kInt;
  count.i = bent;
  call.give(0, make_object(std::move(made)));
  call.give(1, std::move(count));
}

static void body_realize(OpCall &call)
{
  Assembled all(call);
  if (all.read_tables() && all.read_parts() && all.check_columns() && all.place() && all.join() &&
      all.check_groups())
  {
    all.find_gaps();
    all.finish();
  }
}

bool add_realize_ops(OpTable &table, string &why)
{
  const TypeId assembly = table.find_type(kAssemblyType), body = table.find_type(kBodyType);
  if (assembly == kNoType || body == kNoType) {
    why = "body.realize needs the types assembly and body in the table first";
    return false;
  }
  OpDef op;
  op.name = "body.realize";
  op.inputs.append(InputDef{"parts", assembly, false, Value()});
  op.outputs.append(OutputDef{"body", body});
  op.outputs.append(OutputDef{"bent", kInt});
  op.fn = body_realize;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::shape
