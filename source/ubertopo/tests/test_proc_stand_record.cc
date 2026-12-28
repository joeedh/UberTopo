/* The record of the proof graph `stand`, and one of the hedge
 * (docs/plans/2026-12-27-vegetation-stand/proof.md, S7 and S8):
 * the numbers of the stand, of its species and of its layers, each found again plant by plant.
 *
 *   test_proc_stand_record           the tile of 600 m and the hedge
 *   test_proc_stand_record --large   the tile of 2 km
 *   test_proc_stand_record --table   prints the records of both tiles
 *   test_proc_stand_record --hashes  prints the hashes that every compiler has to give, after a change */

#include "support/cut_volume.h"
#include "support/stand_bench.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

struct Tile {
  const char *values, *what;
  bool large;
  std::vector<std::array<double, 2>> outline;
  /* of the plants, the stand, the species and the layers */
  const char *hashes[4];
};
const Tile kTiles[] = {
    {"stand", "600 m", false, {{-280, -290}, {270, -280}, {290, 120}, {180, 285}, {-285, 270}},
     {"988f6ba1744570a08604c3fd59f7c31d", "d5b4af114a579b95166e85f16cc667c7", "d10f8015152422e212331609af6e1495",
      "e0c6562518b0aa9bb801a7a48869fe91"}},
    {"stand.large", "2 km", true, {{-960, -980}, {950, -960}, {980, 400}, {600, 970}, {-970, 930}},
     {"8f4ffd97b2581acfe1754ecf0ae06c49", "425934e19faab016ced3b8a6bd81b6e6", "71269210e859e4cf0abbbeddd80611c8",
      "0300ea1d1663fac89fa5bbad74cc265d"}},
};
double area_of(const Tile &tile)
{
  double twice = 0;
  for (size_t i = 0; i < tile.outline.size(); i++) {
    const auto &p = tile.outline[i], &q = tile.outline[(i + 1) % tile.outline.size()];
    twice += p[0] * q[1] - p[1] * q[0];
  }
  return twice / 2;
}

/* The outputs: the plants, and the three tables of the record. */
enum Output { kPlants, kStand, kSpecies, kLayers };
struct RecordBench : StandBench {
  explicit RecordBench(const Tile &tile, const std::vector<Change> &changes = {}, const OpTable &ops = product_table())
      : StandBench("stand", {{"coll", "103 41"}, {"coll", "104 41"}, {"coll", "104 42"}, {"coll", "104 43"}}, changes,
                   "", "", tile.values, ops)
  {
    set("d9", tile::kGrid, heights_value(tile.large ? large_heights() : stand_heights(), *table));
  }
};

double value(const Collection &items, const std::string &name, int row)
{
  const Cells *cells = items.find(name.c_str());
  UT_CHECK(cells && row < cells->size());
  return cells && row < cells->size() ? cells->as_float(row) : NAN;
}
bool is_close(double got, double want, double most = 1e-10)
{
  const bool good = std::fabs(got - want) <= most * std::fabs(want);
  if (!good) {
    fprintf(stderr, "  got %.17g, wanted %.17g\n", got, want);
  }
  return good;
}

/* ---- What the prototypes are ---- */

/* Numbers of the graph's values. */
struct Given {
  const char *species;
  double diameter, density;
};
constexpr Given kGiven[] = {{"oak", 0.4, 0.55}, {"pine", 0.4, 0.8}, {"hazel", 0.12, 0.7}};

/* From the faces of a body. */
struct Kind {
  std::string name;
  int species = 0;
  Polygons faces, below_crown;
  double height = 0, crown_base = INFINITY, crown_radius = 0;

