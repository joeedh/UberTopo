/* What docs/plans/2026-12-24-simple-building/proof.md promises, P1 to P8, on the graphs of data/proc/building.* and
 * data/proc/house.*, without coredcc. test_dcc_proc_building makes the same graphs in documents.
 *
 *   test_proc_building_proof                all tests
 *   test_proc_building_proof --dump FOLDER  writes the finished buildings as JSON, for pictures
 *   test_proc_building_proof --times        measures; nothing is compared with a limit
 *   test_proc_building_proof --hashes       prints the hashes of the bodies */

#include "support/proc_building_proof.h"
#include "support/proc_prototypes.h"
#include "support/proc_sizes.h"

#include "ubertopo/csg/evaluate.h"
#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/freeze.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/topo/validate.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Kind = ValueSlot::Kind;

/* The bodies of the two files. Every compiler has to give these bits. */
constexpr const char *kBuildingBody = "34f5529d8065249de36fa76244e59c15";
constexpr const char *kHouseBody = "5a3baf197cf0e1323b55444c1cde90ae";

/* `building` or `house` with the values of its file. */
struct Proof : Bench {
  std::string name;

  explicit Proof(const std::string &graph, const OpTable &ops = product_table()) : name(graph)
  {
    table = &ops;
    options.tier = RunTier::Strict;
    const std::string text = read_file(name + ".graph.txt");
    use(text);
    Error error;
    if (!read_values(read_file(name + ".values.txt"), program, *table, layout, hash_graph_text(text), Limits(), values,
                     error))
    {
      fprintf(stderr, "%s\n", error.describe().c_str());
      UT_CHECK(false);
      exit(1);
    }
  }
  /* Another value for an input of the group. */
  Proof &give(int input, Value v)
  {
    set("d2", kGroupNode, std::move(v), Kind::Input, input);
    return *this;
  }
  BodyFaces faces()
  {
    run_ok();
    return faces_of(r);
  }
};
Proof building(int storeys = 3)
{
  Proof f("building");
  f.give(kStoreys, whole(storeys));
  return f;
}
Proof house(int detail, int kind = 0)
{
  Proof f("house");
  f.give(kHouseDetail, whole(detail)).give(kRoofKind, whole(kind));
  return f;
}

bool is_opening(const BodyFace &face)
{
  return face.name == "window" || face.name == "tall_window" || face.name == "door";
}

/* P1: the texts run without coredcc and give the bodies of the documents. test_dcc_proc_building has the other half. */
void test_p1()
{
  for (const auto &[name, body] : {std::pair("building", kBuildingBody), std::pair("house", kHouseBody)}) {
    Proof f(name);
    const std::string graph = read_file(f.name + ".graph.txt");
    UT_CHECK(view(write_graph(f.program, *f.table, f.layout).text) == graph);
    UT_CHECK(view(write_values(f.program, *f.table, f.layout, f.values, hash_graph_text(graph))) ==
             read_file(f.name + ".values.txt"));
    f.run_ok();
    UT_CHECK(is_text(proof_hashes(f.r), read_file(f.name + ".expected.txt").c_str()));
    UT_CHECK(is_text(hash_text(body_datum(f.r).content_hash()), body));
    UT_CHECK(f.r.outputs[kBent].value().i == 0);
    f.run_ok();
    UT_CHECK(f.r.stats.op_runs == 0);
  }
  UT_CHECK(is_text(classes_text(building().faces()),
                   "1 door 3 floor 6 parapet 156 reveal 1 roof 10 tall_window 18 wall 28 window"));
}

/* P2: one more storey changes no id, face or random choice of the storeys below. */
void test_p2()
{
  for (const int storeys : {1, 3, 7}) {
    const BodyFaces less = building(storeys).faces(), more = building(storeys + 1).faces();
    int kept = 0, others = 0;
    for (const auto &[id, face] : less) {
      if (face.name == "roof" || face.name == "parapet") {
        others++;
        continue;
      }
      const auto found = more.find(id);
      UT_CHECK(found != more.end() && found->second.same(face));
      kept++;
    }
    UT_CHECK(others == 7 && kept == int(less.size()) - 7);
    /* and nothing else is there in these storeys */
    const int64_t top = shape::to_steps(kGround + kOther * (storeys - 1));
    int below = 0;
    for (const auto &[id, face] : more) {
      below += face.high() <= top && face.low() < top;
    }
    int floors_and_walls = 0;
    for (const auto &[id, face] : less) {
      floors_and_walls += face.name != "roof" && face.name != "parapet";
    }
    UT_CHECK(below == floors_and_walls);
  }
}

