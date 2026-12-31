/* The graph data/proc/lake_and_river.* (docs/plans/2026-12-30-water/stage-4-example.md), without coredcc: its texts and
 * hashes, its bodies, and what stands where in what a host draws, as it is and after small changes of its inputs. */

#include "support/lake_and_river.h"
#include "support/proc_curved_street.h"
#include "support/shape_curved.h"

#include "litestl/util/task.h"

#include <map>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/** The highest triangle over a place, as top_at() finds it, but quick for many places. */
class Drawn {
public:
  explicit Drawn(shape::PlacedMesh m) : mesh_(std::move(m))
  {
    for (size_t p = 0; p < mesh_.parts.size(); p++) {
      for (uint32_t i = mesh_.parts[int(p)].first_index; i < mesh_.index_end(p); i += 3) {
        const float *a = corner(i), *b = corner(i + 1), *c = corner(i + 2);
        const auto [low_x, high_x] = std::minmax({a[0], b[0], c[0]});
        const auto [low_y, high_y] = std::minmax({a[1], b[1], c[1]});
        for (int x = cell(low_x); x <= cell(high_x); x++) {
          for (int y = cell(low_y); y <= cell(high_y); y++) {
            cells_[{x, y}].push_back({i, int(p)});
          }
        }
      }
    }
  }
  OnTop at(double x, double y) const
  {
    OnTop out;
    const auto found = cells_.find({cell(x), cell(y)});
    if (found == cells_.end()) {
      return out;
    }
    for (const auto &[i, part] : found->second) {
      const float *v[3] = {corner(i), corner(i + 1), corner(i + 2)};
      const auto area = [&](const float *a, const float *b) {
        return (double(b[0]) - a[0]) * (y - a[1]) - (double(b[1]) - a[1]) * (x - a[0]);
      };
      const double w[3] = {area(v[1], v[2]), area(v[2], v[0]), area(v[0], v[1])}, all = w[0] + w[1] + w[2];
      if (w[0] < 0 || w[1] < 0 || w[2] < 0 || all <= 0) {
        continue;
      }
      const double z = (w[0] * v[0][2] + w[1] * v[1][2] + w[2] * v[2][2]) / all;
      if (z > out.z) {
        out = {z, material(part)};
      }
    }
    return out;
  }
  /** Calls @p use with each corner of the triangles with this material. */
  template <class F> void corners(const std::string &of, F &&use) const
  {
    for (size_t p = 0; p < mesh_.parts.size(); p++) {
      for (uint32_t i = mesh_.parts[int(p)].first_index; material(int(p)) == of && i < mesh_.index_end(p); i++) {
        use(corner(i));
      }
    }
  }

private:
  static int cell(double at)
  {
    return int(std::floor(at / 4));
  }
  const float *corner(uint32_t index) const
  {
    return mesh_.positions.data() + 3 * size_t(mesh_.indices[int(index)]);
  }
  std::string material(int part) const
  {
    return mesh_.materials[int(mesh_.parts[part].material)].c_str();
  }

  shape::PlacedMesh mesh_;
  std::map<std::pair<int, int>, std::vector<std::pair<uint32_t, int>>> cells_;
};

struct LakeBench : TileBench {
  LakeBench() : TileBench("lake_and_river")
  {
    heights(lake_heights());
  }
  const Body &body(int output) const
  {
    return static_cast<const Body &>(*placed(output).prototype(0).content().object());
  }
  ObjectPtr shared_body(int output) const
  {
    return placed(output).prototype(0).content().shared_object();
  }
  int trees() const
  {
    return rows(lake::kTreeRows).size();
  }
  double lake_number(const char *column) const
  {
    UT_CHECK(rows(lake::kLakes).size() == 1);
    return rows(lake::kLakes).find(column)->number(0);
  }
};

/* ---- The texts ---- */

void test_texts()
{
  const std::string graph = read_file("lake_and_river.graph.txt"), values = read_file("lake_and_river.values.txt");
  LakeBench b;
  UT_CHECK(view(write_graph(b.program, *b.table, b.layout).text) == graph);
  UT_CHECK(view(write_values(b.program, *b.table, b.layout, b.values, hash_graph_text(graph))) == values);
  for (const int threads : {1, 3, 16}) {
    const litestl::task::ScopedBandCount bands(threads);
    b.cache.clear();
    b.run_ok();
    UT_CHECK(is_text(output_hashes(b.r), read_file("lake_and_river.expected.txt").c_str()));
  }
}

/* ---- What stands where ---- */