  explicit Kind(const Body &body)
  {
    const PersistentId outside = body.k.regions.get<".id">()[0];
    for (const auto &[id, face] : faces_of(body.k, body)) {
      UT_CHECK(face.loops.size() == 1);
      Polygon corners;
      for (const Point3 &p : face.loops[0]) {
        corners.push_back({double(p[0]) / 8192, double(p[1]) / 8192, double(p[2]) / 8192});
        height = std::max(height, corners.back()[2]);
        if (face.name == "crown") {
          crown_base = std::min(crown_base, corners.back()[2]);
          crown_radius = std::max(crown_radius, std::hypot(corners.back()[0], corners.back()[1]));
        }
      }
      if (face.region[0] != outside) {
        std::reverse(corners.begin(), corners.end());
      }
      faces.push_back(std::move(corners));
    }
    below_crown = parts_below(faces, crown_base);
  }
  double crown_below(double z) const
  {
    return volume_below(faces, std::clamp(z, crown_base, height)) - volume_from(below_crown, {0, 0, crown_base});
  }
  /* With every corner moved to where the plant has it. */
  double placed_crown(const FrameMatrix &m) const
  {
    const auto moved = [&](Polygons of) {
      for (Polygon &face : of) {
        for (Spot &p : face) {
          const double own[3] = {p[0], p[1], p[2]};
          m.point(own, p.data());
        }
      }
      return of;
    };
    const double own[3] = {0, 0, crown_base};
    Spot lid;
    m.point(own, lid.data());
    return volume_from(moved(faces), lid) - volume_from(moved(below_crown), lid);
  }
};

std::map<Hash128, Kind> kinds_of_stand()
{
  StandBench b("stand", {{"coll", "93 41"}});
  b.run_ok();
  std::map<Hash128, Kind> out;
  for (int i = 0; i < b.rows(0).size(); i++) {
    const Datum &content = prototype_in(*b.rows(0).find("prototype"), i).content();
    Kind kind(static_cast<const Body &>(*content.object()));
    kind.name = b.rows(0).find("name")->text(i);
    while (kind.name.compare(0, kind.name.find(' '), kGiven[kind.species].species) != 0) {
      kind.species++;
    }
    out.emplace(content.content_hash(), std::move(kind));
  }
  UT_CHECK(out.size() == size_t(stand::kKinds));
  return out;
}

/* A plant, with the numbers that it adds. */
struct Plant {
  const Kind *kind;
  double scale, volume;
  std::map<std::string, double> numbers;
};
std::vector<Plant> plants_of(const RecordBench &b, const std::map<Hash128, Kind> &kinds)
{
  const Placements placed = b.placed(kPlants);
  std::vector<Plant> out;
  for (int i = 0; i < placed.size(); i++) {
    const Kind &kind = kinds.at(placed.prototype(i).content().content_hash());
    const double s = placed.scale(i), radius = kind.crown_radius * s;
    UT_CHECK(b.rows(kPlants).find("species")->text(i) == kGiven[kind.species].species);
    out.push_back({&kind,
                   s,
                   kind.placed_crown(placed.matrix(i)),
                   {{"height", kind.height * s},
                    {"trunk_diameter", kGiven[kind.species].diameter * s},
                    {"crown_base", kind.crown_base * s},
                    {"crown_area", 3.141592653589793 * radius * radius}}});
  }
  return out;
}

/* ---- The record plant by plant ---- */

/* The numbers of a row, for the plants of a species or for all. They are added up from the last one to the first. */
void check_row(const Collection &rows, int row, const std::vector<Plant> &all, int species, double area)
{
  std::vector<const Plant *> plants;
  for (size_t i = all.size(); i-- > 0;) {
    if (species < 0 || all[i].kind->species == species) {
      plants.push_back(&all[i]);
    }
  }
  const double count = double(plants.size());
  UT_CHECK(count > 0 && value(rows, "count", row) == count);
  for (const char *name : {"height", "trunk_diameter", "crown_base", "crown_area"}) {
    double sum = 0, least = INFINITY, most = 0, squares = 0;
    for (const Plant *p : plants) {
      const double v = p->numbers.at(name);
      sum += v;
      least = std::min(least, v);
      most = std::max(most, v);
    }
    for (const Plant *p : plants) {
      squares += (p->numbers.at(name) - sum / count) * (p->numbers.at(name) - sum / count);
    }
    const auto of = [&](const char *what) { return value(rows, std::string(name) + what, row); };
    UT_CHECK(is_close(of("_sum"), sum) && is_close(of("_mean"), sum / count) && is_close(of("_min"), least) &&
             is_close(of("_max"), most) && is_close(of("_sd"), std::sqrt(squares / count)));
    if (!strcmp(name, "crown_area")) {
      UT_CHECK(is_close(value(rows, "crown_cover", row), sum / area));
    }
  }
  UT_CHECK(is_close(value(rows, "stems_per_hectare", row), count / (area / 10000)));
}

