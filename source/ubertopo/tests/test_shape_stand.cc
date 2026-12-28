/* shape/scatter: stand.measure and stand.layers (docs/plans/2026-12-27-vegetation-stand/ops.md, "Numbers of a stand").
 *
 *   test_shape_stand --hashes   prints the hashes that every compiler has to give, after a change
 *   test_shape_stand --times    measures the two ops with 40,000 plants */

#include "support/cut_volume.h"
#include "support/proc_op_times.h"
#include "support/shape_curved.h"
#include "support/shape_joins.h"
#include "support/splitmix64.h"

#include "ubertopo/shape/scatter/plant_size.h"
#include "ubertopo/shape/scatter/stand_ops.h"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::CrownVolume;
using shape::PlantSize;

namespace {

using Random = litestl::test::SplitMix64;
using Maker = std::function<BodyParts()>;

const OpTable &stand_table()
{
  static const OpTable table = [] {
    OpTable t = join_table();
    string why;
    ListDef plant;
    plant.name = "plant";
    plant.key = "key";
    const struct {
      const char *name;
      TypeId type;
    } fields[] = {{"key", kInt}, {"at", kVec3}, {"species", kString},
                  {"mirrored", kBool}, {"scale", kFloat}, {"density", kFloat}};
    for (const auto &f : fields) {
      plant.fields.append(FieldDef{f.name, f.type, Value()});
    }
    const TypeId plants = t.add_list(plant, why);
    UT_CHECK(plants >= 0 && add_list_rows(t, plants, why) >= 0 && shape::add_stand_ops(t, why));
    return t;
  }();
  return table;
}

/* ---- Bodies ---- */

/* A trunk that begins 0.3 m below 0, and a crown whose lowest ring hangs below the place where it leaves the trunk. The
 * crown's faces are triangles that lean this way and that. */
Mesh crooked_plant(Random &random, int corners)
{
  const Plan profile = {{0.3, -0.3}, {0.3, 2}, {2.5, 1.5}, {3, 3}, {1.5, 5}};
  const Plan around = circle(corners);
  Mesh m;
  for (int ring = 0; ring < int(profile.size()); ring++) {
    for (const auto &p : around) {
      const double r = profile[size_t(ring)][0] * (ring < 2 ? 1 : 0.8 + 0.4 * random.unit());
      m.points.push_back({r * p[0], r * p[1], profile[size_t(ring)][1] + (ring < 2 ? 0 : 0.6 * random.unit() - 0.3)});
    }
  }
  const int foot = int(m.points.size()), top = foot + 1;
  m.points.push_back({0, 0, -0.3});
  m.points.push_back({0.1, -0.2, 5.5 + random.unit()});
  for (int i = 0; i < corners; i++) {
    const int j = (i + 1) % corners, last = 4 * corners;
    m.add({foot, j, i}, "trunk");
    for (int a = 0; a < last; a += corners) {
      m.add({a + i, a + j, a + corners + j}, a == 0 ? "trunk" : "crown");
      m.add({a + i, a + corners + j, a + corners + i}, a == 0 ? "trunk" : "crown");
    }
    m.add({last + i, last + j, top}, "crown");
  }
  return m;
}
Mesh named(Mesh m, const char *name)
{
  for (Mesh::Face &f : m.faces) {
    f.name = name;
  }
  return m;
}
/* A square with sides of 4 m at the height 1, and a tip at the height 5. */
Mesh pyramid()
{
  Mesh m;
  m.points = {{-2, -2, 1}, {2, -2, 1}, {2, 2, 1}, {-2, 2, 1}, {0, 0, 5}};
  m.add({3, 2, 1, 0});
  for (int i = 0; i < 4; i++) {
    m.add({i, (i + 1) % 4, 4});
  }
  return named(m, "crown");
}
Mesh cube(double low, double high)
{
  return named(box({-1, -1, low}, {1, 1, high}), "crown");
}
Maker maker(const Mesh &m)
{
  return [m] { return parts_from(m); };
}

/* ---- Stands ---- */

struct Plant {
  int body = 0;
  double scale = 1, density = 1;
  int key = 0;
};

Value plant_list(const std::vector<Plant> &plants)
{
  const TypeId type = stand_table().find_type("plant");
  ListBuilder b(stand_table().type(type)->list);
  for (const Plant &p : plants) {
    const std::string species = std::to_string(p.body);
    const Value v[] = {whole(p.key), vector_value(p.key, 3, -7), text_value(species.c_str()), flag_value(p.key % 2),
                       number(p.scale), number(p.density)};
    b.append(v);
  }
  return list_value(type, b.finish());
}

/* A table of them, with the columns frame, prototype, scale, density and species. A prototype has the number of its
 * body as its name. The plants lean, and every second one is mirrored. */
std::string add_plants(DefMaker &d, const std::vector<Maker> &bodies, const std::vector<Plant> &plants)
{
  std::string kinds = "none";
  for (size_t i = 0; i < bodies.size(); i++) {
    body_makers().push_back(bodies[i]);
    const std::string body = d.add("test.body", {{"body", whole(int64_t(body_makers().size()) - 1)}});
    kinds = d.add("proto.entry", {{"before", kinds},
                                  {"name", text_value(std::to_string(i).c_str())},
                                  {"prototype", d.add("proto.make.body", {{"content", body}})}});
  }
  std::string rows = d.add("plant.rows", {{"items", plant_list(plants)}});
  const std::string frames =
      d.add("column.frame", {{"at", get_column(d, rows, "at")}, {"z_axis", vector_value(0.6, 0, 0.8)}});
  const std::string prototypes = d.add("column.lookup", {{"keys", get_column(d, rows, "species")},
                                                         {"from", kinds},
                                                         {"key", "name"},
                                                         {"value", "prototype"}});
  rows = set_column(d, rows, kFrameColumn, frames);
  return set_column(d, rows, kPrototypeColumn, prototypes);
}

struct Asked {
  double area = 1, layer = 1;
  /* below 0: each plant has its own */
  double density = -1;
  const char *crown = "crown";
};

struct StandOf : JoinBench {
  std::string layers;

