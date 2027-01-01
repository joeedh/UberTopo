#pragma once

/* What the tests of repeated bodies as copies (dcc/proc/generated_copies.h) share: graphs with many equal posts, what a
 * renderer draws of a block, by the number of the face, and two documents with the same graph and the same edits, of
 * which one lists its repeated bodies. */

#include "proc_barriers_proof.h"
#include "proc_generated_picks.h"

#include "../support/body_copies_check.h"

namespace {

using CopyKind = dcc::GeneratedCopy::Kind;
using test::DrawnByNumber;

/* ---- Graphs ---- */

/* The nodes that place the rows of posts_recipe(), whose input `spacing` changes how many there are. */
constexpr int64_t kFew = 90101, kMany = 90102;

/* A turned post, 2 m high. With 40 sides it has 156 triangles. */
Arg turned_post(Steps &s, double radius, const char *klass, const char *material, int sides,
                const char *inside = "solid")
{
  const Arg side = section(s, 0, false,
                           {{"foot", lit(0.0), lit(0.0), "foot"},
                            {"edge", lit(radius), lit(0.0), klass},
                            {"top", lit(radius), lit(2.0), "top"},
                            {"end", lit(0.0), lit(2.0), ""}});
  const Arg shape =
      s.add("revolve", "shape", {{"section", side}, {"segments", lit(sides)}, {"material", lit(material)}});
  std::vector<NamedArg> in = {{"shape", shape}};
  if (inside[0]) {
    in.push_back({"inside", lit(inside)});
  }
  return part(s, s.add("body.finish", "body", in, {Steps::text("check", "quick")}), 0, {});
}
/* An output with a post every @p step metres along y = @p y, from the node @p stations. */
void row_of(RecipeDef &d, Steps &s, const char *name, const Arg &post, double y, double length, double step,
            int64_t stations, const char *material = "")
{
  const Arg curve = path(d, stations + 1000, {{"a", 0, y, 0}, {"b", length, y, 0}}, false);
  d.node(stations, "curve.stations", {{"curve", curve}, {"spacing", lit(step)}, {"anchor", lit(0.0)}},
         {Steps::text("spread", "exact")});
  Arg items = s.add("place.at", "items", {{"frames", at(stations, "items")}, {"prototype", post}});
  if (material[0]) {
    items = with_text(s, items, "material", lit(material));
  }
  give(d, name, "coll", items);
}
/* 3 thick posts first, which are too few. Then 12 thin ones, and more of that kind from other nodes, with another
 * class, and mirrored. Then two rows of 10 whose material is that of the placement. With @p few off the thick ones are
 * left out, so that all bodies are copies. */
Recipe posts_recipe(int sides = 40, bool few = true)
{
  Recipe r("site");
  RecipeDef &d = r.def("site");
  Steps s{d};
  s.last = 10000;
  const Arg thick = turned_post(s, 0.3, "post", "stone", sides), thin = turned_post(s, 0.1, "post", "wood", sides);
  const Arg twin = turned_post(s, 0.1, "post", "wood", sides), pole = turned_post(s, 0.1, "pole", "wood", sides);
  const Arg bare = turned_post(s, 0.1, "post", "", sides);
  if (few) {
    row_of(d, s, "few", thick, 0, 5.0, 2.0, kFew);
  }
  row_of(d, s, "many", thin, 3, 23.0, 2.0, kMany);
  row_of(d, s, "twins", twin, 6, 9.0, 2.0, 90103);
  row_of(d, s, "poles", pole, 9, 9.0, 2.0, 90104);
  row_of(d, s, "wood", bare, 12, 19.0, 2.0, 90105, "wood");
  row_of(d, s, "steel", bare, 15, 19.0, 2.0, 90106, "steel");
  for (int k = 0; k < 3; k++) {
    const Arg frame = s.add("frame.make", "frame", {{"at", lit(2.0 * k, 18.0, 0.0)}, {"x", lit(0.28, -0.96, 0.0)}});
    const Arg item = s.add("place.set", "items", {{"prototype", thin}, {"frame", frame}, {"mirrored", lit(true)}});
    give(d, ("mirrored" + std::to_string(k)).c_str(), "coll", item);
  }
  return r;
}
/* One row of posts. */
Recipe one_row(int times, double step, double radius, int sides, const char *inside = "solid")
{
  Recipe r("site");
  RecipeDef &d = r.def("site");
  Steps s{d};
  s.last = 10000;
  row_of(d, s, "posts", turned_post(s, radius, "post", "wood", sides, inside), 0, (times - 0.5) * step, step, kMany);
  return r;
}
/* The building G1, which has rooms, with a row of posts through it. */
Recipe house_with_posts()
{
  Recipe r = building_recipe();
  RecipeDef &d = r.def("site");
  Steps s{d};
  s.last = 10000;
  const Arg post = turned_post(s, 0.15, "post", "wood", 40);
  const Arg curve = path(d, 20000, {{"a", 96, -44, 0.2}, {"b", 116, -28, 0.2}}, false);
  d.node(kMany, "curve.stations", {{"curve", curve}, {"spacing", lit(0.7)}, {"anchor", lit(0.0)}},
         {Steps::text("spread", "exact")});
  give(d, "posts", "coll", s.add("place.at", "items", {{"frames", at(kMany, "items")}, {"prototype", post}}));
  return r;
}
/* Another value for the spacing of a row. */
bool set_spacing(World &w, int64_t node, double metres)
{
  return w.edit(w.root, "Change",
                [=](cd::GraphEdit &g) { return g.setLiteral(cd::NodeId{node}, "spacing", number(metres)); });
}

/* ---- What a renderer gets ---- */

/* Adds the faces of one mesh to @p out. @p first is what is added to the attribute Face, and @p to the copy's place. */
template <typename Material>
void take_faces(DrawnByNumber &out, const cd::GeometryBuffers &buf, const cd::mat4d &to, uint32_t first,
                const Material &material)
{
  const double *m = static_cast<const double *>(to);
  const double3 x(m[0], m[1], m[2]), y(m[4], m[5], m[6]), z(m[8], m[9], m[10]);
  const bool turns = dot(cross(x, y), z) < 0;
  const auto &faces = buf.attribute(0);
  std::map<uint32_t, uint32_t> place; /* of each vertex in its face */
  std::map<uint32_t, uint32_t> count;
  UT_CHECK(buf.valid() && ok(buf.validate()) && buf.attributeGiven(0) && buf.attributeGiven(1));
  for (uint32_t v = 0; v < buf.vertexCount(); v++) {
    const float *p = &buf.positions()[3 * size_t(v)], *n = &buf.attribute(1)[3 * size_t(v)];
    test::DrawnFace &face = out[first + uint32_t(faces[v])];
    place[v] = count[uint32_t(faces[v])]++;
    face.at.push_back({m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12], m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13],
                       m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14]});
    /* a copy can have a size, and a renderer makes the normals 1 long */
    const double3 normal = unit(along(along(along(double3(0, 0, 0), n[0], x), n[1], y), n[2], z));
    face.normals.push_back({normal[0], normal[1], normal[2]});
  }
  for (size_t t = 0; t < buf.indices().size() / 3; t++) {
    const uint32_t *v = &buf.indices()[3 * t];
    test::DrawnFace &face = out[first + uint32_t(faces[v[0]])];
    face.triangles.push_back(
        test::smallest_first({place[v[0]], place[v[turns ? 2 : 1]], place[v[turns ? 1 : 2]]}));
    face.material = material(buf.materials().size() > 0 ? buf.materials()[t] : 0);
  }
}
/* All faces that a block shows, as coredcc gives them to a renderer: the mesh, and the copies that aren't wires. The
 * numbers of a copy's faces are those that generated_copy_face() says. */