/* A face of a crown isn't quite flat, as its corners are on the grid, and the two ways divide it otherwise. */
constexpr double kNotFlat = 1e-6, kNotFlatShrub = 1e-5;

void check_layers(const Collection &layers, const std::vector<Plant> &plants, double area, double thickness)
{
  double top = 0, volume = 0, leaves = 0;
  std::vector<double> crown(size_t(layers.size()), 0.0), dense = crown;
  for (const Plant &p : plants) {
    const double cubed = p.scale * p.scale * p.scale, density = kGiven[p.kind->species].density;
    top = std::max(top, p.numbers.at("height"));
    volume += p.volume;
    leaves += p.volume * density;
    double below = 0;
    for (int i = 0; i < layers.size(); i++) {
      const double next = p.kind->crown_below((i + 1) * thickness / p.scale);
      crown[size_t(i)] += (next - below) * cubed;
      dense[size_t(i)] += (next - below) * cubed * density;
      below = next;
    }
  }
  UT_CHECK(layers.size() == int(std::ceil(top / thickness)));
  const double air = area * thickness;
  double sum = 0, index = 0;
  bool good = true;
  for (int i = 0; i < layers.size(); i++) {
    good = good && value(layers, "from", i) == i * thickness && value(layers, "to", i) == (i + 1) * thickness;
    good = good && std::fabs(value(layers, "crown", i) * air - crown[size_t(i)]) <= kNotFlat * volume;
    good = good && std::fabs(value(layers, "leaf_area_density", i) * air - dense[size_t(i)]) <= kNotFlat * leaves;
    sum += value(layers, "crown", i) * air;
    index += value(layers, "leaf_area_density", i) * thickness;
  }
  UT_CHECK(good && is_close(sum, volume, kNotFlat) && is_close(index, leaves / area, kNotFlat));
}

std::vector<std::string> hashes_of(const RecordBench &b)
{
  std::vector<std::string> out;
  for (int i = 0; i < 4; i++) {
    out.push_back(hash_text(b.r.outputs[i].content_hash()));
  }
  return out;
}

const OpTable &reverse_table()
{
  static const OpTable table = [] {
    OpTable t = product_table();
    OpDef op;
    op.name = "x.reverse";
    op.inputs.append(InputDef{"items", t.find_type(kCollType), false, Value()});
    op.outputs.append(OutputDef{"items", t.find_type(kCollType)});
    op.fn = test::detail::reverse_rows;
    op.tier = OpTier::Exact;
    string why;
    UT_CHECK(t.add_op(std::move(op), why) >= 0);
    return t;
  }();
  return table;
}