  /* The outputs: the plants with what stand.measure adds, and the layers. */
  StandOf(const std::vector<Maker> &bodies, const std::vector<Plant> &plants, const Asked &asked = {})
  {
    table = &stand_table();
    start();
    DefMaker d(*table, "d1");
    add(d, bodies, plants, asked);
    use_defs(*this, {&d});
  }
  void add(DefMaker &d, const std::vector<Maker> &bodies, const std::vector<Plant> &plants, const Asked &asked)
  {
    const std::string rows = add_plants(d, bodies, plants);
    const Value crown = text_value(asked.crown);
    d.out("coll", d.add("stand.measure", {{"items", rows}, {"crown", crown}}));
    std::map<std::string, From> given = {
        {"items", rows}, {"area", number(asked.area)}, {"layer", number(asked.layer)}, {"crown", crown}};
    if (asked.density < 0) {
      given.emplace("leaf_densities", get_column(d, rows, "density"));
    }
    given.emplace("leaf_density", number(std::max(asked.density, 0.0)));
    layers = d.add("stand.layers", given);
    d.out("coll", layers);
  }
  const Collection &made(int output)
  {
    run_ok();
    return coll(output);
  }
};

double value(const Collection &items, const char *name, int row)
{
  const Cells *cells = items.find(name);
  UT_CHECK(cells && row < cells->size());
  return cells && row < cells->size() ? cells->number(row) : NAN;
}
bool is_close(double got, double want, double size = 0)
{
  const bool good = std::fabs(got - want) <= 1e-12 * std::max(std::fabs(want), size);
  if (!good) {
    fprintf(stderr, "  got %.17g, wanted %.17g\n", got, want);
  }
  return good;
}
bool has(const std::string &text, const char *part)
{
  if (text.find(part) == std::string::npos) {
    fprintf(stderr, "  got:    %s\n  wanted: %s\n", text.c_str(), part);
    return false;
  }
  return true;
}
std::string error_of(const std::vector<Maker> &bodies, const std::vector<Plant> &plants, const Asked &asked = {})
{
  StandOf b(bodies, plants, asked);
  UT_CHECK(!b.attempt());
  return b.r.error.describe().c_str();
}

/* ---- Another way to a volume ---- */

double cut_volume(const Mesh &m, double z)
{
  Polygons faces;
  for (const Mesh::Face &f : m.faces) {
    faces.emplace_back();
    for (const int corner : f.loops[0]) {
      const auto &p = m.points[size_t(corner)];
      const auto metres = [](double v) { return double(shape::to_steps(v)) / 8192; };
      faces.back().push_back({metres(p[0]), metres(p[1]), metres(p[2])});
    }
  }
  return volume_below(faces, z);
}
double crown_base_of(const Mesh &m)
{
  double out = INFINITY;
  for (const Mesh::Face &f : m.faces) {
    for (const int corner : f.loops[0]) {
      out = f.name == "crown" ? std::min(out, double(shape::to_steps(m.points[size_t(corner)][2])) / 8192) : out;
    }
  }
  return out;
}

/* ---- The volume of one crown ---- */

void test_volume_below()
{
  Random random(41);
  for (int round = 0; round < 30; round++) {
    const Mesh m = crooked_plant(random, 8 + 4 * (round % 3));
    std::string why;
    const ObjectPtr object = built_body(parts_from(m), why);
    UT_CHECK(bool(object));
    CrownVolume measured;
    string reason;
    UT_CHECK(CrownVolume::measure(static_cast<const Body &>(*object), "crown", measured, reason));
    const CrownVolume crown = CrownVolume::from_numbers(measured.numbers());
    const double base = crown_base_of(m), top = double(shape::to_steps(m.points.back()[2])) / 8192;
    const double under = cut_volume(m, base), all = cut_volume(m, top) - under;
    UT_CHECK(crown.has_crown() && crown.base() == base && crown.top() == top && crown.height() == top);
    UT_CHECK(is_close(crown.volume(), all) && all > 20);
    std::vector<double> heights = {base, top, -1, 0, 20};
    for (const auto &p : m.points) { /* where the pieces meet */
      heights.push_back(double(shape::to_steps(p[2])) / 8192);
    }
    for (int i = 0; i < 100; i++) {
      heights.push_back(base + (top - base) * random.unit());
    }
    std::sort(heights.begin(), heights.end());
    int piece = 0;
    double before = 0;
    bool good = true;
    for (const double z : heights) {
      const double got = crown.below(z, piece), want = z <= base ? 0 : cut_volume(m, std::min(z, top)) - under;
      good = good && is_close(got, want, all) && got >= before - 1e-13 * all;
      before = got;
      int first = 0; /* a search from the bottom finds the same */
      good = good && crown.below(z, first) == got;
    }
    UT_CHECK(good);
  }
}

/* ---- stand.measure ---- */

void test_measure_by_hand()
{
  /* a trunk from -0.25 to 1.5, and above it a crown from 2 to 6 that reaches 3 to the sides and 4 to the front */
  Mesh oak = named(box({-0.25, -0.25, -0.25}, {0.25, 0.25, 1.5}), "trunk");
  oak.spaces.push_back(Occupancy::Solid);
  const Mesh leaves = named(box({-3, -4, 2}, {3, 1, 6}), "crown");
  for (Mesh::Face f : leaves.faces) {
    for (int &corner : f.loops[0]) {
      corner += int(oak.points.size());
    }
    f.behind = 2;
    oak.faces.push_back(f);
  }
  oak.points.insert(oak.points.end(), leaves.points.begin(), leaves.points.end());
  /* all of it is below the frame */
  const Mesh sunk = named(box({-1, -1, -5}, {1, 1, -2}), "crown");
  const Mesh stump = named(box({-1, -1, 0}, {1, 1, 0.5}), "trunk");
  const std::vector<Maker> bodies = {maker(oak), maker(sunk), maker(stump),
                                     maker(standing_sheet({{0, 0}, {2, 0}}, 1, 3))};
  StandOf b(bodies, {{0, 1, 0, 1}, {0, 2, 0, 2}, {0, 0.01, 0, 3}, {0, 100, 0, 4}, {1, 2, 0, 5}, {2, 3, 0, 6},
                     {3, 1, 0, 7}});
  const Collection &made = b.made(0);
  /* sides of 3 and 4 make 5; the lean and the mirrored rows change nothing */
  UT_CHECK(is_text(cells_text(*made.find("height")), "float 6 12 0.06 600 -4 1.5 3"));
  UT_CHECK(is_text(cells_text(*made.find("crown_base")), "float 2 4 0.02 200 -10 1.5 3"));
  UT_CHECK(is_text(cells_text(*made.find("crown_radius")), "float 5 10 0.05 500 2.8284271247461903 0 0"));
  UT_CHECK(made.find("species") && made.find("scale") && made.size() == 7);

  /* the class of the crown is the caller's */
  StandOf trunks(bodies, {{0, 1, 0, 1}, {1, 1, 0, 2}}, {1, 1, 1, "trunk"});
  UT_CHECK(is_text(cells_text(*trunks.made(0).find("crown_base")), "float -0.25 -2"));
  UT_CHECK(std::fabs(value(trunks.coll(0), "crown_radius", 0) - std::sqrt(0.125)) < 1e-15);
  StandOf none(bodies, {});
  UT_CHECK(none.made(0).size() == 0 && none.coll(0).find("height") && none.coll(1).size() == 0);
}

/* Columns with those names are replaced, and a table without a size has the size 1. */
void test_measure_columns()
{
  JoinBench b;
  b.table = &stand_table();
  b.start();
  DefMaker d(*b.table, "d1");
  PartRows rows("plants", pyramid(), placed_at({{0, 0, 0}, {5, 5, 5}}));
  rows.change = [](Collection &items) {
    string why;
    CellsBuilder texts(CellType::String, 2);
    texts.add_text("a");
    texts.add_text("b");
    items.set("height", texts.finish(why));
  };
  const std::string items = add_instances_of(d, rows, add_prototype_of(d, rows));
  const std::string once = d.add("stand.measure", {{"items", items}});
  d.out("coll", once);
  d.out("coll", d.add("stand.measure", {{"items", once}}));
  use_defs(b, {&d});
  b.run_ok();
  UT_CHECK(is_text(cells_text(*b.coll(0).find("height")), "float 5 5"));
  UT_CHECK(is_text(cells_text(*b.coll(0).find("crown_base")), "float 1 1"));
  UT_CHECK(b.r.outputs[0].content_hash() == b.r.outputs[1].content_hash());
  UT_CHECK(b.coll(0).ids()->hash() == b.coll(1).ids()->hash());
}

/* A part that is attached to a plant is a row of another table. It doesn't make the plant higher, and it keeps its own
 * size on a large plant. */
void test_attached()
{
  JoinBench b;
  b.table = &stand_table();
  b.start();
  DefMaker d(*b.table, "d1");
  PartRows trees("trees", pyramid(), placed_at({{0, 0, 0}}));
  trees.change = [](Collection &items) {
    string why;
    CellsBuilder scale(CellType::Float, 1);
    scale.add_float(3);
    items.set(kScaleColumn, scale.finish(why));
  };
  body_makers().push_back(trees.body);
  body_makers().push_back(maker(cube(0, 0.5)));
  const auto prototype = [&](int body, const ConnectorEntry &connector) {
    return d.add("proto.make.body", {{"content", d.add("test.body", {{"body", whole(body)}})},
                                     {"connectors", connector_list({connector}, stand_table())}});
  };
  const std::string plants = add_instances_of(d, trees, prototype(0, {"tip", "nest", {0, 0, 5}}));
  const std::string seats = d.add("place.connectors", {{"items", plants}, {"name", text_value("tip")}});
  const std::string nests =
      add_mate(d, d.add("place.at", {{"frames", seats}, {"prototype", prototype(1, {"foot"})}}), plants, "foot");
  d.out("coll", d.add("stand.measure", {{"items", plants}}));
  d.out("coll", d.add("stand.measure", {{"items", nests}}));
  use_defs(b, {&d});
  b.run_ok();
  UT_CHECK(is_text(cells_text(*b.coll(0).find("height")), "float 15"));
  UT_CHECK(is_text(cells_text(*b.coll(1).find("height")), "float 0.5"));
  UT_CHECK(b.coll(1).find(kAttachedToColumn) != nullptr);
}

/* ---- stand.layers by hand ---- */

void test_layers_by_hand()
{
  const std::vector<Maker> bodies = {maker(cube(1, 3)), maker(pyramid())};
  StandOf cubes(bodies, {{0, 1, 0.5}}, {8, 1});
  UT_CHECK(is_text(names_text(cubes.made(1)), "crown from leaf_area_density to"));
  UT_CHECK(is_text(cells_text(*cubes.coll(1).find("from")), "float 0 1 2"));
  UT_CHECK(is_text(cells_text(*cubes.coll(1).find("to")), "float 1 2 3"));
  UT_CHECK(is_text(cells_text(*cubes.coll(1).find("crown")), "float 0 0.5 0.5"));
  UT_CHECK(is_text(cells_text(*cubes.coll(1).find("leaf_area_density")), "float 0 0.25 0.25"));

  /* Two sizes: 8 m^3 between 1 and 3, and 64 m^3 between 2 and 6, which are 16 m^3 in each m. The leaf area is
   * 0.5 * 8 + 2 * 64 = 132 m^2 on 100 m^2 of ground. */
  StandOf two(bodies, {{0, 1, 0.5, 1}, {0, 2, 2, 2}}, {100, 1});
  UT_CHECK(is_text(cells_text(*two.made(1).find("crown")), "float 0 0.04 0.2 0.16 0.16 0.16"));
  double index = 0;
  for (int i = 0; i < two.coll(1).size(); i++) {
    index += value(two.coll(1), "leaf_area_density", i);
  }
  UT_CHECK(is_close(index, 1.32));

  /* a pyramid of 64/3 m^3: below z it has 64/3 (1 - ((5 - z) / 4)^3) */
  StandOf cone(bodies, {{1}}, {1, 1});
  const double parts[] = {0, 37, 19, 7, 1};
  UT_CHECK(cone.made(1).size() == 5);
  for (int i = 0; i < 5; i++) {
    UT_CHECK(is_close(value(cone.coll(1), "crown", i), parts[i] / 3));
  }
  /* at half the size its layers of 0.5 m are the same with an eighth of the volume, on half the air */
  StandOf half(bodies, {{1, 0.5}}, {1, 0.5});
  UT_CHECK(half.made(1).size() == 5);
  for (int i = 0; i < 5; i++) {
    UT_CHECK(is_close(value(half.coll(1), "crown", i), parts[i] / 3 / 4));
  }
  /* one density for all plants */
  StandOf same(bodies, {{0, 1, 7, 1}, {0, 1, 9, 2}}, {8, 1, 0.25});
  UT_CHECK(is_text(cells_text(*same.made(1).find("leaf_area_density")), "float 0 0.25 0.25"));
}

/* The part of a crown that is below the ground is in no layer, and trunks, bushes without a crown and rooms are as the
 * document says. */
void test_what_counts()
{
  Mesh walls = named(hollow_box({-2, -2, 1}, {2, 2, 5}, 0.5), "crown");
  Mesh stump = named(box({-1, -1, 0}, {1, 1, 2.5}), "trunk");
  const std::vector<Maker> bodies = {maker(cube(-1, 1)), maker(walls), maker(stump), maker(cube(-3, -1)),
                                     maker(standing_sheet({{0, 0}, {2, 0}}, 0, 2.5))};
  StandOf sunk(bodies, {{0}}, {4, 1, 1});
  UT_CHECK(is_text(cells_text(*sunk.made(1).find("crown")), "float 1"));
  StandOf rooms(bodies, {{1}}, {16, 1, 1});
  UT_CHECK(is_text(cells_text(*rooms.made(1).find("crown")), "float 0 1 1 1 1"));
  for (const int bare : {2, 4}) {
    StandOf b(bodies, {{bare}}, {1, 1, 1});
    UT_CHECK(is_text(cells_text(*b.made(1).find("crown")), "float 0 0 0"));
  }
  StandOf below(bodies, {{3}}, {1, 1, 1});
  UT_CHECK(below.made(1).size() == 0);
}

/* ---- stand.layers against cut meshes ---- */

struct RandomStand {
  std::vector<Mesh> meshes;
  std::vector<Maker> bodies;
  std::vector<Plant> plants;

