/* The members rowKey and copyRowKey of a generated block's faces (dcc/proc/generated_row_keys.h): the key of the table
 * row that made a part, and that of the row on which its copy stands (docs/plans/2026-12-29-clicked-rows.md, stage 2).
 * test_proc_copy_row_keys.cc tests the keys that a run finds. */

#include "proc_barriers_proof.h"
#include "proc_generated_picks.h"
#include "proc_site_document.h"

#include "../support/proc_gate.h"
#include "../support/proc_poses.h"
#include "../support/site_scene.h"

#include <functional>

namespace {

using test::DefMaker;
using test::text_value;

/* ---- What the members say ---- */

/* The members of the face with the number @p face, as "rowKey/copyRowKey". They have to be the same by its key. */
std::string keys_at(World &w, const World::Shown &s, uint32_t face)
{
  const std::string number = "faces[" + std::to_string(face) + "].";
  const std::string key = "faces[\"" + w.text(s, (number + "key").c_str()) + "\"].";
  const auto both = [&](const std::string &path) {
    return w.text(s, (path + "rowKey").c_str()) + "/" + w.text(s, (path + "copyRowKey").c_str());
  };
  const std::string out = both(number), by_key = both(key);
  UT_CHECK(out == by_key);
  return out;
}
/* Of the first and the last face of a placement, which have to say the same. */
std::string keys_of(World &w, const World::Shown &s, const PlacedMesh &mesh, int placement)
{
  const uint32_t first = mesh.placements[placement].first_face;
  const bool last = size_t(placement) + 1 == mesh.placements.size();
  const uint32_t end = last ? mesh.faces : mesh.placements[placement + 1].first_face;
  if (first == end) {
    return "wire";
  }
  const std::string out = keys_at(w, s, first);
  UT_CHECK(keys_at(w, s, end - 1) == out);
  return out;
}
/* Of all placements in their order, such as "box/l1 box/l2". */
std::string all_keys(World &w, const World::Shown &s)
{
  std::string out;
  const MeshPtr mesh = w.mesh(s.block);
  for (int i = 0; mesh && i < int(mesh->placements.size()); i++) {
    out += (i ? " " : "") + keys_of(w, s, *mesh, i);
  }
  return out;
}

/* ---- Small graphs ---- */

/* A document whose graphs are written with DefMaker. The outputs are called "901", "902" and so on. */
struct KeyDoc : World {
  using Make = std::function<void(DefMaker &)>;
  dcc::Generators gens;

  KeyDoc() : World(false), gens(lib)
  {
    scene = *cd::newScene(lib, "Scene");
    ctx.setScene(scene);
  }
  explicit KeyDoc(const Make &make) : KeyDoc() { root = graph(make); }

