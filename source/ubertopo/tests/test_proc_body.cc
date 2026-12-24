/* The body type of the bridge spike (support/proc/spike_ops.h): what a rename keeps and what it
 * refuses, a body in the state, and the errors of the ops. The fence is in test_proc_run. */

#include "support/proc/spike_bench.h"

#include "ubertopo/ops/primitives.h"
#include "ubertopo/topo/edit/editor.h"

#include <algorithm>
#include <cstring>
#include <functional>
#include <map>
#include <vector>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::proc_spike;
using namespace ubertopo::test;
using litestl::math::double3;
using topo::EdgeRef;
using topo::Editor;
using topo::FaceRef;
using topo::VertRef;

namespace {

PersistentId pid(uint64_t n)
{
  return ident::derive(ident::tag::TestOnly, "body", int64_t(n));
}

/* Two boxes, 24 rows in all. The second one is of its own height. */
BodyArrays two_boxes()
{
  BodyArrays a;
  a.mesh = ops::box_arrays(1.0, 2.0, 3.0);
  const ops::MeshArrays b = ops::box_arrays(1.0, 2.0, 0.5);
  for (size_t i = 0; i < b.positions.size(); i++) {
    a.mesh.positions.append(b.positions[i] + (i % 3 == 0 ? 5 : 0));
  }
  for (const uint32_t &v : b.loops) {
    a.mesh.loops.append(8 + v);
  }
  a.mesh.loop_sizes.concat(b.loop_sizes);
  a.mesh.face_loops.concat(b.face_loops);
  for (int i = 0; i < 16; i++) {
    a.vert_ids.append(pid(i));
  }
  for (int i = 0; i < 12; i++) {
    a.face_ids.append(pid(100 + i));
  }
  return a;
}

Complex built(const BodyArrays &a)
{
  Complex k;
  string why;
  if (!build_body(a, k, why)) {
    fprintf(stderr, "%s\n", why.c_str());
    UT_CHECK(false);
  }
  return k;
}

/* id -> derive(salt, id) for every vertex and face, or back. */
IdMap salted(const Complex &k, int salt, bool back = false)
{
  IdMap map;
  auto add = [&](PersistentId id) {
    const PersistentId other = ident::derive(ident::tag::TestOnly, salt, id);
    back ? map.set(other, id) : map.set(id, other);
  };
  k.verts.for_each_live([&](uint32_t i) { add(k.vert_id(VertRef(i))); });
  k.faces.for_each_live([&](uint32_t i) { add(k.face_id(FaceRef(i))); });
  return map;
}

Complex renamed(const Complex &k, const IdMap &map)
{
  Complex out;
  string why;
  if (!rename_body(k, map, out, why)) {
    fprintf(stderr, "%s\n", why.c_str());
    UT_CHECK(false);
  }
  return out;
}

/* By face id, the ids of each loop's corners in order, from the first one. */
std::map<PersistentId, std::vector<std::vector<PersistentId>>> loops_of(const Complex &k)
{
  std::map<PersistentId, std::vector<std::vector<PersistentId>>> out;
  k.faces.for_each_live([&](uint32_t i) {
    k.for_each_loop(FaceRef(i), [&](topo::LoopRef l) {
      std::vector<PersistentId> loop;
      k.for_each_coedge(l, [&](topo::CoedgeRef c) { loop.push_back(k.vert_id(k.start_vert(c))); });
      out[k.face_id(FaceRef(i))].push_back(loop);
    });
  });
  return out;
}

void test_rename_keeps()
{
  const Complex k = built(two_boxes());
  UT_CHECK(good_body(k, 16, 24, 12, 3));
  for (int salt = 1; salt <= 20; salt++) {
    const IdMap map = salted(k, salt);
    const Complex r = renamed(k, map);
    UT_CHECK(good_body(r, 16, 24, 12, 3));
    const auto from = positions(k), to = positions(r);
    for (const auto &[id, p] : from) {
      const auto it = to.find(map(id));
      UT_CHECK(it != to.end() && it->second[0] == p[0] && it->second[1] == p[1] && it->second[2] == p[2]);
    }
    const auto loops = loops_of(r);
    for (const auto &[face, list] : loops_of(k)) {
      const auto it = loops.find(map(face));
      UT_CHECK(it != loops.end() && it->second.size() == list.size());
      for (size_t l = 0; it != loops.end() && l < list.size(); l++) {
        std::vector<PersistentId> want;
        for (PersistentId id : list[l]) {
          want.push_back(map(id));
        }
        UT_CHECK(it->second[l] == want);
      }
    }
  }
}

/* One body, renamed in other ways: the hash is the same one. */
void test_rename_ways()
{
  const BodyArrays a = two_boxes();
  const Complex k = built(a);
  const Hash128 hash = topo::content_hash(k);
  const IdMap first = salted(k, 1);
  const Complex r = renamed(k, first);
  const Hash128 want = topo::content_hash(r);
  UT_CHECK(!(want == hash));

  /* no change, and there and back */
  UT_CHECK(topo::content_hash(renamed(k, IdMap())) == hash);
  UT_CHECK(topo::content_hash(renamed(r, salted(k, 1, true))) == hash);

  /* over other ids */
  for (int salt = 2; salt < 12; salt++) {
    const Complex other = renamed(k, salted(k, salt));
    UT_CHECK(topo::content_hash(renamed(renamed(other, salted(k, salt, true)), first)) == want);
  }

  /* built with the new ids at once, and from faces in another order */
  BodyArrays b = a;
  for (PersistentId &id : b.vert_ids) {
    id = first(id);
  }
  for (PersistentId &id : b.face_ids) {
    id = first(id);
  }
  UT_CHECK(topo::content_hash(built(b)) == want);
  BodyArrays c;
  c.vert_ids = b.vert_ids;
  c.mesh.positions = b.mesh.positions;
  for (int f = 11; f >= 0; f--) { /* each face is one loop of 4 */
    c.face_ids.append(b.face_ids[f]);
    c.mesh.face_loops.append(1);
    c.mesh.loop_sizes.append(4);
    for (int i = 0; i < 4; i++) {
      c.mesh.loops.append(b.mesh.loops[4 * f + i]);
    }
  }
  UT_CHECK(topo::content_hash(built(c)) == want);

  /* read from bytes, and with rows deleted in it */
  litestl::io::ByteWriter w;
  topo::write(k, w);
  litestl::io::ByteReader in(w.data(), w.size());
  Complex saved;
  UT_CHECK(topo::read(saved, in) && topo::content_hash(renamed(saved, first)) == want);
  Complex edited = k;
  {
    Editor<double> ed(edited);
    VertRef v;
    UT_CHECK(ed.make_vertex(double3(9, 9, 9), pid(500), &v) == topo::EditCode::Ok);
    UT_CHECK(ed.kill_vertex(v) == topo::EditCode::Ok);
  }
  UT_CHECK(topo::content_hash(renamed(edited, first)) == want);
}

/* Each thing that a rename would lose is refused, and the message names it. */
void test_refusals()
{
  struct Case {
    const char *what;
    std::function<void(Complex &)> change;
  };
  const litestl::attr::PoolRef ref{1, 0};
  const Case cases[] = {
      {"an attribute column",
       [](Complex &k) { k.verts.group().ensure<litestl::attr::Column<int32_t>>("mark", 3); }},
      {"an attribute column",
       [](Complex &k) { k.faces.group().ensure<litestl::attr::Column<int32_t>>("material", 3); }},
      {"an attribute column",
       [](Complex &k) { k.coedges.group().ensure<litestl::attr::Column<double>>("u", 0.5); }},
      {"a vertex without edges",
       [](Complex &k) {
         Editor<double> ed(k);
         UT_CHECK(ed.make_vertex(double3(9, 9, 9), pid(500)) == topo::EditCode::Ok);
       }},
      {"a wire",
       [](Complex &k) {
         Editor<double> ed(k);
         VertRef a, b;
         UT_CHECK(ed.make_vertex(double3(9, 9, 9), pid(500), &a) == topo::EditCode::Ok);
         UT_CHECK(ed.make_vertex(double3(9, 9, 8), pid(501), &b) == topo::EditCode::Ok);
         UT_CHECK(ed.make_edge(a, b) == topo::EditCode::Ok);
       }},
      {"a curved edge", [&](Complex &k) { k.edges.get<".e.curve">().set(3, ref); }},
      {"a curve on a surface", [&](Complex &k) { k.coedges.get<".c.pcurve">().set(3, ref); }},
      {"a face with a surface", [](Complex &k) { k.faces.get<".f.surface">().set(2, topo::GeomRef{1, 0}); }},
      {"a face with flags", [](Complex &k) { k.faces.get<".f.flags">().set(2, 1); }},
      {"a face with a side hint",
       [](Complex &k) {
         Editor<double> ed(k);
         UT_CHECK(ed.set_side_hint(FaceRef(4), 1, pid(7)) == topo::EditCode::Ok);
       }},
      {"an edge with a tolerance",
       [](Complex &k) {
         Editor<double> ed(k);
         UT_CHECK(ed.set_edge_tol(EdgeRef(5), 0x1p-10) == topo::EditCode::Ok);
       }},
      {"an edge whose id doesn't follow from its vertices",
       [](Complex &k) { k.edges.get<".id">().set(5, pid(8)); }},
      {"a tolerance that isn't the default", [](Complex &k) { k.global.get<".g.curve_tol">().set(0, 0x1p-20); }},
      {"a tolerance that isn't the default", [](Complex &k) { k.global.get<".g.skeleton_tol">().set(0, 0x1p-5); }},
      {"a tolerance that isn't the default", [](Complex &k) { k.global.get<".g.max_edge_tol">().set(0, 0x1p-5); }},
      {"the permission for faces that aren't planar",
       [](Complex &k) { k.global.get<".g.allows_projectable">().set(0, true); }},
      {"a tile frame", [](Complex &k) { k.frame.origin = double3(1, 0, 0); }},
      {"a tile frame", [](Complex &k) { k.frame.quantum_log2 = -12; }},
      {"a tile frame", [](Complex &k) { k.frame.frame_id = 5; }},
  };
  const Complex k = built(two_boxes());
  for (const Case &c : cases) {
    Body body;
    body.k = k;
    c.change(body.k);
    string why;
    const ObjectPtr out = body_fns().rename(body, IdMap(), why);
    const bool found = std::string(why.c_str()).find(c.what) != std::string::npos;
    if (out || !found) {
      fprintf(stderr, "wanted: %s\n   got: %s\n", c.what, why.c_str());
    }
    UT_CHECK(!out && found);
  }

  /* two elements that would get one id */
  Complex out;
  string why;
  IdMap map;
  map.set(pid(0), pid(1));
  UT_CHECK(!rename_body(k, map, out, why) && why.size() > 0);
  map = IdMap();
  map.set(pid(100), pid(101));
  UT_CHECK(!rename_body(k, map, out, why) && why.size() > 0);
  /* at one place as well: the builder alone would make one vertex of them */
  BodyArrays a = two_boxes();
  for (int c = 0; c < 3; c++) {
    a.mesh.positions[3 * 8 + c] = a.mesh.positions[3 * 0 + c];
  }
  a.vert_ids[8] = a.vert_ids[0];
  UT_CHECK(!build_body(a, out, why) && why.size() > 0);
}

/* The evaluator reports a refusal at the node whose group the body leaves. */
void test_refusal_in_a_run()
{
  static OpTable table;
  SpikeTypes types;
  string why;
  UT_CHECK(add_spike_ops(table, types, why));
  const OpFn paint = [](OpCall &call) {
    Body body = call.object<Body>(0);
    body.k.faces.group().ensure<litestl::attr::Column<int32_t>>("mark", 3);
    call.give(0, make_object(std::move(body)));
  };
  UT_CHECK(add_op(table, "test.paint", {{"body", types.body}}, {{"body", types.body}}, paint, why));
  const char *inner = R"(  out 1 body "body"
  node 5 body.box
    size_x = value
    size_y = value
    size_z = value
  node 6 test.paint
    body = 5 body
  result 1 = 6 body
)";
  SpikeBench b;
  b.table = &table;
  auto sizes = [&](const char *def) {
    for (int c = 0; c < 3; c++) {
      b.set(def, 5, number(1 + c), ValueSlot::Kind::Input, c);
    }
  };
  b.use(graph_text(std::string("def d1 root\n") + inner, {}));
  sizes("d1");
  b.run_ok(); /* nothing crosses a group: the column is no problem */
  b.use(graph_text(std::string("def d1 group\n") + inner + R"(def d2 root
  out 1 body "body"
  node 9 group d1
  result 1 = 9 1
)",
                   {}));
  sizes("d1");
  UT_CHECK(!b.attempt());
  const std::string message = b.r.error.describe().c_str();
  if (message.find("an attribute column") == std::string::npos) {
    fprintf(stderr, "another error: %s\n", message.c_str());
    UT_CHECK(false);
  }
}