DrawnByNumber drawn_by(World &w, const World::Shown &s)
{
  const cd::GeometryAttribute attributes[] = {{"face", 1}, {"normal", 3}};
  DrawnByNumber out;
  cd::GeometryBuffers mesh;
  cd::mat4d here;
  here.identity();
  UT_CHECK(ok(mesh.init(attributes)) && ok(mesh.update(w.ctx, s.block)));
  if (mesh.vertexCount() > 0) {
    take_faces(out, mesh, here, 0, [&](uint32_t m) { return std::string(mesh.materialName(m)); });
  }
  const dcc::Generated &block = w.data(s.block);
  cd::InstanceBuffers copies;
  UT_CHECK(ok(copies.update(w.ctx, s.block)) && copies.valid());
  const cd::InstanceList &list = copies.list();
  std::map<uint32_t, std::unique_ptr<cd::GeometryBuffers>> made;
  int wrong = 0;
  for (size_t i = 0; i < list.count(); i++) {
    const dcc::GeneratedCopy copy = dcc::generated_copy(block, int32_t(i));
    if (copy.kind != CopyKind::Body) {
      wrong += copy.kind != CopyKind::Wire;
      continue;
    }
    std::unique_ptr<cd::GeometryBuffers> &buf = made[list.prototype[i]];
    if (!buf) {
      buf = std::make_unique<cd::GeometryBuffers>();
      UT_CHECK(ok(buf->init(attributes)) && ok(buf->update(w.ctx, copies, int32_t(list.prototype[i]))));
    }
    const uint32_t first = dcc::generated_copy_face(block, w.version(s.block), int32_t(i), 0);
    wrong += first != w.mesh(s.block)->placements[size_t(copy.placement)].first_face || out.count(first) > 0;
    take_faces(out, *buf, cd::instanceMatrix(list, i), first, [&](uint32_t m) {
      const int32_t at = cd::instanceMaterial(list, i, m);
      return at < 0 ? std::string() : str(list.materials[size_t(at)]);
    });
  }
  UT_CHECK(wrong == 0);
  return out;
}

