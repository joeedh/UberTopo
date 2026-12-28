/* assembly.place in a document (docs/plans/2026-12-28-small-site.md, stage 4): the list `poses` is edited, undone,
 * redone, saved, loaded and shown, and a click on a part of a posed copy leads to the part and to its copy. */

#include "proc_generated_picks.h"
#include "proc_graph_from_text.h"
#include "proc_list_edits.h"

#include "../support/proc_barriers_proof.h"
#include "../support/proc_gate.h"
#include "../support/proc_poses.h"

namespace {

using test::text_value;

constexpr int kMasts = 12;
/* The tables of the assembly. */
constexpr int kLenses = 0, kCameras = 1, kPoles = 2;

double pan_of(int mast)
{
  return 30.0 * mast - 170;
}
std::string key_of(int mast)
{
  return "m" + std::to_string(mast);
}
/* The middle of the front of the lens, for a mast whose camera has the pan @p degrees, and a point @p by from there in
 * the direction in which it looks. */
double3 front(int mast, double degrees, double by = 0)
{
  const double a = degrees * 3.14159265358979323846 / 180, length = 1.2 + by;
  return double3(5.0 * mast + 0.1 + length * std::cos(a), 0.25 * mast + 0.1 + length * std::sin(a), 3.25);
}

struct Nodes {
  int64_t place = 0, add = 0;
};
/* A pole with a camera that pans, and a round lens that was only placed on the camera, 12 times. */
Nodes add_graph(test::DefMaker &d)
{
  const proc::OpTable &t = test::product_table();
  const auto node_of = [](const std::string &output) { return int64_t(std::stoll(output)); };
  const std::string one = d.add("place.points", {{"points", test::place_list({{"o"}}, t)}});
  const std::string pole = test::add_box_part(d, {0.2, 0.2, 3}, 0, {{"head", "", {0.1, 0.1, 3}}});
  const std::string camera = test::add_box_part(
      d, {1, 0.5, 0.5}, 0,
      {{"base", "", {0, 0.25, 0}, {1, 0, 0}, {0, 0, -1}}, {"lens", "", {1, 0.25, 0.25}, {0, 1, 0}, {1, 0, 0}}});
  const proc::TypeId corner = t.find_type("section_corner");
  proc::ListBuilder corners(t.type(corner)->list);
  const struct {
    const char *key;
    double x, y;
  } line[] = {{"foot", 0, 0}, {"edge", 0.1, 0}, {"top", 0.1, 0.2}, {"end", 0, 0.2}};
  for (const auto &c : line) {
    const proc::Value v[4] = {text_value(c.key), test::number(c.x), test::number(c.y), text_value(c.key)};
    corners.append(v);
  }
  const std::string side = d.add(
      "section.make", {{"corners", proc::list_value(corner, corners.finish())}, {"closed", test::flag_value(false)}});
  const std::string round = d.add("revolve", {{"section", side}, {"segments", test::whole(40)}});
  proc::Value solid;
  solid.i = 1;
  const std::string lens =
      d.add("proto.make.body", {{"content", d.add("body.finish", {{"shape", round}, {"inside", solid}})}});

  const std::string poles = test::add_instances(d, one, pole);
  const std::string cameras = test::add_joint(d, test::add_instances(d, test::add_connectors(d, poles, "head"), camera),
                                              poles, "base", 0, {{"name", text_value("pan")}});
  const std::string lenses = test::add_instances(d, test::add_connectors(d, cameras, "lens"), lens);
  const std::string parts = test::add_tables(d, {{"lenses", lenses}, {"cameras", cameras}, {"poles", poles}});

  std::vector<std::string> keys;
  std::vector<test::Place> places;
  test::TextNumbers pan;
  for (int i = 0; i < kMasts; i++) {
    keys.push_back(key_of(i));
    pan.push_back({key_of(i), pan_of(i)});
  }
  for (int i = 0; i < kMasts; i++) {
    places.push_back({keys[size_t(i)].c_str(), 5.0 * i, 0.25 * i});
  }
  std::string frames = d.add("place.points", {{"points", test::place_list(places, t)}});
  frames = test::set_column(d, frames, "pan", test::add_numbers(d, frames, pan, "key", t));
  const std::string placed = test::add_copies(d, parts, frames, {{"pan"}}, t);
  Nodes n;
  n.place = node_of(placed);
  /* not linked yet */
  n.add = node_of(
      d.add("pose.add", {{"joint", text_value("pan")}, {"times", test::number(0.5)}, {"plus", test::number(3)}}));
  d.out("assembly", placed);
  d.out("coll", frames);
  return n;
}

/* What a graph gives, without a block that shows it. */
struct Ran {
  proc::Cache cache;
  proc::RunResult r;
  std::string error;

