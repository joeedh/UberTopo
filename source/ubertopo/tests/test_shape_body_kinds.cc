/* Which bodies are drawn as copies (shape/draw/body_mesh.h), and that a mesh with its copies draws what the mesh alone
 * does (docs/plans/2026-12-26-bodies-as-copies.md, stage 3). */

#include "support/body_copies_check.h"
#include "support/proc_barriers_proof.h"
#include "support/shape_curved.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Bodies = Vector<PlacedBody, 1>;
using Names = std::map<std::string, std::string>;

Frame at_x(double x)
{
  return frame_at(x, 0, 0);
}
/* @p body again and again, 5 m apart in y, with ids that start at @p first. */
void add_row(Bodies &out, const ObjectPtr &body, int times, int first, const std::string &material = "")
{
  for (int i = 0; i < times; i++) {
    out.append(stands(body, first + i, frame_at(first, 5 * i, 0), false, material));
  }
}
/* How many copies a row of @p body gives. */
int copies_of(const ObjectPtr &body, int times)
{
  Bodies row;
  add_row(row, body, times, 0);
  const PlacedMesh m = check_with_copies(row);
  UT_CHECK(m.kinds.size() == (m.copies.size() > 0 ? 1 : 0));
  return int(m.copies.size());
}
int triangles_of(const ObjectPtr &body)
{
  Bodies one;
  one.append(stands(body, 0, Frame()));
  return int(placed_mesh(one, false).indices.size() / 3);
}

/* The two limits. */
void test_rule()
{
  const ObjectPtr hundred = body_of(post(26, 0.2)), less = body_of(post(25, 0.2, 0.5));
  UT_CHECK(triangles_of(hundred) == 100 && triangles_of(less) == 98);
  UT_CHECK(copies_of(hundred, 7) == 0 && copies_of(hundred, 8) == 8 && copies_of(hundred, 9) == 9);
  UT_CHECK(copies_of(less, 20) == 0);
  /* a closed body has an even number of triangles, so 99 needs some that enclose nothing */
  const ObjectPtr odd = body_of(post(25, 0.2, 0, 3)), even = body_of(post(25, 0.2, 0, 4));
  UT_CHECK(triangles_of(odd) == 99 && triangles_of(even) == 100);
  UT_CHECK(copies_of(odd, 20) == 0 && copies_of(even, 20) == 20);
}

/* What the spaces of a body do. */
void test_spaces()
{
  const auto with = [](Occupancy inside, bool hollow) {
    Mesh m = post(30, 1);
    m.spaces = {inside};
    if (hollow) {
      const Mesh inner = post(12, 0.5);
      const int first = int(m.points.size());
      for (const auto &p : inner.points) {
        m.points.push_back({p[0], p[1], 1 + p[2] / 4});
      }
      for (Mesh::Face f : inner.faces) {
        for (int &corner : f.loops[0]) {
          corner += first;
        }
        f.front = 1;
        f.behind = 2;
        m.faces.push_back(f);
      }
      m.spaces.push_back(Occupancy::Solid);
    }
    return m;
  };
  const auto count = [](const Mesh &m, uint32_t rooms) {
    Bodies row;
    add_row(row, body_of(m), 10, 0);
    const PlacedMesh mesh = check_with_copies(row);
    UT_CHECK(mesh.kinds_with_rooms == rooms);
    return mesh.copies.size();
  };
  UT_CHECK(count(with(Occupancy::Solid, false), 0) == 10);
  UT_CHECK(count(with(Occupancy::Unknown, false), 0) == 10);
  UT_CHECK(count(with(Occupancy::Empty, false), 1) == 0);
  UT_CHECK(count(with(Occupancy::Solid, true), 0) == 0);
  UT_CHECK(count(with(Occupancy::Empty, true), 1) == 0);
  /* a sheet has only the outside */
  Mesh sheet = post(60, 1);
  sheet.spaces.clear();
  sheet.faces.pop_back(); /* its top */
  for (Mesh::Face &f : sheet.faces) {
    f.behind = 0;
  }
  UT_CHECK(triangles_of(body_of(sheet)) > 100 && count(sheet, 0) == 0);

  /* Rooms are left out before anything is counted: 7 solid ones and 5 equal ones with a room are no kind, and of 8
   * and 5 only the 8 are copies. */
  const ObjectPtr solid = body_of(with(Occupancy::Solid, false)), room = body_of(with(Occupancy::Empty, false), 1);
  for (const int times : {7, 8}) {
    Bodies all;
    for (int i = 0; i < 5; i++) {
      all.append(stands(room, 100 + i, at_x(-10 - 5 * i)));
    }
    add_row(all, solid, times, 0);
    const PlacedMesh m = check_with_copies(all);
    UT_CHECK(m.copies.size() == (times == 8 ? 8 : 0) && m.kinds_with_rooms == 0);
    for (const shape::BodyCopy &c : m.copies) {
      UT_CHECK(c.placement >= 5 && m.placements[c.placement].body.get() == solid.get());
    }
  }
}