  Graph graph(const Make &make)
  {
    test::PlaceBench plain;
    plain.table = &test::product_table();
    DefMaker d(*plain.table, "d1");
    make(d);
    test::use_defs(plain, {&d});
    /* the outputs have the ids 901 and 902, which the document needs for a node */
    std::string text = str(proc::write_graph(plain.program, *plain.table, plain.layout).text);
    for (const char *line : {"\n  out 90", "\n  result 90"}) {
      for (size_t at = text.find(line); at != std::string::npos; at = text.find(line, at + 1)) {
        text[text.find('9', at)] = '7';
      }
    }
    const proc::Hash128 hash = proc::hash_graph_text(text);
    const std::string values = str(proc::write_values(plain.program, *plain.table, plain.layout, plain.values, hash));
    const TextGraphs graphs = graphs_from_text(*this, text);
    set_values(*this, graphs, values, hash, cd::BlockId());
    history.clear();
    return graphs.root();
  }
  /* A block that shows @p output, or all of them. */
  Shown show_output(const Graph &g, const char *output = "")
  {
    const Shown s = show("Shown", g);
    UT_CHECK(!*output || set_output(s, output));
    return s;
  }
  /* What all_keys() gives after an update. */
  std::string updated(const Shown &s)
  {
    update(*this, gens);
    UT_CHECK(state(s.block) == State::Ready && text(s, "error").empty());
    return all_keys(*this, s);
  }
};

/* Rows with these keys, 5 m apart. */
std::string keyed_rows(DefMaker &d, const std::vector<const char *> &keys, double y = 0)
{
  std::vector<test::Place> places;
  for (size_t i = 0; i < keys.size(); i++) {
    places.push_back({keys[i], 5.0 * double(i), y});
  }
  return d.add("place.points", {{"points", test::place_list(places, test::product_table())}});
}
/* @p items with other keys: @p text, and after it the key that a row has. @p node gets the id of the node whose input
 * `text` it is. */
std::string add_before_keys(DefMaker &d, const std::string &items, const char *text, int64_t *node = nullptr)
{
  const std::string first = d.add("column.text", {{"rows", items}, {"text", text_value(text)}});
  if (node) {
    *node = std::stoll(first);
  }
  return test::set_column(
      d, items, "key",
      d.add("column.join_text", {{"a", first}, {"b", test::get_column(d, items, "key")}, {"between", text_value("")}}));
}
/* A box on each row, 1 m wide. */
std::string add_boxes(DefMaker &d, const std::string &rows)
{
  return test::add_instances(d, rows, test::add_box_part(d, {1, 1, 1}, 0, {}));
}
std::string copies_on(DefMaker &d, const std::string &items, const std::string &rows)
{
  return test::add_copies(d, test::add_tables(d, {{"boxes", items}}), rows, {}, test::product_table());
}
bool set_text(KeyDoc &w, const Graph &g, int64_t node, const char *text)
{
  return set_value(w, g, "nodes[#" + std::to_string(node) + "].inputs.text", cd::PropValue::ofString(text));
}

void test_which_key()
{
  /* a table with a key of its own, copied, and beside it as it is */
  KeyDoc w([](DefMaker &d) {
    const std::string boxes = add_boxes(d, keyed_rows(d, {"box", "lid"}));
    d.out("assembly", copies_on(d, boxes, keyed_rows(d, {"l1", "l2"}, 5)));
    d.out("coll", boxes);
  });
  const World::Shown all = w.show_output(w.root), copies = w.show_output(w.root, "901"),
                     boxes = w.show_output(w.root, "902");
  UT_CHECK(w.updated(all) == "box/l1 lid/l1 box/l2 lid/l2 box/ lid/");
  UT_CHECK(all_keys(w, copies) == "box/l1 lid/l1 box/l2 lid/l2" && all_keys(w, boxes) == "box/ lid/");
  UT_CHECK(w.gens.counts().runs == 1);
  const World::Shown copy = w.outputs(w.run(dcc::kCopyGeneratedCommand, {{"object", w.any(all.object)}}));
  UT_CHECK(w.updated(copy) == "box/l1 lid/l1 box/l2 lid/l2 box/ lid/");

  /* a copy of a copy has the outer row, also if that has no key */
  KeyDoc twice([](DefMaker &d) {
    const std::string inner = copies_on(d, add_boxes(d, keyed_rows(d, {"box"})), keyed_rows(d, {"l1", "l2"}));
    d.out("assembly", test::add_copies(d, inner, keyed_rows(d, {"yard", ""}, 20), {}, test::product_table()));
  });
  UT_CHECK(twice.updated(twice.show_output(twice.root)) == "box/yard box/yard box/ box/");

  /* empty keys, a column `key` of numbers, and none */
  KeyDoc none([](DefMaker &d) {
    const std::string rows = keyed_rows(d, {"", "b"}), other = keyed_rows(d, {"c"}, 5);
    d.out("assembly", copies_on(d, add_boxes(d, rows), other));
    const std::string numbers = test::set_column(
        d, other, "key", test::add_numbers(d, other, {{"c", 7}}, "key", test::product_table()));
    d.out("assembly", copies_on(d, add_boxes(d, numbers), numbers));
    const std::string without = test::remove_column(d, other, "key");
    d.out("assembly", copies_on(d, add_boxes(d, without), without));
  });
  const World::Shown first = none.show_output(none.root, "901");
  UT_CHECK(none.updated(first) == "/c b/c");
  for (const char *output : {"902", "903"}) {
    const World::Shown s = none.show_output(none.root, output);
    UT_CHECK(none.updated(s) == "/" && !none.data(s.block).shown->row_keys);
  }
}

/* The first output that has a key for a placement counts. */
void test_two_outputs()
{
  KeyDoc w([](DefMaker &d) {
    const std::string boxes = add_boxes(d, keyed_rows(d, {"a"}));
    d.out("coll", add_before_keys(d, boxes, "first "));
    d.out("coll", add_before_keys(d, boxes, "second "));
    d.out("coll", add_boxes(d, keyed_rows(d, {"c"}, 5)));
  });
  /* the box that is in two outputs is drawn once, so the last one is the third body and the second placement */
  const World::Shown all = w.show_output(w.root), second = w.show_output(w.root, "902");
  UT_CHECK(w.updated(all) == "first a/ c/" && all_keys(w, second) == "second a/");

  /* the first one has only an empty key */
  KeyDoc other([](DefMaker &d) {
    const std::string boxes = add_boxes(d, keyed_rows(d, {"a"}));
    d.out("coll", test::remove_column(d, boxes, "key"));
    d.out("coll", boxes);
  });
  UT_CHECK(other.updated(other.show_output(other.root)) == "a/");

  /* the same placement at two places: both have one id, and so one key */
  KeyDoc moved([](DefMaker &d) {
    const std::string boxes = add_boxes(d, keyed_rows(d, {"a"}));
    const std::string up = test::add_numbers(d, boxes, {{"a", 4}}, "key", test::product_table());
    d.out("coll", boxes);
    d.out("coll", add_before_keys(d, d.add("place.offset", {{"items", boxes}, {"heights", up}}), "up "));
  });
  const World::Shown both = moved.show_output(moved.root), up = moved.show_output(moved.root, "902");
  update(moved, moved.gens);
  const MeshPtr mesh = moved.mesh(both.block);
  UT_CHECK(mesh && mesh->placements.size() == 2 && mesh->placements[0].id == mesh->placements[1].id);
  for (const uint32_t face : {0u, mesh ? mesh->faces - 1 : 0u}) {
    /* only by its number, as a key would mean two faces */
    UT_CHECK(moved.text(both, ("faces[" + std::to_string(face) + "].rowKey").c_str()) == "a");
  }
  UT_CHECK(all_keys(moved, up) == "up a/");
}

/* The boxes stand on rows whose key begins with @p text. */
KeyDoc::Make named_rows(const char *text, int64_t &node)
{
  return [=, &node](DefMaker &d) {
    const std::string rows = add_before_keys(d, keyed_rows(d, {"1", "2"}), text, &node);
    d.out("assembly", copies_on(d, test::remove_column(d, add_boxes(d, keyed_rows(d, {"box"})), "key"), rows));
  };
}

/* Only the key of the copies' rows changes: the block stays as it is, and its faces give the new key. */
void test_only_a_key()
{
  int64_t node = 0;
  KeyDoc w(named_rows("p", node));
  const World::Shown s = w.show_output(w.root);
  UT_CHECK(w.updated(s) == "/p1 /p2");
  const MeshPtr mesh = w.mesh(s.block);
  const double version = w.version(s.block);
  const uint64_t bytes = w.lib.byteSize(s.block);
  /* the face that somebody has selected */
  const cd::StableRef face = dcc::generated_face_ref(w.lib, s.block, version, 0);
  const auto of_face = [&] {
    const cd::PrefixScope scope(w.ctx, &face);
    const cd::Result<cd::PropValue> v = cd::getValue(w.ctx, "copyRowKey");
    return ok(v.status()) ? str(v->asString()) : "?";
  };
  const auto says = [&](const char *before, const char *after, const char *key) {
    /* until the update the block shows what it did */
    UT_CHECK(w.state(s.block) == State::Stale && all_keys(w, s) == before);
    const dcc::GeneratedRun run = one_run(w, w.gens);
    UT_CHECK(!run.changed && run.state == State::Ready);
    UT_CHECK(all_keys(w, s) == after && of_face() == key);
    UT_CHECK(w.mesh(s.block) == mesh && w.version(s.block) == version);
  };
  UT_CHECK(of_face() == "p1");
  UT_CHECK(set_text(w, w.root, node, "a longer key "));
  says("/p1 /p2", "/a longer key 1 /a longer key 2", "a longer key 1");
  UT_CHECK(w.lib.byteSize(s.block) == bytes + 2 * strlen("a longer key"));
  UT_CHECK(w.undo());
  says("/a longer key 1 /a longer key 2", "/p1 /p2", "p1");
  UT_CHECK(redo_inside(w, w.root));
  says("/p1 /p2", "/a longer key 1 /a longer key 2", "a longer key 1");
  /* there and back without an update between */
  UT_CHECK(w.undo() && redo_inside(w, w.root));
  update(w, w.gens);
  UT_CHECK(all_keys(w, s) == "/a longer key 1 /a longer key 2" && w.version(s.block) == version);

  /* a key that many rows have is kept once */
  int64_t shared = 0;
  KeyDoc same([&](DefMaker &d) {
    const std::string rows = keyed_rows(d, {"1", "2", "3"});
    const std::string key = d.add("column.text", {{"rows", rows}, {"text", text_value("p")}});
    shared = std::stoll(key);
    d.out("assembly", copies_on(d, add_boxes(d, keyed_rows(d, {"p"})), test::set_column(d, rows, "key", key)));
  });
  const World::Shown three = same.show_output(same.root);
  UT_CHECK(same.updated(three) == "p/p p/p p/p");
  const uint64_t one_text = same.lib.byteSize(three.block);
  UT_CHECK(set_text(same, same.root, shared, "q") && same.updated(three) == "p/q p/q p/q");
  const uint64_t two_texts = same.lib.byteSize(three.block);
  UT_CHECK(set_text(same, same.root, shared, "q and more") && same.updated(three).substr(0, 12) == "p/q and more");
  UT_CHECK(two_texts == one_text + 1 + sizeof(proc::string) && same.lib.byteSize(three.block) == two_texts + 9);

  /* a file has no keys: they are there again after the first update */
  const std::vector<uint8_t> file = w.save();
  World loaded(false);
  UT_CHECK(loaded.load(file));
  dcc::Generators gens(loaded.lib);
  World::Shown there;
  there.id = s.id;
  there.block = loaded.lib.find(s.id);
  UT_CHECK(loaded.member(there, "faces.length").asInt() == 0);
  update(loaded, gens);
  UT_CHECK(all_keys(loaded, there) == "/a longer key 1 /a longer key 2");

  /* the key of a part's own row is in the output, so the block changes with it */
  int64_t own = 0;
  KeyDoc parts([&](DefMaker &d) { d.out("coll", add_before_keys(d, add_boxes(d, keyed_rows(d, {"1"})), "p", &own)); });
  const World::Shown box = parts.show_output(parts.root);
  UT_CHECK(parts.updated(box) == "p1/");
  const double before = parts.version(box.block);
  UT_CHECK(set_text(parts, parts.root, own, "q"));
  UT_CHECK(one_run(parts, parts.gens).changed && all_keys(parts, box) == "q1/" && parts.version(box.block) != before);
  UT_CHECK(parts.undo());
  UT_CHECK(parts.updated(box) == "p1/");
}

/* Two graphs that give equal bodies have one mesh, and each block has the keys of its own graph. */
void test_shared_mesh()
{
  int64_t node = 0;
  KeyDoc w(named_rows("p", node));
  const Graph other = w.graph(named_rows("q", node)), none = w.graph([](DefMaker &d) {
    const std::string rows = add_before_keys(d, keyed_rows(d, {"1", "2"}), "r");
    const std::string empty = d.add("column.text", {{"rows", rows}, {"text", text_value("")}});
    d.out("assembly", copies_on(d, test::remove_column(d, add_boxes(d, keyed_rows(d, {"box"})), "key"),
                                test::set_column(d, rows, "key", empty)));
  });
  const World::Shown a = w.show_output(w.root), b = w.show_output(other), c = w.show_output(none);
  update(w, w.gens);
  UT_CHECK(all_keys(w, a) == "/p1 /p2" && all_keys(w, b) == "/q1 /q2" && w.mesh(a.block) == w.mesh(b.block));
  UT_CHECK(all_keys(w, c) == "/ /");

  /* a block that gets the other graph */
  const double version = w.version(a.block);
  UT_CHECK(w.set_graph(a, other));
  UT_CHECK(!one_run(w, w.gens).changed && all_keys(w, a) == "/q1 /q2" && w.version(a.block) == version);
  UT_CHECK(w.undo());
  UT_CHECK(w.updated(a) == "/p1 /p2" && all_keys(w, b) == "/q1 /q2" && w.mesh(a.block) == w.mesh(b.block));
}

/* ---- Wires ---- */

/* The power line, with a key in every row. A wire has no face, and so none of the members. */
void test_wires(bool listed)
{
  Recipe r = power_line_recipe();
  RecipeDef &site = r.def("site");
  Steps s{site};
  s.last = 5000;
  for (NamedArg &result : site.results) {
    result.arg = with_text(s, result.arg, "key", lit(("row " + result.name).c_str()));
  }
  World w(r);
  dcc::Generators gens(w.lib);
  gens.set_list_bodies(listed);
  const World::Shown all = w.show("Line", w.root);
  update(w, gens);
  const MeshPtr mesh = w.mesh(all.block);
  UT_CHECK(mesh && mesh->wires > 0 && mesh->faces > 0);
  if (!mesh) {
    return;
  }
  int wires = 0;
  std::set<PersistentId> with_faces;
  std::set<std::string> seen;
  for (int i = 0; i < int(mesh->placements.size()); i++) {
    const std::string keys = keys_of(w, all, *mesh, i);
    if (keys == "wire") {
      wires++;
      continue;
    }
    UT_CHECK(keys.substr(0, 4) == "row " && keys.back() == '/');
    with_faces.insert(mesh->placements[i].id);
    seen.insert(keys);
  }
  UT_CHECK(wires > 0 && seen.size() > 1);
  UT_CHECK(w.data(all.block).shown->row_keys && w.data(all.block).shown->row_keys->size() == with_faces.size());
  /* the number of a wire in a picture leads to no face */
  for (uint32_t i = 0; i < mesh->wires; i++) {
    const cd::StableRef face = dcc::generated_face_ref(w.lib, all.block, w.version(all.block), float(mesh->faces + i));
    UT_CHECK(face == cd::StableRef());
  }
}

/* ---- The fenced site ---- */

/* The key of the row that is nearest to a point. */
template <typename Row> std::string nearest(const std::vector<Row> &rows, const test::Vec &at)
{
  const Row *best = &rows[0];
  for (const Row &row : rows) {
    best = std::hypot(row.x - at[0], row.y - at[1]) < std::hypot(best->x - at[0], best->y - at[1]) ? &row : best;
  }
  return best->key;
}

/* What each part of the site has to say, by the id of its placement. This comes from the tables of the plan and from
 * where the parts stand, and not from the keys that a run gives. */
struct SiteKeys {
  std::map<PersistentId, std::string> all;
  int parts_with_key = 0;

