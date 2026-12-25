/* The regions of a generated object for a view that cuts it open: dcc::generated_spaces() (dcc/proc/generated_faces.h).
 * Against bodies made here, whose rooms are known, and against rays through the triangles of what graphs make. */

#include "proc_generated_rig.h"
#include "proc_yards_recipe.h"

#include "ubertopo/dcc/complex_render.h"
#include "ubertopo/dcc/proc/generated_faces.h"

#include <cmath>
#include <set>

namespace {

using dcc::RenderSpaces;
using ubertopo::geom::Lattice;
using ubertopo::ident::PersistentId;
using ubertopo::shape::PlacedBody;
using ubertopo::topo::Occupancy;
using Known = RenderSpaces::State;
using Bodies = proc::Vector<PlacedBody, 1>;
using Parts = ubertopo::shape::BodyParts;

PersistentId id_of(const std::string &name)
{
  return ubertopo::ident::derive(ubertopo::ident::tag::TestOnly, std::string_view(name));
}

/* ---- Bodies whose rooms are known ---- */

/* The faces of a box in steps, whose fronts are outside it. @p first and @p end: some of them. */
void add_box(Parts &p, const std::string &name, int64_t lo, int64_t hi, PersistentId outside, PersistentId within,
             int first = 0, int end = 6)
{
  constexpr uint32_t kCorners[6][4] = {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4},
                                       {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}};
  const uint32_t before = uint32_t(p.vertices.size());
  bool used[8] = {};
  uint32_t number[8] = {};
  for (int f = first; f < end; f++) {
    for (const uint32_t c : kCorners[f]) {
      used[c] = true;
    }
  }
  uint32_t n = before;
  for (uint32_t c = 0; c < 8; c++) {
    if (used[c]) {
      const auto at = [&](uint32_t bit) { return Lattice(c & bit ? hi : lo); };
      number[c] = n++;
      p.vertices.append({id_of(name + " corner " + std::to_string(c)), {at(1), at(2), at(4)}});
    }
  }
  for (int f = first; f < end; f++) {
    Parts::Face face;
    face.id = id_of(name + " side " + std::to_string(f));
    face.draw_key = face.id;
    face.side[0] = outside;
    face.side[1] = within;
    face.loops = 1;
    p.faces.append(face);
    p.loop_sizes.append(4);
    for (const uint32_t c : kCorners[f]) {
      p.corners.append(number[c]);
    }
  }
}
proc::ObjectPtr body_of(Parts parts)
{
  parts.classes.append("");
  parts.materials.append("");
  ubertopo::shape::Body body;
  uint32_t bent = 0;
  ubertopo::shape::BodyFault fault;
  const bool good = build_body(std::move(parts), body, bent, fault);
  UT_CHECK(good && bent == 0);
  if (!good) {
    fprintf(stderr, "build_body: fault %d, %s\n", int(fault.kind), fault.text.c_str());
    exit(1);
  }
  return proc::make_object(std::move(body));
}
const PersistentId kOutside, kWall = id_of("wall"), kRoom = id_of("room");

/* A closed box. @p said: what its inside is, if anything says so. */
proc::ObjectPtr box(Occupancy said, bool says = true)
{
  Parts p;
  add_box(p, "box", 0, 8192, kOutside, kWall);
  if (says) {
    p.inside.append({kWall, said});
  }
  return body_of(std::move(p));
}
proc::ObjectPtr box_with_room()
{
  Parts p;
  add_box(p, "box", 0, 8192, kOutside, kWall);
  add_box(p, "room", 1024, 7168, kWall, kRoom);
  p.inside.append({kWall, Occupancy::Solid});
  p.inside.append({kRoom, Occupancy::Empty});
  return body_of(std::move(p));
}
proc::ObjectPtr sheet()
{
  Parts p;
  add_box(p, "sheet", 0, 8192, kOutside, kOutside, 0, 1);
  return body_of(std::move(p));
}
void put(Bodies &out, const proc::ObjectPtr &body, const char *name, double x, bool mirrored = false)
{
  PlacedBody b;
  b.body = body;
  b.id = id_of(name);
  b.matrix.m[0][3] = x;
  if (mirrored) {
    b.matrix.m[0][0] = -1;
  }
  b.mirrored = mirrored;
  out.append(std::move(b));
}