/* A tower that is one storey higher after each run: a body in the state, saved as text between runs. */
void test_body_in_state()
{
  const std::string text = graph_text(R"(def d1 root
  out 1 body "tower"
  node 5 body.box
    size_x = value
    size_y = value
    size_z = value
  node 6 feedback.read.body
    initial = 5 body
  node 7 body.extrude
    body = 6 value
    face = 5 top
    distance = value
  node 8 feedback.write.body
    pair = 6 pair
    value = 7 body
  result 1 = 7 body
)",
                                      {});
  SpikeBench whole(text), parts(text);
  for (SpikeBench *b : {&whole, &parts}) {
    for (int c = 0; c < 3; c++) {
      b->set("d1", 5, number(1 + c), ValueSlot::Kind::Input, c);
    }
    b->set("d1", 7, number(0.5), ValueSlot::Kind::Input, 2);
  }
  string saved;
  for (uint32_t n = 1; n <= 4; n++) {
    whole.run_ok();
    if (n > 1) {
      Error error;
      parts.cache.clear();
      parts.state = State();
      UT_CHECK(read_state(view(saved), *parts.table, Limits(), parts.state, error));
    }
    parts.run_ok();
    saved = write_state(*parts.table, parts.state);
    UT_CHECK(good_body(whole.body(0), 8 + 4 * n, 12 + 8 * n, 6 + 4 * n, 2));
    UT_CHECK(whole.r.outputs[0].hash() == parts.r.outputs[0].hash());
    double top = 0;
    for (const auto &[id, p] : positions(whole.body(0))) {
      top = std::max(top, p[2]);
    }
    UT_CHECK(top == 3 + 0.5 * n);
  }

  /* bytes that were changed are refused, or are a body in the one form it has */
  const TypeFns fns = body_fns();
  const ReadContext from{spike_table().table, Limits().max_depth};
  string bytes;
  fns.write(*whole.r.outputs[0].object(), bytes);
  Random rng(7);
  int accepted = 0;
  for (int i = 0; i < 2000; i++) {
    std::string bad(view(bytes));
    if (i % 10 == 0) {
      bad.resize(size_t(rng.below(int(bad.size()))));
    } else {
      bad[size_t(rng.below(int(bad.size())))] ^= char(1 << rng.below(8));
    }
    string why, again;
    if (const ObjectPtr read = fns.read(from, bad, why)) {
      fns.write(*read, again);
      UT_CHECK(view(again) == bad);
      accepted++;
    } else {
      UT_CHECK(why.size() > 0);
    }
  }
  printf("%d of 2000 damaged bodies are still bodies\n", accepted);
}