  RandomStand(uint64_t seed, int count, double least, double most)
  {
    Random random(seed);
    for (int i = 0; i < 4; i++) {
      meshes.push_back(crooked_plant(random, 8 + 4 * (i % 3)));
      bodies.push_back(maker(meshes.back()));
    }
    for (int i = 0; i < count; i++) {
      const double t = random.unit();
      plants.push_back({int(random.below(4)), least + (most - least) * t * t, 0.5 + random.unit(), i + 1});
    }
  }
};

void test_against_cuts()
{
  const struct {
    double least, most, layer;
  } cases[] = {{0.7, 1.3, 1}, {0.7, 1.3, 0.17}, {0.01, 100, 0.8}, {0.01, 0.05, 0.001}, {1, 1, 1000}, {99, 100, 0.7}};
  uint64_t seed = 50;
  for (const auto &c : cases) {
    const RandomStand stand(seed++, 25, c.least, c.most);
    StandOf b(stand.bodies, stand.plants, {250, c.layer});
    const Collection &layers = b.made(1);
    std::vector<double> crown(size_t(layers.size()), 0.0), leaves = crown;
    double top = 0, volume = 0, area = 0;
    for (const Plant &p : stand.plants) {
      const Mesh &m = stand.meshes[size_t(p.body)];
      const double base = crown_base_of(m), high = double(shape::to_steps(m.points.back()[2])) / 8192;
      const double cubed = p.scale * p.scale * p.scale;
      top = std::max(top, high * p.scale);
      double below = cut_volume(m, base);
      const double all = (cut_volume(m, high) - below) * cubed;
      volume += all;
      area += all * p.density;
      for (int i = 0; i < layers.size(); i++) {
        const double next = cut_volume(m, std::clamp((i + 1) * c.layer / p.scale, base, high));
        crown[size_t(i)] += (next - below) * cubed;
        leaves[size_t(i)] += (next - below) * cubed * p.density;
        below = next;
      }
    }
    UT_CHECK(layers.size() == int(std::ceil(top / c.layer)));
    const double air = 250 * c.layer;
    double sum = 0, sum_leaves = 0;
    bool good = true;
    for (int i = 0; i < layers.size(); i++) {
      good = good && is_close(value(layers, "crown", i) * air, crown[size_t(i)], volume);
      good = good && is_close(value(layers, "leaf_area_density", i) * air, leaves[size_t(i)], area);
      good = good && value(layers, "from", i) == i * c.layer && value(layers, "to", i) == (i + 1) * c.layer;
      sum += value(layers, "crown", i) * air;
      sum_leaves += value(layers, "leaf_area_density", i) * air;
    }
    /* nothing is lost between the layers */
    UT_CHECK(good && is_close(sum, volume) && is_close(sum_leaves, area));
  }
}

/* As many layers as are needed, and no empty one on top, whatever the rounding does. */
void test_layer_counts()
{
  const std::vector<Maker> bodies = {maker(cube(1, 3))};
  for (const double scale : {0.01, 0.1, 0.3, 1.0, 1.1, 7.7, 100.0}) {
    for (const double part : {1.0, 0.7, 0.1, 1.0 / 3, 1.0 / 49, 3.0, 5.0}) {
      const double layer = scale * part, top = 3 * scale;
      StandOf b(bodies, {{0, scale}}, {1, layer});
      const Collection &layers = b.made(1);
      const int last = layers.size() - 1;
      UT_CHECK(last >= 0 && value(layers, "to", last) >= top && value(layers, "from", last) < top);
      double sum = 0;
      for (int i = 0; i <= last; i++) {
        sum += value(layers, "crown", i) * layer;
      }
      UT_CHECK(is_close(sum, 8 * scale * scale * scale) && value(layers, "crown", last) > 0);
    }
  }
  StandOf most(bodies, {{0}}, {1, 3.0 / 1000});
  UT_CHECK(most.made(1).size() == shape::kMaxLayers);
}

/* ---- Refusals ---- */

void test_refusals()
{
  const Maker open = maker(named(standing_sheet({{0, 0}, {2, 0}}, 0, 2), "crown"));
  Mesh lid = pyramid();
  lid.faces.pop_back();
  lid.spaces.clear();
  for (Mesh::Face &f : lid.faces) {
    f.behind = 0;
  }
  const std::vector<Maker> bodies = {maker(cube(1, 3)), open, maker(lid), [] { return ground_body(2, true); }};
  UT_CHECK(has(error_of(bodies, {{0, 1, 1, 1}, {1, 1, 1, 2}}),
               "its prototype isn't closed, so its crown has no volume"));
  UT_CHECK(has(error_of(bodies, {{2}}), "its prototype isn't closed, so its crown has no volume"));
  UT_CHECK(has(error_of(bodies, {{3}}), "its prototype has curved faces, which can't be measured"));
  UT_CHECK(has(error_of(bodies, {{0, 1, -0.5}}), "has the negative leaf density -0.5"));
  for (const double bad : {0.0, -1.0}) {
    UT_CHECK(has(error_of(bodies, {{0}}, {bad}), "stand.layers: area has to be greater than 0"));
    UT_CHECK(has(error_of(bodies, {{0}}, {1, bad}), "stand.layers: layer has to be greater than 0"));
  }
  UT_CHECK(has(error_of(bodies, {{0}}, {1, 3.0 / 1001}),
               "the highest plant has 3 m, which needs more than 1000 layers of"));
  UT_CHECK(has(error_of(bodies, {{0}}, {1, 1e-300}), "which needs more than 1000 layers of"));
  UT_CHECK(has(error_of(bodies, {{0}}, {1e-320, 1}), "too large"));

  /* An open plant has a height and a radius all the same, and a prototype that no plant has isn't measured. */
  JoinBench b;
  b.table = &stand_table();
  b.start();
  DefMaker d(*b.table, "d1");
  d.out("coll", d.add("stand.measure", {{"items", add_plants(d, bodies, {{2}})}}));
  use_defs(b, {&d});
  b.run_ok();
  UT_CHECK(is_text(cells_text(*b.coll(0).find("height")), "float 5"));

  /* not a body, no prototypes at all, and one density too few */
  const auto refuses = [&](const std::function<void(DefMaker &)> &add, const char *part) {
    b.start();
    DefMaker d(*b.table, "d1");
    add(d);
    use_defs(b, {&d});
    return b.fails(ErrorCode::OpFailed, part);
  };
  for (const char *op : {"stand.measure", "stand.layers"}) {
    const auto add = [&](DefMaker &d, const std::string &items) {
      std::map<std::string, From> given = {{"items", items}};
      if (!strcmp(op, "stand.layers")) {
        given.emplace("area", number(1));
        given.emplace("leaf_density", number(1));
      }
      d.out("coll", d.add(op, given));
    };
    UT_CHECK(refuses(
        [&](DefMaker &d) {
          PartRows rows("plants", pyramid(), placed_at({{0, 0, 0}}));
          add(d, add_instances_of(d, rows, d.add("proto.make.shape", {{"content", d.add("shape.empty", {})}})));
        },
        "its prototype is a shape and not a body"));
    UT_CHECK(refuses([&](DefMaker &d) { add(d, d.add("plant.rows", {{"items", plant_list({{0, 1, 1, 1}})}})); }, op));
  }
  UT_CHECK(refuses(
      [&](DefMaker &d) {
        const std::string few = d.add("plant.rows", {{"items", plant_list({{0, 1, 1, 1}})}});
        const std::string rows = add_plants(d, {bodies[0]}, {{0, 1, 1, 1}, {0, 1, 1, 2}});
        d.out("coll", d.add("stand.layers", {{"items", rows},
                                             {"area", number(1)},
                                             {"leaf_density", number(1)},
                                             {"leaf_densities", get_column(d, few, "density")}}));
      },
      "leaf_densities"));
}

/* ---- What stays the same ---- */

void test_orders()
{
  Random random(43);
  const RandomStand stand(60, 400, 0.5, 2);
  StandOf first(stand.bodies, stand.plants, {250, 1});
  first.run_ok();
  std::vector<Plant> mixed = stand.plants;
  for (int round = 0; round < 3; round++) {
    for (size_t i = mixed.size() - 1; i > 0; i--) {
      std::swap(mixed[i], mixed[size_t(random.below(i + 1))]);
    }
    StandOf b(stand.bodies, mixed, {250, 1});
    b.run_ok();
    UT_CHECK(b.r.outputs[1].content_hash() == first.r.outputs[1].content_hash());
    int wrong = 0;
    for (int row = 0; row < b.coll(0).size(); row++) {
      const int from = mixed[size_t(row)].key - 1;
      for (const char *name : {"height", "crown_base", "crown_radius"}) {
        wrong += value(b.coll(0), name, row) != value(first.coll(0), name, from);
      }
    }
    UT_CHECK(wrong == 0);
  }
}

void test_ids()
{
  JoinBench b;
  b.table = &stand_table();
  b.start();
  DefMaker d(*b.table, "d1");
  /* The other depth has other ids, so it adds up in another order. These volumes have no rounding. */
  const std::string rows =
      add_plants(d, {maker(cube(1, 3))}, {{0, 1, 1, 1}, {0, 2, 1, 2}, {0, 0.5, 1, 3}, {0, 4, 1, 4}});
  d.out("coll", d.add("stand.measure", {{"items", rows}}));
  d.out("coll", d.add("stand.layers", {{"items", rows}, {"area", number(8)}, {"leaf_density", number(1)}}));
  use_two_depths(b, d, {"coll", "coll"});
  b.run_ok();
  UT_CHECK(same_but_ids(b.coll(1), b.coll(3)) && b.coll(0).draw_keys()->hash() == b.coll(2).draw_keys()->hash());
  for (const char *name : {"height", "crown_base", "crown_radius"}) { /* the prototypes have other ids there */
    UT_CHECK(b.coll(0).find(name)->hash() == b.coll(2).find(name)->hash());
  }
  /* a layer stays the same one when others come and go: its id and its draw key come from its number */
  StandOf high({maker(pyramid())}, {{0, 2}}), low({maker(pyramid())}, {{0, 1}});
  const Collection &more = high.made(1), &fewer = low.made(1);
  UT_CHECK(more.size() > fewer.size() && fewer.size() > 2);
  for (int i = 0; i < fewer.size(); i++) {
    UT_CHECK((*more.ids())[i] == (*fewer.ids())[i] && (*more.draw_keys())[i] == (*fewer.draw_keys())[i]);
  }
  UT_CHECK((*more.draw_keys())[0] != (*more.draw_keys())[1]);
}

/* Each prototype is measured once, and other plants or layers need no new measurement. */
void test_kept()
{
  const RandomStand stand(62, 50, 0.5, 2);
  StandOf b(stand.bodies, stand.plants, {250, 1});
  b.run_ok();
  UT_CHECK(b.r.stats.kept_made == 8 && b.r.stats.kept_hits == 0); /* four bodies, by two ops */
  const int layer = 2;
  b.set("d1", std::stoi(b.layers), number(0.5), ValueSlot::Kind::Input, layer);
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 1 && b.r.stats.kept_made == 0 && b.r.stats.kept_hits == 4);
  /* what was kept is what a new measurement gives, and another class of faces is measured again */
  const Hash128 again = b.r.outputs[1].content_hash();
  StandOf fresh(stand.bodies, stand.plants, {250, 0.5});
  fresh.run_ok();
  UT_CHECK(fresh.r.outputs[1].content_hash() == again);
  const int crown = 5;
  b.set("d1", std::stoi(b.layers), text_value("trunk"), ValueSlot::Kind::Input, crown);
  b.run_ok();
  UT_CHECK(b.r.stats.kept_made == 4 && b.r.outputs[1].content_hash() != again);
}