/* A block that shows the bodies, without a document. */
struct Showing {
  dcc::Generated block;
  const PlacedMesh *mesh = nullptr;
  RenderSpaces spaces;

  explicit Showing(const Bodies &bodies)
  {
    auto made = std::make_unique<PlacedMesh>();
    proc::string why;
    UT_CHECK(build_placed_mesh({bodies.data(), bodies.size()}, ubertopo::shape::MeshLimits(), *made, why));
    auto out = std::make_shared<dcc::GeneratedOutput>();
    out->state = State::Ready;
    const auto picking = std::make_shared<const dcc::GeneratedPicking>(std::move(made));
    out->picking = picking;
    out->mesh = MeshPtr(picking, &picking->mesh());
    mesh = &picking->mesh();
    block.shown = out;
    spaces = generated_spaces(block);
  }
  /* The region behind (0) or in front of (1) a face. */
  uint32_t side(const char *placement, const std::string &face, int side) const
  {
    const auto found = block.shown->picking->faces().find(id_of(placement), id_of(face));
    UT_CHECK(found.count == 1 && spaces.sides.size() == 2 * size_t(mesh->faces));
    return found.count == 1 ? spaces.sides[2 * found.number + side] : ~0u;
  }
  /* The region that all sides of a box have, or ~0u. */
  uint32_t all(const char *placement, const std::string &name, int which) const
  {
    const uint32_t r = side(placement, name + " side 0", which);
    for (int f = 1; f < 6; f++) {
      if (side(placement, name + " side " + std::to_string(f), which) != r) {
        return ~0u;
      }
    }
    return r;
  }
};

void test_bodies()
{
  const proc::ObjectPtr solid = box(Occupancy::Solid), hollow = box_with_room(), fence = sheet();
  {
    Bodies one;
    put(one, solid, "a", 0);
    const Showing s(one);
    UT_CHECK(s.spaces.state == Known::Known && s.spaces.occupancy.size() == 2);
    UT_CHECK(s.spaces.occupancy[0] == Occupancy::Empty && s.spaces.occupancy[1] == Occupancy::Solid);
    UT_CHECK(s.all("a", "box", 0) == 1 && s.all("a", "box", 1) == 0);
  }
  {
    Bodies one;
    put(one, hollow, "a", 0);
    const Showing s(one);
    UT_CHECK(s.spaces.state == Known::Known && s.spaces.occupancy.size() == 3);
    const uint32_t wall = s.all("a", "box", 0), room = s.all("a", "room", 0);
    UT_CHECK(wall != room && wall > 0 && wall < 3 && room > 0 && room < 3);
    UT_CHECK(s.all("a", "box", 1) == 0 && s.all("a", "room", 1) == wall);
    UT_CHECK(s.spaces.occupancy[wall] == Occupancy::Solid && s.spaces.occupancy[room] == Occupancy::Empty);
  }
  {
    /* The same body twice, one of them mirrored, and others beside them. Each has its own regions, and all have one
     * outside. */
    Bodies some;
    put(some, hollow, "a", 0);
    put(some, fence, "fence", 5);
    put(some, hollow, "b", 10, true);
    put(some, box(Occupancy::Unknown, false), "quiet", 20);
    put(some, solid, "c", 30);
    const Showing s(some);
    UT_CHECK(s.spaces.state == Known::Known && s.mesh->faces == 12 + 1 + 12 + 6 + 6);
    UT_CHECK(s.spaces.occupancy.size() == 1 + 2 + 0 + 2 + 1 + 1);
    std::set<uint32_t> different;
    for (const char *name : {"a", "b"}) {
      const uint32_t wall = s.all(name, "box", 0), room = s.all(name, "room", 0);
      UT_CHECK(s.all(name, "box", 1) == 0 && s.all(name, "room", 1) == wall);
      UT_CHECK(s.spaces.occupancy[wall] == Occupancy::Solid && s.spaces.occupancy[room] == Occupancy::Empty);
      different.insert({wall, room});
    }
    for (const char *name : {"quiet", "c"}) {
      different.insert(s.all(name, "box", 0));
      UT_CHECK(s.all(name, "box", 1) == 0);
    }
    UT_CHECK(different.size() == 6 && *different.begin() == 1 && *different.rbegin() == 6);
    /* nobody says what is in it */
    UT_CHECK(s.spaces.occupancy[s.all("quiet", "box", 0)] == Occupancy::Unknown);
    UT_CHECK(s.spaces.occupancy[s.all("c", "box", 0)] == Occupancy::Solid);
    UT_CHECK(s.side("fence", "sheet side 0", 0) == 0 && s.side("fence", "sheet side 0", 1) == 0);
  }
  for (const proc::ObjectPtr &body : {fence, box(Occupancy::Unknown, false)}) {
    Bodies quiet;
    put(quiet, body, "a", 0);
    put(quiet, body, "b", 3);
    const Showing s(quiet);
    UT_CHECK(s.spaces.state == Known::NotStated && s.spaces.occupancy.size() == 0 && s.spaces.sides.size() == 0);
  }
  UT_CHECK(generated_spaces(dcc::Generated()).state == Known::NotStated);
}