/* The tower again, now through a group: the box is made and grown in it, and the body is kept outside.
 * Each run the body leaves the group and comes back in the next one, where the box's top is known by
 * its inner id. */
void test_back_into_group()
{
  const std::string text = graph_text(R"(def d1 group
  in 1 body "tower"
  out 2 body "box"
  out 3 body "higher"
  node 5 body.box
    size_x = value
    size_y = value
    size_z = value
  node 7 body.extrude
    body = in 1
    face = 5 top
    distance = value
  result 2 = 5 body
  result 3 = 7 body
def d2 root
  out 1 body "tower"
  node 6 feedback.read.body
    initial = 9 2
  node 8 feedback.write.body
    pair = 6 pair
    value = 9 3
  node 9 group d1
    1 = 6 value
  result 1 = 9 3
)",
                                      {});
  SpikeBench b(text);
  for (int c = 0; c < 3; c++) {
    b.set("d1", 5, number(1 + c), ValueSlot::Kind::Input, c);
  }
  b.set("d1", 7, number(0.5), ValueSlot::Kind::Input, 2);
  std::set<PersistentId> before;
  for (uint32_t n = 1; n <= 4; n++) {
    b.run_ok();
    UT_CHECK(good_body(b.body(0), 8 + 4 * n, 12 + 8 * n, 6 + 4 * n, 2));
    UT_CHECK(b.r.stats.renames.changed_back > 0);
    std::set<PersistentId> now;
    for (const auto &[id, p] : positions(b.body(0))) {
      now.insert(id);
    }
    UT_CHECK(std::includes(now.begin(), now.end(), before.begin(), before.end())); /* what was there keeps its id */
    before = now;
  }
}