/* P3: another window spacing changes no id of a wall, floor or space. */
void test_p3()
{
  Proof f = building();
  const BodyFaces before = f.faces();
  size_t windows = 0;
  for (const double spacing : {1.9, 4.0}) {
    const BodyFaces after = f.give(kWindowSpacing, number(spacing)).faces();
    UT_CHECK(after.size() != before.size() && after.size() != windows);
    windows = after.size();
    int kept = 0;
    for (const auto &[id, face] : before) {
      if (is_opening(face) || face.name == "reveal") {
        continue;
      }
      const auto found = after.find(id);
      UT_CHECK(found != after.end() && found->second.name == face.name && found->second.loops[0] == face.loops[0]);
      UT_CHECK(found->second.same_spaces(face));
      kept++;
    }
    UT_CHECK(kept == 3 + 1 + 18 + 6);
    /* the door isn't one of the windows */
    for (const auto &[id, face] : before) {
      UT_CHECK(face.name != "door" || (after.count(id) && after.at(id).same(face)));
    }
  }
}

/* Whether every face of @p from with one of the classes is in @p to, with the same outer loop, material and spaces. */
int kept_faces(const BodyFaces &from, const BodyFaces &to, const char *classes)
{
  int kept = 0;
  for (const auto &[id, face] : from) {
    if (std::string(classes).find(face.name) == std::string::npos) {
      continue;
    }
    const auto found = to.find(id);
    UT_CHECK(found != to.end());
    if (found != to.end()) {
      BodyFace whole_wall = found->second;
      whole_wall.loops.resize(1);
      UT_CHECK(whole_wall.same(face));
      kept++;
    }
  }
  return kept;
}

/* P4: a wall has the same id at every level of detail. */
void test_p4()
{
  const BodyFaces block = building().give(kDetail, whole(0)).faces(), openings = building().faces();
  UT_CHECK(is_text(classes_text(block), "3 floor 6 parapet 1 roof 18 wall"));
  UT_CHECK(kept_faces(block, openings, "floor parapet roof wall") == int(block.size()));

  for (int kind = 0; kind < 3; kind++) {
    const BodyFaces plain = house(0, kind).faces(), roof = house(1, kind).faces(), all = house(2, kind).faces();
    UT_CHECK(is_text(classes_text(plain), "2 floor 1 roof 8 wall"));
    constexpr const char *kRoofs[] = {"3 floor 2 gable 2 roof 8 wall", "3 floor 4 roof 8 wall",
                                      "3 floor 3 gable 1 roof 8 wall"};
    UT_CHECK(is_text(classes_text(roof), kRoofs[kind]));
    UT_CHECK(kept_faces(plain, roof, "floor wall") == 10 && kept_faces(plain, all, "floor wall") == 10);
    UT_CHECK(kept_faces(roof, all, "floor gable roof wall") == int(roof.size()) && all.size() > roof.size());
  }
}

/* P5: each storey is one region and is empty. With an open window its region is the outside. */
void test_p5()
{
  for (const int storeys : {1, 3}) {
    for (int open = -1; open < storeys; open++) {
      Proof f = building(storeys);
      const BodyFaces faces = f.give(kOpenStorey, whole(open)).faces();
      const auto &k = body_of(f.r).k;
      const int rooms = storeys - (open >= 0);
      UT_CHECK(int(k.regions.live_count()) == rooms + 1);
      k.regions.for_each_live(
          [&](uint32_t r) { UT_CHECK(topo::occupancy(k, topo::RegionRef(r)) == topo::Occupancy::Empty); });
      const PersistentId outside = ident::unbounded_region_id();
      std::set<PersistentId> seen;
      for (int storey = 0; storey < storeys; storey++) {
        const int64_t low = shape::to_steps(storey == 0 ? 0 : kGround + kOther * (storey - 1));
        std::set<PersistentId> inside;
        for (const auto &[id, face] : faces) {
          if (face.name == "wall" && face.low() == low) {
            UT_CHECK(face.region[0] == outside);
            inside.insert(face.region[1]);
          }
        }
        UT_CHECK(inside.size() == 1 && (*inside.begin() == outside) == (storey == open));
        seen.insert(*inside.begin());
      }
      UT_CHECK(int(seen.size()) == storeys);
    }
  }
}