/* What makes two bodies equal. */
void test_equal()
{
  const Mesh one = post(30, 0.3);
  const Names plain = {{"side", "oak"}, {"top", ""}};
  const auto kinds = [](const ObjectPtr &a, const ObjectPtr &b, const char *of_a = "", const char *of_b = "") {
    Bodies all;
    for (int i = 0; i < 4; i++) {
      add_row(all, a, 2, 10 * i, of_a);
      add_row(all, b, 2, 10 * i + 5, of_b);
    }
    return check_with_copies(all);
  };
  const auto pair = [&](const ObjectPtr &a, const ObjectPtr &b, const char *of_a = "", const char *of_b = "") {
    const PlacedMesh m = kinds(a, b, of_a, of_b);
    UT_CHECK(m.copies.size() == 16); /* 8 of each */
    return m.kinds.size() == 1;
  };
  const ObjectPtr first = body_of(one, 0, plain);
  UT_CHECK(pair(first, first) && pair(first, body_of(one, 1, plain)));
  UT_CHECK(!pair(first, body_of(one, 1, {{"side", "pine"}, {"top", ""}})));
  UT_CHECK(!pair(first, body_of(one, 1, {{"side", "oak"}, {"top", "oak"}})));
  UT_CHECK(!pair(first, body_of(one, 1, {{"top", "oak"}, {"side", ""}})));
  UT_CHECK(!pair(first, body_of(post(30, 0.3 + 1.0 / 4096), 1, plain)));
  UT_CHECK(!pair(first, first, "", "stone"));
  UT_CHECK(pair(first, body_of(one, 1, plain), "stone", "stone"));

  /* two materials from the placement: two kinds with one mesh */
  Bodies all;
  add_row(all, first, 9, 0, "stone");
  add_row(all, body_of(one, 1, plain), 8, 20, "brick");
  const PlacedMesh m = check_with_copies(all);
  UT_CHECK(m.kinds.size() == 2 && m.copies.size() == 17 && m.kinds[0].mesh.get() == m.kinds[1].mesh.get());
  UT_CHECK(m.kinds[0].material_name(0) == string("stone") && m.kinds[1].material_name(0) == string("brick"));
  UT_CHECK(m.kinds[0].material_name(1) == string("oak") && m.materials.size() == 0 && m.positions.size() == 0);
  /* its ids come from the body that stands there */
  UT_CHECK(m.face(m.placements[3].first_face).face_id != m.face(m.placements[12].first_face).face_id);
  /* and names that no face has don't count */
  Mesh unused = one;
  for (Mesh::Face &f : unused.faces) {
    f.name = "side";
  }
  UT_CHECK(pair(body_of(unused, 0, {{"side", "a"}}), body_of(unused, 1, {{"side", "a"}, {"top", "b"}})));
}

/* Two bodies that differ only in where a vertex normal looks are different: a flat face, and a curved one. */
void test_curved()
{
  const auto made = [](BodyParts parts) {
    std::string why;
    ObjectPtr out = built_body(std::move(parts), why);
    UT_CHECK(out);
    return out;
  };
  const ObjectPtr hill = made(ground_body(4, true));
  UT_CHECK(triangles_of(hill) > 128);
  Bodies all;
  for (int i = 0; i < 10; i++) {
    all.append(stands(hill, i, turned_at(60 * i, 20 * i, i, 37 * i), i % 3 == 1));
  }
  const PlacedMesh m = check_with_copies(all, 1e-3);
  UT_CHECK(m.copies.size() == 10 && m.kinds.size() == 1 && m.kinds[0].mesh->materials.size() == 3);
  /* its own ground has no space behind it */
  UT_CHECK(copies_of(made(ground_body(4, false)), 10) == 0);
}