  SiteKeys()
  {
    const SitePlan plan;
    test::SiteBench plain;
    plain.use_plan(plan);
    plain.run_ok();
    const test::SiteScene scene(plain);
    add(scene.ground.piece(), "/");
    for (const test::Piece &p : scene.parts) {
      const auto in = [&](std::initializer_list<const char *> tables) {
        return std::any_of(tables.begin(), tables.end(), [&](const char *name) { return p.table == name; });
      };
      std::string keys = "/";
      if (in({"buildings", "gate posts", "gate leaves"})) {
        keys = p.key + "/";
      }
      else if (in({"poles", "arms"})) {
        keys = "/" + nearest(plan.lamps, p.at);
      }
      else if (in({"masts", "pan units", "cameras"})) {
        keys = "/" + nearest(plan.masts, p.at);
      }
      else {
        UT_CHECK(in({"fence", "fence posts", "drive"}));
      }
      add(p, keys);
    }
    for (const auto *pieces : {&scene.trees, &scene.shrubs}) {
      for (const test::Piece &p : *pieces) {
        add(p, "/");
      }
    }
    /* 3 buildings, 2 posts and 2 leaves of the gate, 6 lamps of 2 parts, and 4 masts of 3 */
    UT_CHECK(parts_with_key == 3 + 2 + 2 + 6 * 2 + 4 * 3);
  }

private:
  void add(const test::Piece &p, const std::string &keys)
  {
    UT_CHECK(all.emplace(p.id, keys).second);
    parts_with_key += keys != "/";
  }
};

/* How many placements the block shows, of which each has to say what @p want has for it. */
int check_site(World &w, const World::Shown &s, const std::map<PersistentId, std::string> &want)
{
  const MeshPtr mesh = w.mesh(s.block);
  int wrong = 0;
  for (int i = 0; mesh && i < int(mesh->placements.size()); i++) {
    const std::string got = keys_of(w, s, *mesh, i);
    const auto found = want.find(mesh->placements[i].id);
    if ((found == want.end() || got != found->second) && wrong++ < 5) {
      fprintf(stderr, "a part says %s, wanted %s\n", got.c_str(),
              found == want.end() ? "no such part" : found->second.c_str());
    }
  }
  UT_CHECK(wrong == 0);
  return mesh ? int(mesh->placements.size()) : 0;
}

/* The lamps stand on rows whose key has @p text before it. The nodes come between place.offset and assembly.place. */
constexpr int64_t kLampText = 701;
void rename_lamps(SiteDoc &w, const char *text)
{
  constexpr int64_t kRows = 113, kCopies = 114;
  cd::GraphDef &g = *w.compound.def;
  const auto node = [&](int64_t id, const char *op) {
    cd::NodeState s = node_state(id, (std::string(dcc::kProcPrefix) + op).c_str());
    s.typeVersion = w.table.op(w.table.find_op(op))->version;
    UT_CHECK(ok(g.insertNode(s)));
  };
  const auto link = [&](int64_t from, const char *out, int64_t to, const char *in) {
    UT_CHECK(ok(g.link({cd::NodeId{from}, out}, {cd::NodeId{to}, in}).status()));
  };
  node(kLampText, "column.text");
  node(702, "attr.get");
  node(703, "column.join_text");
  node(704, "attr.set");
  for (const int64_t id : {702, 704}) {
    UT_CHECK(ok(g.setParam(cd::NodeId{id}, "name", cd::PropValue::ofString("key"))));
  }
  UT_CHECK(ok(g.setLiteral(cd::NodeId{kLampText}, "text", cd::PropValue::ofString(text))));
  link(kRows, "items", kLampText, "rows");
  link(kRows, "items", 702, "items");
  link(kLampText, "values", 703, "a");
  link(702, "values", 703, "b");
  link(kRows, "items", 704, "items");
  link(703, "values", 704, "values");
  link(704, "items", kCopies, "frames");
}

/* With @p listed, repeated bodies are drawn as copies. */
void test_site(bool listed)
{
  SiteKeys keys;
  SiteDoc w;
  w.show_all();
  const World::Shown all = w.show("all", w.root);
  dcc::Generators gens(w.lib);
  gens.set_list_bodies(listed);
  const auto check = [&](std::initializer_list<int> failed = {}) {
    int parts = 0;
    for (int i = 0; i < int(w.shown.size()); i++) {
      const bool fails = std::find(failed.begin(), failed.end(), i) != failed.end();
      UT_CHECK((w.state(w.shown[i].block) == State::Failed) == fails);
      const int shown = check_site(w, w.shown[i], keys.all);
      UT_CHECK((shown == 0) == fails);
      parts += shown;
    }
    UT_CHECK((failed.size() == 0) == (parts == int(keys.all.size())));
    UT_CHECK(check_site(w, all, keys.all) == (failed.size() == 0 ? parts : 0));
  };
  update(w, gens);
  check();
  UT_CHECK((w.mesh(all.block)->copies.size() > 0) == listed);
  UT_CHECK(w.data(all.block).shown->row_keys->size() == size_t(keys.parts_with_key));

  UT_CHECK(w.set_gate(-35));
  update(w, gens);
  check();
  /* an error in the masts */
  UT_CHECK(w.set_row(kPan, "numbers", 2, "number", 200));
  update(w, gens);
  check({kMastCopies});
  UT_CHECK(w.undo());
  update(w, gens);
  check();

  /* only the keys of the lamps change */
  const std::map<PersistentId, std::string> before = keys.all;
  const auto lamps_say = [&](const char *text) {
    keys.all = before;
    for (auto &[id, said] : keys.all) {
      said = said.substr(0, 2) == "/l" ? std::string("/") + text + said.substr(1) : said;
    }
  };
  rename_lamps(w, "p");
  for (const char *text : {"p", "q"}) {
    const std::string path = "nodes[#" + std::to_string(kLampText) + "].inputs.text";
    UT_CHECK(*text == 'p' || set_value(w, w.compound, path, cd::PropValue::ofString(text)));
    for (const dcc::GeneratedRun &run : update(w, gens)) {
      UT_CHECK(!run.changed && run.state == State::Ready);
    }
    lamps_say(text);
    check();
  }
  UT_CHECK(w.undo());
  update(w, gens);
  lamps_say("p");
  check();

  World loaded(false, load_counting);
  UT_CHECK(loaded.load(w.save()));
  dcc::Generators other(loaded.lib);
  other.set_list_bodies(listed);
  update(loaded, other);
  World::Shown there;
  there.id = all.id;
  there.block = loaded.lib.find(all.id);
  UT_CHECK(check_site(loaded, there, keys.all) == int(keys.all.size()));
}

} // namespace

int main()
{
  test_which_key();
  test_two_outputs();
  test_only_a_key();
  test_shared_mesh();
  test_wires(false);
  test_wires(true);
  test_site(false);
  test_site(true);
  return ut_test_end();
}