/* P6: each opening is a real hole with a pane of its own. */
void test_p6()
{
  for (const int open : {-1, 1}) {
    Proof f = building();
    const BodyFaces faces = f.give(kOpenStorey, whole(open)).faces();
    std::vector<const BodyFace *> panes, reveals;
    for (const auto &[id, face] : faces) {
      if (is_opening(face)) {
        panes.push_back(&face);
      }
      else if (face.name == "reveal") {
        reveals.push_back(&face);
      }
    }
    int holes = 0, without = 0;
    std::set<const BodyFace *> used_panes, used_reveals;
    for (const auto &[id, face] : faces) {
      UT_CHECK(face.loops.size() == 1 || face.name == "wall");
      for (size_t l = 1; l < face.loops.size(); l++) {
        holes++;
        std::vector<Point3> hole = face.loops[l];
        std::sort(hole.begin(), hole.end());
        UT_CHECK(hole.size() == 4);
        /* 4 reveals, each with one side of the hole */
        int around = 0;
        for (const BodyFace *reveal : reveals) {
          int common = 0;
          for (const Point3 &p : reveal->loops[0]) {
            common += std::binary_search(hole.begin(), hole.end(), p);
          }
          if (common > 0) {
            UT_CHECK(common == 2 && used_reveals.insert(reveal).second);
            around++;
          }
        }
        UT_CHECK(around == 4);
        /* one pane, with the size of the hole and 15 cm behind it */
        int behind = 0;
        for (const BodyFace *pane : panes) {
          std::vector<Point3> p = pane->loops[0];
          std::sort(p.begin(), p.end());
          const int64_t dx = p[0][0] - hole[0][0], dy = p[0][1] - hole[0][1];
          bool same = p.size() == 4 && std::llabs(dx) + std::llabs(dy) == shape::to_steps(0.15);
          for (size_t i = 0; same && i < 4; i++) {
            same = p[i][0] - hole[i][0] == dx && p[i][1] - hole[i][1] == dy && p[i][2] == hole[i][2];
          }
          if (same) {
            UT_CHECK(used_panes.insert(pane).second);
            behind++;
          }
        }
        UT_CHECK(behind <= 1);
        without += behind == 0;
      }
    }
    UT_CHECK(used_panes.size() == panes.size() && used_reveals.size() == reveals.size());
    UT_CHECK(holes == 39 && without == (open < 0 ? 0 : 14));
  }
}

/* ---- P7 ---- */

std::string part(const std::string &text, const std::string &from, const std::string &to)
{
  const size_t a = text.find(from), b = text.find(to, a);
  UT_CHECK(a != std::string::npos && b != std::string::npos);
  return text.substr(a, b - a);
}

/* The building twice in the root, with one set of values: as it is, and inside the group d2. */
Bench two_depths(int64_t seed)
{
  const Proof file("building");
  const std::string text = read_file("building.graph.txt");
  const std::string head = part(text, "ubertopo-proc 1", "def d1 "), group = part(text, "def d1 ", "def d2 root\n");
  const std::string root = part(text, "def d2 root\n", "end\n");
  const std::string corners = part(root, "  node 51 ", "  node 101 "), node = part(root, "  node 101 ", "  result 1 ");
  std::string wrapped = "def d2 group\n" + part(group, "  in 1 ", "  node ") + "  node 101 group d1\n";
  for (int i = 1; i <= kDetail; i++) {
    wrapped += "    " + std::to_string(i) + " = in " + std::to_string(i) + "\n";
  }
  wrapped += "  result 31 = 101 31\n  result 32 = 101 32\n";
  const std::string inputs = node.substr(node.find('\n') + 1);
  Bench b;
  b.table = &product_table();
  b.options.tier = RunTier::Strict;
  b.use(head + group + wrapped + "def d3 root\n  out 1 coll \"items\"\n  out 2 coll \"inner\"\n" + corners + node +
        "  node 102 group d2\n" + inputs + "  result 1 = 101 31\n  result 2 = 102 31\nend\n");
  for (int d : file.layout.order) {
    Vector<ValueSlot> slots;
    value_slots(file.program, *file.table, d, slots);
    const bool is_root = view(file.program.defs[d].label) == "d2";
    for (size_t i = 0; i < slots.size(); i++) {
      const int64_t id = file.program.defs[d].nodes[slots[i].at].id;
      b.set(is_root ? "d3" : "d1", id, file.values.defs[d][i], slots[i].kind, slots[i].key);
      if (is_root && id == kGroupNode) {
        b.set("d3", 102, file.values.defs[d][i], slots[i].kind, slots[i].key);
      }
    }
  }
  for (const int64_t id : {101, 102}) {
    b.set("d3", id, whole(seed), Kind::Input, kSeed);
  }
  return b;
}