/* Random bodies at random places. What has to be listed is counted by what was asked for. */
void test_random()
{
  litestl::test::SplitMix64 random(41);
  int listed = 0, stayed = 0, mirrored = 0;
  for (int round = 0; round < 40; round++) {
    struct Design {
      ObjectPtr body[3]; /* from three nodes */
      bool fits = false;
    };
    std::vector<Design> designs;
    const int count = 1 + int(random.below(5));
    for (int d = 0; d < count; d++) {
      const int sides = int(random.range(20, 34));
      Mesh m = post(sides, 0.2 + 0.01 * d + 0.5 * random.unit());
      const bool room = random.below(5) == 0;
      m.spaces = {room ? Occupancy::Empty : random.coin() ? Occupancy::Solid : Occupancy::Unknown};
      const Names names = {{"side", random.coin() ? "" : "oak"}, {"top", random.coin() ? "" : "tin"}};
      Design made;
      made.fits = !room && 4 * sides - 4 >= 100;
      for (int node = 0; node < 3; node++) {
        made.body[node] = body_of(m, 10 * d + node, names);
      }
      designs.push_back(made);
    }
    Bodies all;
    std::vector<std::pair<int, std::string>> which;
    std::map<std::pair<int, std::string>, int> times;
    const int bodies = int(random.range(5, 90));
    for (int i = 0; i < bodies; i++) {
      const int d = int(random.below(uint64_t(count)));
      const std::string material = random.below(3) == 0 ? "stone" : "";
      const double x = 200 * random.unit() - 100, y = 200 * random.unit() - 100, z = 20 * random.unit();
      const Frame f = turned_at(x, y, z, 360 * random.unit());
      const bool flip = random.below(4) == 0;
      const auto &body = designs[size_t(d)].body[random.below(3)];
      all.append(stands(body, int(random.below(1000)) * 100 + i, f, flip, material));
      which.push_back({d, material});
      times[which.back()]++;
      mirrored += flip;
    }
    const PlacedMesh m = check_with_copies(all);
    int wrong = 0;
    for (int i = 0; i < bodies; i++) {
      const bool want = designs[size_t(which[size_t(i)].first)].fits && times[which[size_t(i)]] >= 8;
      wrong += (m.copy_at(uint32_t(i)) != nullptr) != want;
      (want ? listed : stayed)++;
    }
    UT_CHECK(wrong == 0);
  }
  printf("random: %d copies, %d bodies in the mesh, %d mirrored\n", listed, stayed, mirrored);
  UT_CHECK(listed > 300 && stayed > 300 && mirrored > 200);
}

/* The keys of the copies name them. */
void test_keys()
{
  const ObjectPtr a = body_of(post(26, 0.2)), b = body_of(post(27, 0.2));
  Bodies all;
  add_row(all, a, 8, 0);
  add_row(all, b, 8, 100);
  const auto keys = [](const Bodies &bodies) {
    std::map<std::pair<int64_t, std::array<double, 2>>, PersistentId> out;
    const PlacedMesh m = placed_mesh(bodies, true);
    for (const shape::BodyCopy &c : m.copies) {
      const auto &matrix = m.placements[c.placement].matrix;
      out[{bodies[c.placement].output, {matrix.m[0][3], matrix.m[1][3]}}] = c.key;
    }
    UT_CHECK(out.size() == m.copies.size());
    return out;
  };
  const auto before = keys(all);
  UT_CHECK(before.size() == 16);
  /* in another order, and with others that aren't copies between them */
  Bodies turned;
  for (size_t i = all.size(); i-- > 0;) {
    turned.append(stands(body_of(post(4, 0.2)), 500 + int(i), at_x(-20.0 - double(i))));
    turned.append(all[i]);
  }
  UT_CHECK(keys(turned) == before);
  /* moved: the same keys at other places */
  Bodies moved = all;
  std::set<PersistentId> old, now;
  for (PlacedBody &body : moved) {
    body.matrix.m[2][3] += 3;
  }
  for (const auto &[at, key] : before) {
    old.insert(key);
  }
  for (const auto &[at, key] : keys(moved)) {
    now.insert(key);
  }
  UT_CHECK(old.size() == 16 && old == now);
  /* 40 outputs with one body each, all with the same id: a graph without rooms has them so */
  Bodies outputs;
  for (int i = 0; i < 40; i++) {
    outputs.append(stands(a, 0, at_x(3 * i)));
    outputs.last().output = 1000 + i;
  }
  const auto first = keys(outputs);
  now.clear();
  for (const auto &[at, key] : first) {
    now.insert(key);
  }
  UT_CHECK(now.size() == 40);
  std::reverse(outputs.begin(), outputs.end());
  UT_CHECK(keys(outputs) == first);
  /* the same output and id, at several places */
  for (PlacedBody &body : outputs) {
    body.output = 7;
  }
  now.clear();
  for (const auto &[at, key] : keys(outputs)) {
    now.insert(key);
  }
  UT_CHECK(now.size() == 40);
}