void test_tile(const Tile &tile)
{
  const std::map<Hash128, Kind> kinds = kinds_of_stand();
  RecordBench b(tile);
  b.run_ok();
  const double area = area_of(tile);
  const std::vector<Plant> plants = plants_of(b, kinds);
  UT_CHECK(b.rows(kStand).size() == 1 && b.rows(kSpecies).size() == 3);
  check_row(b.rows(kStand), 0, plants, -1, area);
  const int by_name[] = {2, 0, 1}; /* hazel, oak, pine */
  for (int row = 0; row < 3; row++) {
    UT_CHECK(b.rows(kSpecies).find("species")->text(row) == kGiven[by_name[row]].species);
    check_row(b.rows(kSpecies), row, plants, by_name[row], area);
  }
  check_layers(b.rows(kLayers), plants, area, 1);
  const std::vector<std::string> hashes = hashes_of(b);
  for (int i = 0; i < 4; i++) {
    UT_CHECK(hashes[size_t(i)] == tile.hashes[i]);
  }

  /* other layers run only the op that makes them */
  b.set("d9", stand::kRecord, number(2.5), ValueSlot::Kind::Input, 3);
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 1 && b.runs("stand.layers") == 1 && b.r.stats.kept_hits == stand::kKinds);
  check_layers(b.rows(kLayers), plants, area, 2.5);

  /* S8: the plants in another order */
  RecordBench turned(tile,
                     {{"  node 104 group d8\n    1 = 103 41\n",
                       "  node 104 group d8\n    1 = 105 items\n    2 = 52 profile\n    3 = value\n"
                       "  node 105 x.reverse\n    items = 103 41\n"},
                      {"    items = 103 41\n    2 = 52 profile\n    3 = value\n", "    items = 103 41\n"},
                      {"\ndef d1 ", "\nop x.reverse 1\ndef d1 "}},
                     reverse_table());
  turned.run_ok();
  UT_CHECK(turned.runs("x.reverse") == 1);
  UT_CHECK(hashes_of(turned) == hashes);
}

/* ---- The hedge ---- */

/* Its graph has no record. Here it gets one: the shrubs and the nest boxes are measured, each table on its own. */
void test_hedge()
{
  const std::string nodes = "  node 61 stand.measure\n    items = 24 items\n    crown = value\n"
                            "  node 62 aggregate\n    param by \"\"\n    items = 61 items\n    before = none\n"
                            "  node 63 stand.layers\n    items = 24 items\n    area = value\n    layer = value\n"
                            "    leaf_density = value\n    leaf_densities = none\n    crown = value\n"
                            "  node 64 stand.measure\n    items = 55 items\n    crown = value\n";
  const std::string values = "value d2/61.crown \"crown\"\n"
                             "list d2/62.columns column_name 3 name\n  row \"height\"\n"
                             "  row \"crown_base\"\n  row \"crown_radius\"\n"
                             "value d2/63.area 40\nvalue d2/63.layer 0.25\nvalue d2/63.leaf_density 2\n"
                             "value d2/63.crown \"crown\"\nvalue d2/64.crown \"crown\"\n";
  StandBench b("hedge", {{"coll", "24 items"}, {"coll", "62 items"}, {"coll", "63 items"}, {"coll", "64 items"}},
               {{"\nop attr.get 1\n", "\nop aggregate 1\nop attr.get 1\n"},
                {"\nop shape.set_faces 1\n", "\nop shape.set_faces 1\nop stand.layers 1\nop stand.measure 1\n"}},
               nodes, values);
  b.run_ok();
  const Placements shrubs = b.placed(0);
  const Kind kind(static_cast<const Body &>(*shrubs.prototype(0).content().object()));
  double height = 0, base = 0, radius = 0, volume = 0, top = 0;
  for (int i = 0; i < shrubs.size(); i++) {
    height += kind.height * shrubs.scale(i);
    base += kind.crown_base * shrubs.scale(i);
    radius += kind.crown_radius * shrubs.scale(i);
    volume += kind.placed_crown(shrubs.matrix(i));
    top = std::max(top, kind.height * shrubs.scale(i));
  }
  const Collection &all = b.rows(1), &layers = b.rows(2), &boxes = b.rows(3);
  UT_CHECK(value(all, "count", 0) == shrubs.size() && is_close(value(all, "height_sum", 0), height));
  UT_CHECK(is_close(value(all, "crown_base_sum", 0), base) && is_close(value(all, "crown_radius_sum", 0), radius));
  UT_CHECK(is_close(value(all, "height_max", 0), top) && layers.size() == int(std::ceil(top / 0.25)));
  double crown = 0, index = 0;
  for (int i = 0; i < layers.size(); i++) {
    crown += value(layers, "crown", i) * 40 * 0.25;
    index += value(layers, "leaf_area_density", i) * 0.25;
  }
  UT_CHECK(is_close(crown, volume, kNotFlatShrub) && is_close(index, 2 * volume / 40, kNotFlatShrub));
  /* a box stands on a shrub of another size and stays 0.3 m high. It has no crown */
  UT_CHECK(boxes.size() == (shrubs.size() + 9) / 10);
  for (int i = 0; i < boxes.size(); i++) {
    UT_CHECK(is_close(value(boxes, "height", i), 0.3, 1e-3) && value(boxes, "crown_radius", i) == 0);
    UT_CHECK(value(boxes, "crown_base", i) == value(boxes, "height", i));
  }
}