/* P7: the group used at two depths with one seed gives the same windows. The faces have other ids there. */
void test_p7()
{
  std::string kinds;
  for (const int64_t seed : {1, 2, 3}) {
    Bench b = two_depths(seed);
    b.run_ok();
    BodyFaces faces[2];
    std::string own;
    for (int i = 0; i < 2; i++) {
      RunResult one;
      one.outputs.append(b.r.outputs[i]);
      faces[i] = faces_of(one);
    }
    std::map<PersistentId, const BodyFace *> by_draw_key;
    for (const auto &[id, face] : faces[1]) {
      UT_CHECK(by_draw_key.emplace(face.draw_key, &face).second);
    }
    UT_CHECK(faces[0].size() == faces[1].size());
    for (const auto &[id, face] : faces[0]) {
      const auto found = by_draw_key.find(face.draw_key);
      UT_CHECK(found != by_draw_key.end() && found->second->same_but_spaces(face));
      UT_CHECK(faces[1].count(id) == 0);
    }
    for (const auto &[key, face] : by_draw_key) {
      own += is_opening(*face) ? face->name.substr(0, 1) : "";
    }
    UT_CHECK(own != kinds);
    kinds = own;
  }
}

/* ---- P8 ---- */

using Complex = topo::Complex<geom::Lattice>;

/* A copy, as an OperandStore takes its operands. */
Complex copy_of(const Complex &k)
{
  litestl::io::ByteWriter w;
  topo::write(k, w);
  litestl::io::ByteReader r(w.bytes.data(), w.size());
  Complex out;
  UT_CHECK(topo::read(out, r));
  topo::freeze(out);
  return out;
}