/* ---- The ops alone ---- */

/* The ref `top` still names the face after it moved, so it can be extruded again. */
void test_extrude()
{
  const std::string text = graph_text(R"(def d1 root
  out 1 body "body"
  node 5 body.box
    size_x = value
    size_y = value
    size_z = value
  node 6 body.extrude
    body = 5 body
    face = 5 top
    distance = value
  node 7 body.extrude
    body = 6 body
    face = 6 top
    distance = value
  result 1 = 7 body
)",
                                      {});
  SpikeBench b(text);
  for (int c = 0; c < 3; c++) {
    b.set("d1", 5, number(1 + c), ValueSlot::Kind::Input, c);
  }
  b.set("d1", 6, number(1), ValueSlot::Kind::Input, 2);
  b.set("d1", 7, number(1), ValueSlot::Kind::Input, 2);
  b.run_ok();
  UT_CHECK(good_body(b.body(0), 16, 28, 14, 2));
  b.set("d1", 7, number(0), ValueSlot::Kind::Input, 2);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "a zero offset"));
  b.set("d1", 7, number(-0.5), ValueSlot::Kind::Input, 2);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "can't be extruded")); /* the new sides would lie on the old ones */
}

void test_op_errors()
{
  /* node 5 a box, 6 the path, 7 stations, 8 the box at the stations, 9 the box with itself */
  const std::string head = R"(def d1 root
  out 1 body "body"
  node 5 body.box
    size_x = value
    size_y = value
    size_z = value
  node 6 doc.curve
  node 7 curve.stations
    path = 6 path
    spacing = value
)";
  auto path = [&](std::vector<double3> at) {
    Value v;
    for (size_t i = 0; i < at.size(); i++) {
      v.rows.append(SnapshotRow{PersistentId{i + 1, 0xfce}, {at[i][0], at[i][1], at[i][2], 0}});
    }
    return v;
  };
  SpikeBench b;
  auto reset = [&](const char *rest) {
    b.use(graph_text(head + rest, {}));
    for (int c = 0; c < 3; c++) {
      b.set("d1", 5, number(1 + c), ValueSlot::Kind::Input, c);
    }
    b.set("d1", 6, path({double3(0, 0, 0), double3(10, 0, 0)}));
    b.set("d1", 7, number(5), ValueSlot::Kind::Input, 1);
  };
  const char *placed = R"(  node 8 body.place
    body = 5 body
    points = 7 points
  result 1 = 8 body
)";
  reset(placed);
  b.run_ok();
  UT_CHECK(good_body(b.body(0), 3 * 8, 3 * 12, 3 * 6, 4));

  b.set("d1", 5, number(0), ValueSlot::Kind::Input, 1);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "sizes above 0"));
  reset(placed);
  b.set("d1", 7, number(0), ValueSlot::Kind::Input, 1);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "spacing has to be above 0"));
  reset(placed);
  b.set("d1", 7, number(1e-12), ValueSlot::Kind::Input, 1);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "too many stations"));
  reset(placed);
  b.set("d1", 6, path({double3(0, 0, 0)}));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "two vertices"));
  reset(placed);
  b.set("d1", 6, path({double3(0, 0, 0), double3(0, 0, 0)}));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "at one place"));

  reset(R"(  node 9 body.merge
    a = 5 body
    b = 5 body
  result 1 = 9 body
)");
  UT_CHECK(b.fails(ErrorCode::OpFailed, "both bodies have the element"));

  /* the top of another box */
  reset(R"(  node 8 body.box
    size_x = value
    size_y = value
    size_z = value
  node 9 body.extrude
    body = 5 body
    face = 8 top
    distance = value
  result 1 = 9 body
)");
  for (int c = 0; c < 3; c++) {
    b.set("d1", 8, number(1), ValueSlot::Kind::Input, c);
  }
  b.set("d1", 9, number(1), ValueSlot::Kind::Input, 2);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "no face of that id"));

  const char *row = R"(  node 8 points.offset
    points = 7 points
    distance = value
  node 9 body.place
    body = 5 body
    points = 8 points
  result 1 = 9 body
)";
  reset(row);
  b.set("d1", 8, number(1), ValueSlot::Kind::Input, 1);
  b.set("d1", 6, path({double3(0, 0, 0), double3(4, 0, 0), double3(0, 0.1, 0)}));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "turns back"));
  b.set("d1", 6, path({double3(0, 0, 0), double3(0, 0, 4)}));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "above each other"));
}

} // namespace

int main()
{
  test_rename_keeps();
  test_rename_ways();
  test_refusals();
  test_refusal_in_a_run();
  test_body_in_state();
  test_back_into_group();
  test_extrude();
  test_op_errors();
  return ut_test_end();
}