  const proc::Collection &table(int at) const
  {
    return static_cast<const proc::AssemblyTables &>(*r.outputs[0].object()).items(at);
  }
  const proc::Collection &frames() const { return static_cast<const proc::Collection &>(*r.outputs[1].object()); }
};

struct Masts : World {
  Nodes nodes;
  std::string graph, values;
  KeptBridge bridge;

  Masts() : World(false), bridge(*this)
  {
    test::PlaceBench plain;
    plain.table = &test::product_table();
    test::DefMaker d(*plain.table, "d1");
    nodes = add_graph(d);
    test::use_defs(plain, {&d});
    /* the outputs have the ids 901 and 902, which the document needs for a node */
    std::string text = str(proc::write_graph(plain.program, *plain.table, plain.layout).text);
    for (const char *line : {"\n  out 90", "\n  result 90"}) {
      for (size_t at = text.find(line); at != std::string::npos; at = text.find(line, at + 1)) {
        text[text.find('9', at)] = '7';
      }
    }
    graph = text;
    const proc::Hash128 hash = proc::hash_graph_text(text);
    values = str(proc::write_values(plain.program, *plain.table, plain.layout, plain.values, hash));
    scene = *cd::newScene(lib, "Scene");
    ctx.setScene(scene);
    const TextGraphs graphs = graphs_from_text(*this, text);
    root = graphs.root();
    set_values(*this, graphs, values, hash, cd::BlockId());
    history.clear();
  }
  std::string path(const char *rest) const { return "nodes[#" + std::to_string(nodes.place) + "].params.poses" + rest; }
  bool link_before(int64_t from)
  {
    const int64_t to = nodes.place;
    return edit(root, "Link", [=](cd::GraphEdit &g) {
      return g.link({cd::NodeId{from}, "items"}, {cd::NodeId{to}, "before"}).status();
    });
  }
};

/* Runs the graph @p h of a document. The bridge has to give what a new one gives. */
Ran run_graph(const Doc &d, KeptBridge &bridge, cd::BlockHandle h)
{
  Ran out;
  UT_CHECK(bridge.translate(h));
  if (!bridge.good) {
    out.error = str(bridge.b.error().describe());
    return out;
  }
  const dcc::ProcGraph &g = bridge.b.graph();
  if (!proc::run(g.program, d.table, g.layout, g.values, proc::State(), out.cache, proc::RunOptions(), out.r)) {
    out.error = str(out.r.error.describe());
  }
  return out;
}
/* The pans of the first three cameras, or the error. */
std::string pans(const Doc &d, KeptBridge &bridge, cd::BlockHandle h)
{
  const Ran ran = run_graph(d, bridge, h);
  std::string out = ran.error;
  for (int i = 0; ran.error.empty() && i < 3; i++) {
    proc::string number;
    proc::append_float(number, ran.table(kCameras).find("mate_value")->number(i));
    out += (i ? " " : "") + str(number);
  }
  return out;
}
std::string pans(Masts &w)
{
  return pans(w, w.bridge, w.root.h);
}
bool has(const std::string &text, const char *part)
{
  if (text.find(part) == std::string::npos) {
    fprintf(stderr, "  got:    %s\n  wanted: %s\n", text.c_str(), part);
    return false;
  }
  return true;
}

void test_list()
{
  Masts w;
  UT_CHECK(test::is_text(pans(w), "-170 -140 -110"));
  UT_CHECK(str(w.bridge.b.graph().graph.text) == w.graph && str(w.bridge.b.graph().run) == w.values);
  /* a field that is a value of the run: the graph's text stays */
  UT_CHECK(set_value(w, w.root, w.path("[0].times"), number(-0.5)));
  UT_CHECK(test::is_text(pans(w), "85 70 55") && str(w.bridge.b.graph().graph.text) == w.graph);
  UT_CHECK(set_value(w, w.root, w.path("[0].plus"), number(10)));
  UT_CHECK(test::is_text(pans(w), "95 80 65") && str(w.bridge.b.graph().graph.text) == w.graph);
  UT_CHECK(w.undo() && test::is_text(pans(w), "85 70 55"));
  UT_CHECK(w.undo() && test::is_text(pans(w), "-170 -140 -110"));
  UT_CHECK(redo_inside(w, w.root) && redo_inside(w, w.root) && test::is_text(pans(w), "95 80 65"));

  const std::vector<uint8_t> file = w.save();
  World loaded(false);
  UT_CHECK(loaded.load(file) && loaded.save() == file);
  KeptBridge other(loaded);
  UT_CHECK(test::is_text(pans(loaded, other, loaded.lib.find(w.root.id)), "95 80 65"));
  UT_CHECK(w.undo() && w.undo());

  /* what an edit can do wrong, and the message in the document */
  UT_CHECK(set_value(w, w.root, w.path("[0].times"), number(3)));
  UT_CHECK(
      has(pans(w), "in the copy \"m0\" the joint \"pan\" has the value -510, but -180 to 180 degrees are allowed"));
  UT_CHECK(w.undo() && set_value(w, w.root, w.path("[0].joint"), cd::PropValue::ofString("pam")));
  UT_CHECK(has(pans(w), "the assembly has no joint \"pam\"; it has \"pan\""));
  UT_CHECK(set_value(w, w.root, w.path("[0].column"), cd::PropValue::ofString("pan")));
  UT_CHECK(has(pans(w), "the assembly has no joint \"pam\""));
  UT_CHECK(w.undo() && w.undo() && set_value(w, w.root, w.path("[0].column"), cd::PropValue::ofString("tilt")));
  UT_CHECK(has(pans(w), "frames has no column \"tilt\""));
  UT_CHECK(w.undo());

  /* entries come and go */
  UT_CHECK(edit_list(w, w.root, w.path(""), "core.list.insert", {{"index", cd::PropValue::ofInt(1)}}));
  UT_CHECK(has(pans(w), "entry 1 of the poses has no name of a joint"));
  UT_CHECK(set_value(w, w.root, w.path("[1].joint"), cd::PropValue::ofString("pan")));
  UT_CHECK(has(pans(w), "entries 0 and 1 have the key \"pan\""));
  UT_CHECK(edit_list(w, w.root, w.path(""), "core.list.remove", {{"index", cd::PropValue::ofInt(1)}}));
  UT_CHECK(test::is_text(pans(w), "-170 -140 -110"));
  UT_CHECK(edit_list(w, w.root, w.path(""), "core.list.remove", {{"index", cd::PropValue::ofInt(0)}}));
  UT_CHECK(test::is_text(pans(w), "0 0 0"));
  /* the entry of pose.add instead: half the number, and 3 degrees more */
  UT_CHECK(w.link_before(w.nodes.add) && test::is_text(pans(w), "-82 -67 -52"));
  UT_CHECK(w.undo() && w.undo() && test::is_text(pans(w), "-170 -140 -110"));
  UT_CHECK(w.link_before(w.nodes.add) && has(pans(w), "entries 0 and 1 have the key \"pan\""));
}

/* Looks from outside at the lens of every mast, and from above at the camera. The face that is hit has the id of a
 * part, whose `copy_of` has to lead to the row of that mast. @p degrees: by mast. */
void click(Masts &w, const World::Shown &s, const std::vector<double> &degrees)
{
  const Ran ran = run_graph(w, w.bridge, w.root.h);
  UT_CHECK(ran.error.empty());
  if (!ran.error.empty()) {
    return;
  }
  const proc::Cells &keys = *ran.frames().find("key");
  for (int mast = 0; mast < kMasts; mast++) {
    const double pan = degrees[size_t(mast)];
    for (const int table : {kLenses, kCameras, kPoles}) {
      const double3 lens = front(mast, pan), low(5.0 * mast + 0.1, 0.25 * mast + 0.1, 1.5);
      const double3 at = table == kLenses  ? lens :
                         table == kCameras ? along(front(mast, pan, -0.7), 0.25, double3(0, 0, 1)) :
                                             low;
      const double3 out = minus(front(mast, pan, 1), lens);
      const double3 eye = table == kLenses  ? along(lens, 1.5, out) :
                          table == kCameras ? along(along(at, 2, double3(0, 0, 1)), 0.1, out) :
                                              along(low, 1.5, double3(0.5, -0.9, 0));
      const cd::ViewMath view = view_from(eye, at);
      const Hits hits = pick(w, view, 400, 300);
      UT_CHECK(hits.size() == 1 && hits[0].object == s.object);
      if (hits.size() != 1) {
        continue;
      }
      const cd::StableRef ref = dcc::generated_hit_ref(w.lib, s.block, w.version(s.block), hits[0]);
      const std::string part = ref.isNull() ? "" : str(ref.key[1].text).substr(0, 32);
      int found = -1, tables = 0;
      for (int t = 0; t < 3; t++) {
        for (int row = 0; row < ran.table(t).size(); row++) {
          proc::string id;
          proc::append_hash(id, (*ran.table(t).ids())[row]);
          if (str(id) == part) {
            tables++;
            found = t == table ? row : -1;
          }
        }
      }
      UT_CHECK(tables == 1 && found >= 0);
      if (found >= 0) {
        const proc::PersistentId copy = (*ran.table(table).find("copy_of")->refs())[found];
        UT_CHECK(copy == (*ran.frames().ids())[mast] && keys.text(mast) == key_of(mast));
      }
    }
  }
}

/* With @p listed, a renderer gets the lenses as 12 copies of one mesh. */
void test_shown(bool listed)
{
  Masts w;
  const World::Shown s = w.show("Masts", w.root);
  dcc::Generators gens(w.lib);
  gens.set_list_bodies(listed);
  UT_CHECK(one_run(w, gens).state == State::Ready);
  UT_CHECK(w.mesh(s.block) && w.mesh(s.block)->placements.size() == 3 * kMasts);
  std::vector<double> degrees;
  for (int i = 0; i < kMasts; i++) {
    degrees.push_back(pan_of(i));
  }
  click(w, s, degrees);
  if (!listed) {
    check("masts", w, s, 1500, 5);
  }
  UT_CHECK(Drawn(w, s).wires.size() == size_t(listed ? kMasts : 0));

  UT_CHECK(set_value(w, w.root, w.path("[0].times"), number(-0.5)));
  const dcc::GeneratedRun next = one_run(w, gens);
  /* only assembly.place: no body, prototype or joint again */
  UT_CHECK(next.state == State::Ready && next.changed && next.op_runs == 1);
  for (double &x : degrees) {
    x *= -0.5;
  }
  click(w, s, degrees);
  UT_CHECK(w.undo() && one_run(w, gens).op_runs == 0);
}

} // namespace

int main()
{
  test_list();
  test_shown(false);
  test_shown(true);
  return ut_test_end();
}