/* A solid box between two points in metres. */
Complex solid_box(const std::array<double, 3> &low, const std::array<double, 3> &high)
{
  const auto id = [](const char *what, int i) { return ident::derive(ident::tag::TestOnly, what, i); };
  topo::Builder<geom::Lattice> b;
  std::vector<uint32_t> v;
  for (int i = 0; i < 8; i++) {
    geom::Point<geom::Lattice> p;
    for (int c = 0; c < 3; c++) {
      p[c] = geom::Lattice(shape::to_steps(i >> c & 1 ? high[c] : low[c]));
    }
    v.push_back(b.vertex(id("vertex", i), p));
  }
  constexpr int kFaces[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
  for (int f = 0; f < 6; f++) {
    b.face(id("face", f), {{v[kFaces[f][0]], v[kFaces[f][1]], v[kFaces[f][2]], v[kFaces[f][3]]}});
  }
  Complex k;
  topo::BuildReport report;
  topo::RegionReport regions;
  UT_CHECK(b.build(k, report) && topo::build_regions(k, regions));
  topo::freeze(k);
  return k;
}

/* P8: the body passes the full check, and a Boolean with it runs. The columns of the faces survive it. */
void test_p8()
{
  Proof f = building(), roofed = house(2);
  roofed.run_ok();
  const BodyFaces faces = f.faces();
  const Body &body = body_of(f.r);
  UT_CHECK(topo::validate(body.k, topo::ValidateLevel::Global).ok());
  UT_CHECK(topo::validate(body_of(roofed.r).k, topo::ValidateLevel::Global).ok());

  std::map<PersistentId, const BodyFace *> by_draw_key;
  int64_t corner[2] = {INT64_MAX, INT64_MAX};
  for (const auto &[id, face] : faces) {
    by_draw_key.emplace(face.draw_key, &face);
    for (const Point3 &p : face.loops[0]) {
      corner[0] = std::min(corner[0], p[0]);
      corner[1] = std::min(corner[1], p[1]);
    }
  }
  /* a box at a corner of the building, through two walls and the floor between the two lower storeys */
  const double x = double(corner[0]) * shape::kStep, y = double(corner[1]) * shape::kStep;
  for (const csg::Op op : {csg::Op::Difference, csg::Op::Union}) {
    csg::OperandStore store;
    const PersistentId a = store.add(copy_of(body.k));
    const PersistentId b = store.add(solid_box({x - 1, y - 1, 1.1}, {x + 1.7, y + 1.9, 5.3}));
    csg::CsgLeaf building_leaf, box_leaf;
    building_leaf.operand = a;
    building_leaf.thin = true;
    building_leaf.rules = csg::occupancy_rules(*store.find(a));
    box_leaf.operand = b;
    const auto id = [](int i) { return ident::derive(ident::tag::TestOnly, "node", i); };
    csg::CsgTree tree;
    UT_CHECK(tree.add_op(id(0), ident::kNoId, op) == csg::CsgCode::Ok);
    UT_CHECK(tree.add_leaf(id(1), id(0), building_leaf) == csg::CsgCode::Ok);
    UT_CHECK(tree.add_leaf(id(2), id(0), box_leaf) == csg::CsgCode::Ok);
    Complex out;
    csg::BoolReport report;
    const csg::CsgCode code = csg::evaluate(tree, store, csg::BoolOptions(), out, report);
    UT_CHECK(code == csg::CsgCode::Ok);
    if (code != csg::CsgCode::Ok) {
      continue;
    }
    UT_CHECK(topo::validate(out, topo::ValidateLevel::Global).ok());
    int kept = 0, others = 0;
    for (const auto &[face_id, face] : faces_of(out, body)) {
      const auto from = by_draw_key.find(face.draw_key);
      if (from == by_draw_key.end()) {
        others++; /* the box has no columns */
        continue;
      }
      const BodyFace &was = *from->second;
      UT_CHECK(face.name == was.name && face.material == was.material && face.thickness == was.thickness);
      kept++;
    }
    printf("  P8: %s with a box: %d faces of the building, with their columns, %d of the box, %d regions\n",
           op == csg::Op::Union ? "union" : "difference", kept, others, int(out.regions.live_count()));
    UT_CHECK(kept > int(faces.size()) * 3 / 4);
    /* without the corner the two lower storeys are open, and with the box they are rooms beside a solid */
    UT_CHECK(int(out.regions.live_count()) == (op == csg::Op::Union ? 5 : 2));
  }
}

/* ---- What can go wrong ---- */

/* The errors that people get from inputs that don't fit, and one that gives no error: a corner that isn't there. */
void test_wrong_inputs()
{
  const struct {
    int input;
    Value value;
    const char *part;
  } wrong[] = {{kTallSill, number(1), "face.openings: "},
               {kDoorAt, number(0), "face.openings: "},
               {kWindowWidth, number(2.6), "layout.grid: the openings are wider than the spacing"},
               {kWindowWidth, number(2.49), "face.openings: "},
               {kReveal, number(-0.1), "face.openings: "},
               {kStoreyHeight, number(0), "extrude: "}};
  for (const auto &w : wrong) {
    Proof f = building();
    f.give(w.input, w.value);
    UT_CHECK(f.fails(ErrorCode::OpFailed, w.part));
    printf("  %s\n", f.r.error.describe().c_str());
  }
  UT_CHECK(is_text(classes_text(building().give(kDoorCorner, text_value("z")).faces()),
                   "3 floor 6 parapet 168 reveal 1 roof 11 tall_window 18 wall 31 window"));
}

/* ---- By hand ---- */

bool write_json(const std::string &folder, const char *name, Proof f)
{
  f.run_ok();
  const std::string text = placed_json(f.r);
  FILE *file = fopen((folder + "/" + name + ".json").c_str(), "wb");
  if (!file) {
    fprintf(stderr, "can't write %s in %s\n", name, folder.c_str());
    return false;
  }
  const bool good = fwrite(text.data(), 1, text.size(), file) == text.size();
  return fclose(file) == 0 && good;
}
bool dump(const std::string &folder)
{
  return write_json(folder, "proof_block", building().give(kDetail, whole(0))) &&
         write_json(folder, "proof_openings", building()) && write_json(folder, "proof_4_storeys", building(4)) &&
         write_json(folder, "roof_block", house(0)) && write_json(folder, "roof_roof", house(1)) &&
         write_json(folder, "roof_openings", house(2));
}

/* The product's table, whose ops add up their times by name. */
std::map<std::string, double> op_ms;
const OpTable &timed_table()
{
  static const OpTable table = [] {
    OpTable t = make_product_table();
    for (int i = 0; i < t.op_count(); i++) {
      const_cast<OpDef *>(t.op(i))->fn = [](OpCall &call) {
        const OpTable &plain = product_table();
        const auto start = std::chrono::steady_clock::now();
        plain.op(plain.find_op(view(call.op().name)))->fn(call);
        op_ms[call.op().name.c_str()] += ms_since(start);
      };
    }
    return t;
  }();
  return table;
}

/* The median of @p rounds runs, each after @p change, and what the slowest ops took in that run. */
template <typename F> void print_run(const char *what, Proof &f, int rounds, F &&change)
{
  std::vector<std::pair<double, std::map<std::string, double>>> runs;
  for (int i = 0; i < rounds; i++) {
    change(i);
    op_ms.clear();
    const auto start = std::chrono::steady_clock::now();
    f.run_ok();
    runs.push_back({ms_since(start), op_ms});
  }
  std::sort(runs.begin(), runs.end());
  const auto &[ms, ops] = runs[runs.size() / 2];
  printf("  %-26s %9.3f ms, %3d ops run, %3d found", what, ms, int(f.r.stats.op_runs), int(f.r.stats.cache_hits));
  std::vector<std::pair<double, std::string>> slow;
  double sum = 0;
  for (const auto &[name, op] : ops) {
    slow.push_back({op, name});
    sum += op;
  }
  std::sort(slow.rbegin(), slow.rend());
  printf(slow.empty() ? "\n" : "; in ops %.3f:", sum);
  for (size_t i = 0; i < slow.size() && i < 4; i++) {
    printf(" %s %.3f%s", slow[i].second.c_str(), slow[i].first, i + 1 < slow.size() && i < 3 ? "," : "\n");
  }
}
void print_times()
{
  for (const int storeys : {3, 30}) {
    Proof f("building", timed_table());
    f.options.tier = RunTier::Fast;
    f.give(kStoreys, whole(storeys)).run_ok();
    const int rounds = storeys == 3 ? 51 : 15;
    printf("%d storeys: %d faces\n", storeys, int(body_of(f.r).k.faces.live_count()));
    const auto clear = [&](int) {
      f.cache.clear();
      f.state = State();
    };
    /* The cache has only the run before, so that no round finds the result of an earlier one. */
    const auto change = [&](const char *what, int input, const Value &from, const Value &to) {
      print_run(what, f, rounds, [&](int i) {
        clear(i);
        f.give(input, from).run_ok();
        f.give(input, to);
      });
      f.give(input, from);
    };
    print_run("a first run", f, rounds, clear);
    print_run("nothing changed", f, 501, [](int) {});
    change("another window spacing", kWindowSpacing, number(2.5), number(2));
    change("one storey more", kStoreys, whole(storeys), whole(storeys + 1));
    change("another wall material", kWallMaterial, text_value("brick"), text_value("stone"));
    clear(0);
    f.run_ok();
    print("the cache after a first run", measure(f));
  }
}

/* What the cache says it takes is close to what it takes. */
void test_size()
{
  for (const int storeys : {3, 30}) {
    Proof f = building(storeys);
    f.run_ok();
    UT_CHECK(good_size("the cache of the building", measure(f)));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--dump")) {
    UT_CHECK(dump(argv[2]));
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const char *name : {"building", "house"}) {
      Proof f(name);
      f.run_ok();
      printf("%s %s\n", name, hash_text(body_datum(f.r).content_hash()).c_str());
    }
    return ut_test_end();
  }
  test_p1();
  test_p2();
  test_p3();
  test_p4();
  test_p5();
  test_p6();
  test_p7();
  test_p8();
  test_wrong_inputs();
  test_size();
  return ut_test_end();
}