/* ---- Two documents ---- */

struct Pair {
  World off, on;
  World::Shown a, b;
  dcc::Generators gens_a, gens_b;
  /* Holds the message from the latest update of the second object. */
  uint64_t copies = 0;
  /* How much larger the bounds may be with copies. coredcc turns the box of a prototype. */
  double loose;

  explicit Pair(const Recipe &r, double loose = 0.3)
      : off(r), on(r), a(off.show("Shown", off.root)), b(on.show("Shown", on.root)), gens_a(off.lib), gens_b(on.lib),
        loose(loose)
  {
    gens_b.set_list_bodies(true);
    off.history.clear(); /* so that no undo takes the graph away */
    on.history.clear();
    bring_over();
  }
  size_t wires() const
  {
    const auto &shown = on.data(b.block).shown->copies;
    return shown ? shown->wire_count() : 0;
  }
  void bring_over()
  {
    update(off, gens_a);
    for (const dcc::GeneratedRun &run : update(on, gens_b)) {
      copies = run.body_copies;
    }
    UT_CHECK(off.state(a.block) == State::Ready && on.state(b.block) == State::Ready);
    if (on.state(b.block) != State::Ready) {
      fprintf(stderr, "%s\n", on.error(b.block).c_str());
    }
    compare();
  }
  /* The same edit in both. */
  template <typename Edit> void change(const Edit &edit)
  {
    const bool one = edit(off, a), other = edit(on, b);
    UT_CHECK(one && other);
    bring_over();
  }

  /* Everything that is known of a face without drawing it. */
  void compare()
  {
    const MeshPtr m = off.mesh(a.block), n = on.mesh(b.block);
    UT_CHECK((m == nullptr) == (n == nullptr));
    if (!m || !n) {
      return;
    }
    int wrong = m->faces != n->faces || m->placements.size() != n->placements.size() || m->wires != n->wires;
    for (uint32_t f = 0; f < std::min(m->faces, n->faces); f++) {
      const PlacedMesh::Face x = m->face(f), y = n->face(f);
      wrong += x.placement_id != y.placement_id || x.face_id != y.face_id;
      const dcc::PickedFace way = dcc::generated_picked_face(on.data(b.block), f);
      wrong += (way.instance >= 0) != (n->copy_at(uint32_t(y.placement)) != nullptr);
      cd::PickHit hit;
      hit.domain = cd::ElementDomain::Face;
      hit.instance = way.instance;
      hit.element = way.element;
      wrong += dcc::generated_hit_face(on.data(b.block), hit) != f;
    }
    UT_CHECK(wrong == 0);
    UT_CHECK(off.list(a, "materials") == on.list(b, "materials"));
    UT_CHECK(copies == n->copies.size() && m->copies.size() == 0);
    /* the bounds can be larger with copies, but not smaller */
    const cd::Box3d x = off.data(a.block).localBounds(), y = on.data(b.block).localBounds();
    for (int c = 0; c < 3 && !x.empty(); c++) {
      UT_CHECK(y.min[c] <= x.min[c] + 1e-6 && x.min[c] - y.min[c] < loose);
      UT_CHECK(y.max[c] >= x.max[c] - 1e-6 && y.max[c] - x.max[c] < loose);
    }
  }
  /* What is drawn. */
  void compare_drawn()
  {
    const DrawnByNumber x = drawn_by(off, a), y = drawn_by(on, b);
    UT_CHECK(!x.empty() && test::same_drawn(y, x, 1e-4));
  }
};

} // namespace