/* Each tree stands on grass above the water and has its room, and the road is dry. */
void check_places(const char *what, const LakeBench &b)
{
  const Drawn tile(mesh_of(b.shared_body(lake::kTile))), water(mesh_of(b.shared_body(lake::kWaterBody)));
  double off = 0, nearest = 1e30, road = 1e30;
  const Cells &frames = *b.rows(lake::kTreeRows).find("frame");
  for (int i = 0; i < b.trees(); i++) {
    const double x = frames.number(i, 0), y = frames.number(i, 1), z = frames.number(i, 2);
    const OnTop ground = tile.at(x, y);
    UT_CHECK(ground.material == "grass");
    UT_CHECK(water.at(x, y).z < std::min(z, ground.z));
    off = std::max(off, std::fabs(ground.z - z));
    for (int j = 0; j < i; j++) {
      nearest = std::min(nearest, std::hypot(x - frames.number(j, 0), y - frames.number(j, 1)));
    }
  }
  for (const char *material : {"asphalt", "gravel"}) {
    tile.corners(material, [&](const float *p) { road = std::min(road, p[2] - water.at(p[0], p[1]).z); });
  }
  printf("  %-20s %3d trees, up to %.2f m off the drawn ground, the road %.2f m above the water\n", what, b.trees(), off,
         road);
  /* the trunks begin 0.3 m below their places. The road's slab crosses the water, so it isn't dry by chance. */
  UT_CHECK(off < 0.3 && road > 0.5 && road < 2);
  UT_CHECK(b.trees() < 2 || nearest >= 10);
}

void test_as_it_is()
{
  LakeBench b;
  b.run_ok();
  UT_CHECK(b.trees() == 293);
  UT_CHECK(std::fabs(b.lake_number("area") - 6747) < 1 && std::fabs(b.lake_number("volume") - 10920) < 1);
  UT_CHECK(std::fabs(b.lake_number("deepest") - 2.85) < 0.01);
  const Body &tile = b.body(lake::kTile), &water = b.body(lake::kWaterBody);
  UT_CHECK(is_text(classes_text(faces_of(tile.k, tile)),
                   "44 lane 44 shoulder 44 slope 345 terrain 1 terrain_bottom 4 terrain_side"));
  UT_CHECK(is_text(classes_text(faces_of(water.k, water)), "51 water 51 water_bed 1207 water_side"));
  UT_CHECK(passes_body_check(tile) && passes_body_check(water));
  check_places("as it is", b);
}

/* ---- Other values ---- */

Value turn_points(std::initializer_list<std::array<double, 3>> points)
{
  std::vector<std::vector<Value>> rows;
  for (const auto &[x, y, radius] : points) {
    const std::string key(1, char('a' + rows.size()));
    rows.push_back({text_value(key.c_str()), number(x), number(y), number(radius), number(0)});
  }
  return product_list(shape::kBendPointType, rows);
}

void test_changes()
{
  LakeBench b;
  b.run_ok();
  const double area = b.lake_number("area");
  b.give(lake::kWater, lake::kLevel, number(39));
  b.run_ok();
  check_places("a lower lake", b);
  UT_CHECK(b.lake_number("area") < area - 500);
  b.give(lake::kWater, lake::kLevel, number(40));
  b.run_ok();
  check_places("a higher lake", b);
  UT_CHECK(b.lake_number("area") > area + 500);

  b.give(lake::kWater, lake::kLevel, number(39.5));
  b.param(lake::kRiver, "points", turn_points({{-260, 55, 0}, {-150, 45, 60}, {-45, -5, 60}, {45, -30, 0}}));
  b.param(lake::kRoad, "points", turn_points({{-130, -240, 0}, {-90, -60, 120}, {-90, 90, 120}, {-30, 240, 0}}));
  b.run_ok();
  check_places("another river, road", b);

  /* the number of trees changes nothing else */
  b.give(lake::kPlaces, lake::kCount, whole(100));
  b.run_ok();
  UT_CHECK(b.trees() > 60 && b.trees() < 100);
  UT_CHECK(b.runs("terrain.body") == 0 && b.runs("water.body") == 0 && b.runs("corridor.fit") == 0);
  b.give(lake::kPlaces, lake::kCount, whole(0));
  b.run_ok();
  UT_CHECK(b.trees() == 0);
}

/* What a person may well try, and what the graph says then. */
void test_refused()
{
  LakeBench b;
  b.give(lake::kWater, lake::kLevel, number(43));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "runs out over the edge of the tile. It stays inside up to a level of 42.12 m"));
  b.give(lake::kWater, lake::kLevel, number(39.5));
  b.param(lake::kRiver, "points", turn_points({{-260, 55, 0}, {-150, 45, 60}, {-60, -5, 60}, {5, -30, 0}}));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "inside the tile and not in a lake"));
}

} // namespace

int main()
{
  test_texts();
  test_as_it_is();
  test_changes();
  test_refused();
  return ut_test_end();
}