/* ---- For the outcome ---- */

void print_table(const Tile &tile)
{
  const std::map<Hash128, Kind> kinds = kinds_of_stand();
  RecordBench b(tile);
  b.run_ok();
  const double area = area_of(tile);
  const std::vector<Plant> plants = plants_of(b, kinds);
  printf("%s, %.2f ha\n", tile.what, area / 10000);
  const auto print_row = [&](const Collection &rows, int row, const char *what, int species) {
    double basal = 0, volume = 0, leaves = 0, crowns = 0;
    for (const Plant &p : plants) {
      if (species < 0 || p.kind->species == species) {
        const double d = p.numbers.at("trunk_diameter");
        basal += 3.141592653589793 / 4 * d * d;
        volume += p.volume;
        leaves += p.volume * kGiven[p.kind->species].density;
        crowns += p.numbers.at("crown_area");
      }
    }
    const auto of = [&](const char *name) { return value(rows, name, row); };
    printf("  %-6s %6.0f stems, %6.1f/ha, cover %5.3f, height %5.2f sd %4.2f (%5.2f to %5.2f), crown base %4.2f, "
           "diameter %5.3f (%5.3f to %5.3f), basal area %5.2f m2/ha, crown %7.0f m3/ha, leaf area index %5.3f, "
           "under the crowns %5.2f\n",
           what, of("count"), of("stems_per_hectare"), of("crown_cover"), of("height_mean"), of("height_sd"),
           of("height_min"), of("height_max"), of("crown_base_mean"), of("trunk_diameter_mean"),
           of("trunk_diameter_min"), of("trunk_diameter_max"), basal / area * 10000, volume / area * 10000,
           leaves / area, leaves / crowns);
  };
  print_row(b.rows(kStand), 0, "all", -1);
  const int by_name[] = {2, 0, 1};
  for (int row = 0; row < 3; row++) {
    print_row(b.rows(kSpecies), row, kGiven[by_name[row]].species, by_name[row]);
  }
  double index = 0;
  for (int i = 0; i < b.rows(kLayers).size(); i++) {
    const auto of = [&](const char *name) { return value(b.rows(kLayers), name, i); };
    index += of("leaf_area_density");
    printf("  %2.0f to %2.0f m  crown %7.5f  leaves %7.5f  so far %6.4f\n", of("from"), of("to"), of("crown"),
           of("leaf_area_density"), index);
  }
}
void print_kinds()
{
  for (const auto &[hash, k] : kinds_of_stand()) {
    printf("  %-8s height %6.3f, crown from %5.3f, radius %5.3f, %8.3f m3\n", k.name.c_str(), k.height, k.crown_base,
           k.crown_radius, k.crown_below(k.height));
  }
}

} // namespace

int main(int argc, char **argv)
{
  const std::string mode = argc == 2 ? argv[1] : "";
  if (mode == "--table" || mode == "--hashes") {
    if (mode == "--table") {
      print_kinds();
    }
    for (const Tile &tile : kTiles) {
      if (mode == "--table") {
        print_table(tile);
        continue;
      }
      RecordBench b(tile);
      b.run_ok();
      for (const std::string &h : hashes_of(b)) {
        printf("%s\n", h.c_str());
      }
    }
    return ut_test_end();
  }
  if (mode == "--large") {
    test_tile(kTiles[1]);
    return ut_test_end();
  }
  test_tile(kTiles[0]);
  test_hedge();
  return ut_test_end();
}