/* ---- Hashes ---- */

const char *const kHashes[] = {
    "0ffde7ec80cdce4f252118b7292f9a1e", /* stand.measure */
    "8b7365c31facb528ae891ea697c67a18", /* stand.layers */
};

std::vector<std::string> all_hashes()
{
  std::vector<std::string> out;
  for (int output = 0; output < 2; output++) {
    Hasher128 h(ident::tag::TestOnly);
    for (int round = 0; round < 4; round++) {
      const RandomStand stand(70 + uint64_t(round), 300, 0.4, 3);
      StandOf b(stand.bodies, stand.plants, {250, round % 2 ? 1 : 0.37});
      b.run_ok();
      h.h128(b.r.outputs[output].content_hash());
    }
    string text;
    append_hash(text, h.finish());
    out.push_back(text.c_str());
  }
  return out;
}

void test_hashes()
{
  const std::vector<std::string> got = all_hashes();
  for (size_t i = 0; i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
}

void print_times()
{
  const RandomStand stand(80, 40000, 0.7, 1.3);
  for (const char *op : {"stand.measure", "stand.layers"}) {
    OpTimer timer(op, stand_table());
    body_makers().clear();
    DefMaker d(timer.table(), "d1");
    const std::string rows = add_plants(d, stand.bodies, stand.plants);
    std::map<std::string, From> given = {{"items", rows}};
    if (!strcmp(op, "stand.layers")) {
      given.emplace("area", number(4e6));
      given.emplace("leaf_density", number(1));
      given.emplace("leaf_densities", get_column(d, rows, "density"));
    }
    const std::string made = d.add("timed", given);
    d.out("coll", made);
    timer.print(d, made, "40,000 plants");
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &h : all_hashes()) {
      printf("    \"%s\",\n", h.c_str());
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  test_volume_below();
  test_measure_by_hand();
  test_measure_columns();
  test_attached();
  test_layers_by_hand();
  test_what_counts();
  test_against_cuts();
  test_layer_counts();
  test_refusals();
  test_orders();
  test_ids();
  test_kept();
  test_hashes();
  return ut_test_end();
}