/* What the list has beside the meshes: an origin, a content, and nothing that depends on the bodies in the mesh. */
void test_list()
{
  const ObjectPtr a = body_of(post(26, 0.2));
  Bodies all;
  for (int i = 0; i < 9; i++) {
    all.append(stands(a, i, frame_at(4e6 + i, -3e6, 100)));
  }
  const PlacedMesh m = placed_mesh(all, true);
  const shape::BodyCopyList list = copy_list(m);
  UT_CHECK(list.count() == 9 && list.origin[0] == 4e6 + 4 && list.origin[1] == -3e6 && list.origin[2] == 100);
  UT_CHECK(list.transforms[3] == -4 && list.transforms[12 * 8 + 3] == 4 && list.bytes() > 9 * 64);
  Bodies more;
  more.append(stands(body_of(post(5, 1)), 77, Frame()));
  for (const PlacedBody &b : all) {
    more.append(b);
  }
  const PlacedMesh shifted = placed_mesh(more, true);
  UT_CHECK(copy_list(shifted).content == list.content && shifted.copies[0].placement == 1);
  all[3].matrix.m[0][3] += 0.25;
  UT_CHECK(copy_list(placed_mesh(all, true)).content != list.content);
  UT_CHECK(copy_list(placed_mesh({}, true)).count() == 0);
  /* with the origin of wires, and too far away */
  shape::BodyCopyList other;
  string why;
  const double origin[3] = {4e6, -3e6, 0};
  UT_CHECK(shape::build_body_copies(m, origin, other, why) && other.transforms[3] == 0 && other.transforms[11] == 100);
  UT_CHECK(other.content != list.content);
  all[0].matrix.m[0][3] = 1e39;
  UT_CHECK(!shape::build_body_copies(placed_mesh(all, true), nullptr, other, why) && other.count() == 0);
  UT_CHECK(std::string(why.c_str()).find("too far away") != std::string::npos);
}

/* A list that would be too long, a mesh that would be too large, and bodies that are too large for exact floats. */
void test_limits()
{
  const ObjectPtr a = body_of(post(26, 0.2)), b = body_of(post(27, 0.2)), c = body_of(post(28, 0.2));
  Bodies all;
  add_row(all, a, 10, 0);
  add_row(all, b, 12, 100);
  add_row(all, c, 8, 200);
  const auto listed = [&](uint64_t most) {
    const PlacedMesh m = placed_mesh(all, true, most);
    std::string text;
    for (const uint32_t at : {0, 10, 22}) {
      text += m.copy_at(at) ? "yes " : "no ";
    }
    return text;
  };
  UT_CHECK(listed(30) == "yes yes yes " && listed(29) == "yes yes no " && listed(21) == "yes no yes ");
  UT_CHECK(listed(9) == "no no yes " && listed(7) == "no no no " && listed(0) == "no no no ");

  PlacedMesh m;
  string why;
  shape::MeshLimits small;
  small.indices = 3 * 1000;
  UT_CHECK(!shape::build_placed_mesh({all.data(), all.size()}, small, m, why));
  UT_CHECK(shape::build_placed_mesh({all.data(), all.size()}, small, m, why, shape::CopyRule{true}));
  UT_CHECK(m.copies.size() == 30);
  small.indices = 3 * 99; /* less than one of them, so none is a copy, and the mesh is as large as before */
  UT_CHECK(!shape::build_placed_mesh({all.data(), all.size()}, small, m, why, shape::CopyRule{true}));
  UT_CHECK(m.copies.size() == 0 && m.kinds.size() == 0);

  /* 2,048 m from its own origin a float still has every step */
  const auto from = [](double x) {
    Mesh far = post(26, 1);
    for (auto &p : far.points) {
      p[0] += x;
    }
    return copies_of(body_of(far), 8);
  };
  UT_CHECK(from(2046) == 8 && from(2049) == 0);
}

/* The graphs of plans 5 and 6 with the values of their files. */
void test_kept_graphs()
{
  struct Proof : Bench {
    explicit Proof(const std::string &name)
    {
      table = &product_table();
      const std::string text = read_file(name + ".graph.txt");
      use(text);
      Error error;
      UT_CHECK(read_values(read_file(name + ".values.txt"), program, *table, layout, hash_graph_text(text), Limits(),
                           values, error));
      run_ok();
    }
  };
  for (const char *name : {"building", "power_line", "barriers"}) {
    Proof f(name);
    Bodies all;
    const auto &outs = f.program.defs[f.program.root].outs;
    for (int i = 0; i < int(outs.size()); i++) {
      string why;
      UT_CHECK(shape::add_bodies(*f.table, outs[i].type, f.r.outputs[i], view(outs[i].name), all, why) !=
               shape::BodyList::Wrong);
    }
    const PlacedMesh m = check_with_copies(all);
    printf("%s: %zu bodies, %zu copies of %zu kinds, %u kinds with rooms\n", name, m.placements.size(),
           m.copies.size(), m.kinds.size(), m.kinds_with_rooms);
  }
}

} // namespace

int main()
{
  test_rule();
  test_spaces();
  test_equal();
  test_curved();
  test_random();
  test_keys();
  test_list();
  test_limits();
  test_kept_graphs();
  return ut_test_end();
}