/* ---- What graphs make ---- */

/* Whether a point is inside the drawn faces of one placement: a ray from there meets them an odd number of times. The
 * fronts don't help, as that of the lowest floor of an extruded solid is inside. */
bool is_inside(const PlacedMesh &m, int placement, const double at[3])
{
  /* a direction in which no edge of these graphs lies */
  const double dir[3] = {0.3183, 0.5772, 0.7521};
  bool inside = false;
  for (size_t p = 0; p < m.parts.size(); p++) {
    if (m.face(m.parts[p].face).placement != placement) {
      continue;
    }
    for (uint32_t i = m.parts[p].first_index; i < m.index_end(p); i += 3) {
      double e[2][3], s[3], h[3], q[3];
      const float *a = &m.positions[3 * size_t(m.indices[i])];
      for (int c = 0; c < 3; c++) {
        e[0][c] = double(m.positions[3 * size_t(m.indices[i + 1]) + c]) - a[c];
        e[1][c] = double(m.positions[3 * size_t(m.indices[i + 2]) + c]) - a[c];
        s[c] = at[c] - a[c];
      }
      const auto cross = [](const double *x, const double *y, double *out) {
        for (int c = 0; c < 3; c++) {
          out[c] = x[(c + 1) % 3] * y[(c + 2) % 3] - x[(c + 2) % 3] * y[(c + 1) % 3];
        }
      };
      const auto dot = [](const double *x, const double *y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
      cross(dir, e[1], h);
      cross(s, e[0], q);
      const double det = dot(e[0], h), u = dot(s, h) / det, v = dot(dir, q) / det;
      if (det != 0 && u >= 0 && v >= 0 && u + v <= 1 && dot(e[1], q) / det > 0) {
        inside = !inside;
      }
    }
  }
  return inside;
}

/* For bodies that are solid all through: of a point a little behind each face and one before it, the one with a solid
 * region is inside the body. The normals tell which is behind, so a mirrored placement is right only if its sides
 * aren't exchanged. */
void check_solids(const char *name, World &w, const World::Shown &s)
{
  const PlacedMesh &m = *w.mesh(s.block);
  const RenderSpaces spaces = generated_spaces(w.data(s.block));
  UT_CHECK(spaces.state == Known::Known && spaces.sides.size() == 2 * size_t(m.faces));
  int wrong = 0;
  std::set<std::pair<int, uint32_t>> solids;
  for (const PlacedMesh::Part &part : m.parts) {
    const int placement = m.face(part.face).placement;
    for (int side = 0; side < 2; side++) {
      double at[3];
      for (int c = 0; c < 3; c++) {
        double middle = 0;
        for (int i = 0; i < 3; i++) {
          middle += double(m.positions[3 * size_t(m.indices[part.first_index + i]) + c]) / 3;
        }
        at[c] = middle + (side ? 1e-3 : -1e-3) * part.normal[c];
      }
      const uint32_t region = spaces.sides[2 * part.face + side];
      const bool inside = is_inside(m, placement, at);
      if (inside != (region != 0) || spaces.occupancy[region] != (region ? Occupancy::Solid : Occupancy::Empty)) {
        if (wrong++ < 5) {
          fprintf(stderr, "%s: face %u, side %d: region %u, but it is %s\n", name, part.face, side, region,
                  inside ? "inside" : "outside");
        }
      }
      if (region) {
        solids.insert({placement, region});
      }
    }
  }
  /* one solid for each body with faces, and none that two share */
  std::set<uint32_t> regions;
  for (const auto &[placement, region] : solids) {
    regions.insert(region);
  }
  printf("%s: %d faces, %d solids\n", name, int(m.parts.size()), int(solids.size()));
  UT_CHECK(wrong == 0 && regions.size() == solids.size() && spaces.occupancy.size() == solids.size() + 1);
}

void test_graphs()
{
  {
    World w(courtyard_recipe());
    const World::Shown s = w.show("Yards", w.root);
    UT_CHECK(generated_spaces(w.data(s.block)).state == Known::NotStated);
    dcc::Generators gens(w.lib);
    update(w, gens);
    check_solids("Three courtyards", w, s);
  }
  {
    World w(power_line_recipe());
    const World::Shown s = w.show("Line", w.root);
    dcc::Generators gens(w.lib);
    update(w, gens);
    check_solids("Power line", w, s);
  }
  World w(barriers_recipe());
  const World::Shown s = w.show("Fence", w.root);
  dcc::Generators gens(w.lib);
  UT_CHECK(w.set_output(s, "fence"));
  update(w, gens);
  UT_CHECK(w.mesh(s.block)->faces > 0 && generated_spaces(w.data(s.block)).state == Known::NotStated);
  UT_CHECK(w.set_output(s, "posts"));
  update(w, gens);
  check_solids("Posts", w, s);
}

/* G1 is a shell of single faces (PD-004). Each storey is one empty room, and nothing in it is solid: a cut shows the
 * rooms, and has nothing to fill. */
void test_building()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  for (const int storeys : {3, 5}) {
    UT_CHECK(w.set(test::kStoreys, cd::PropValue::ofInt(storeys)));
    update(w, gens);
    const PlacedMesh &m = *w.mesh(s.block);
    const RenderSpaces spaces = generated_spaces(w.data(s.block));
    UT_CHECK(spaces.state == Known::Known && spaces.sides.size() == 2 * size_t(m.faces));
    UT_CHECK(int(spaces.occupancy.size()) == storeys + 1);
    for (const Occupancy o : spaces.occupancy) {
      UT_CHECK(o == Occupancy::Empty);
    }
    /* a floor between two storeys has a room on each side, and a wall the outside in front of it */
    int between = 0, walls = 0;
    std::set<uint32_t> rooms;
    for (uint32_t n = 0; n < m.faces; n++) {
      const uint32_t behind = spaces.sides[2 * n], front = spaces.sides[2 * n + 1];
      rooms.insert({behind, front});
      const std::string name(ubertopo::shape::face_facts(m, n).name);
      if (name == "wall" && behind != 0) {
        walls += front == 0;
      }
      between += behind != 0 && front != 0 && behind != front;
    }
    UT_CHECK(int(rooms.size()) == storeys + 1 && between == storeys - 1 && walls > 4);
  }
}

} // namespace

int main()
{
  test_bodies();
  test_graphs();
  test_building();
  return ut_test_end();
}
