#pragma once

/* For the tests of gen/terrain: grids of heights, the surface through them calculated in a second way, graphs with the
 * ops, and functions that read a body of ground. */

#include "proc_building_proof.h"
#include "proc_graph_maker.h"
#include "proc_sizes.h"
#include "shape_saved.h"

#include "ubertopo/gen/terrain/ground_body.h"
#include "ubertopo/topo/validate.h"

#include <functional>

namespace ubertopo::test {

using terrain::Terrain;

/** Heights in metres, row by row from the south. */
struct Heights {
  int rows = 0, columns = 0;
  std::vector<double> z;

  Heights(int rows, int columns, const std::function<double(int row, int column)> &height)
      : rows(rows), columns(columns)
  {
    for (int j = 0; j < rows; j++) {
      for (int i = 0; i < columns; i++) {
        z.push_back(height(j, i));
      }
    }
  }
  double &at(int row, int column)
  {
    return z[size_t(row) * size_t(columns) + size_t(column)];
  }
  /** Beyond the samples they go on in a straight line, along x first. */
  double beyond(int row, int column) const
  {
    const auto in_row = [&](int j) {
      const double *p = &z[size_t(j) * size_t(columns)];
      return column < 0 ? 2 * p[0] - p[1] : column >= columns ? 2 * p[columns - 1] - p[columns - 2] : p[column];
    };
    return row < 0 ? 2 * in_row(0) - in_row(1) : row >= rows ? 2 * in_row(rows - 1) - in_row(rows - 2) : in_row(row);
  }
  GridPtr grid() const
  {
    Vector<double, 1> samples;
    for (const double v : z) {
      samples.append(v);
    }
    string why;
    GridPtr made = Grid::make(rows, columns, std::move(samples), why);
    UT_CHECK(made);
    return made;
  }
};

/** Hills of a few metres, without a function of libm. */
inline double hill(int row, int column)
{
  const auto wave = [](int at, int period) {
    const double t = double(at % period) / period; /* from 0 up to 1 and back */
    return 16 * t * t * (1 - t) * (1 - t);
  };
  return 40 + 6 * wave(column + 3, 17) + 4 * wave(row + 5, 13) + ((7 * column + 5 * row) % 11) / 16.0;
}

/** Smooth hills of 60 m, for samples that are 5 m apart. For measurements: it uses libm. */
inline double wide_hills(int row, int column)
{
  const double x = column * 5.0, y = row * 5.0;
  return 200 + 60 * std::sin(x / 310) * std::cos(y / 270) + 4 * std::sin(x / 41 + y / 67);
}

/** Height and slopes at (x, y) in metres, as two rounds of cubic Hermite curves whose tangents are half the difference
 * of the neighbours. The product writes the same surface with other weights. */
struct Surface {
  double height, along_x, along_y;
};
inline Surface surface_at(const Heights &h, double spacing, double x, double y)
{
  const auto locate = [&](double at, int count, int &cell) {
    const double place = at / spacing + (count - 1) / 2.0;
    cell = std::clamp(int(std::floor(place)), 0, count - 2);
    return place - cell;
  };
  int row = 0, column = 0;
  const double a = locate(x, h.columns, column), b = locate(y, h.rows, row);
  const auto hermite = [](const double p[4], double t, double &slope) {
    const double m0 = (p[2] - p[0]) / 2, m1 = (p[3] - p[1]) / 2, d = p[2] - p[1];
    slope = m0 + t * (2 * (3 * d - 2 * m0 - m1) + t * 3 * (m0 + m1 - 2 * d));
    return p[1] + t * (m0 + t * ((3 * d - 2 * m0 - m1) + t * (m0 + m1 - 2 * d)));
  };
  double heights[4], slopes[4];
  for (int j = 0; j < 4; j++) {
    double p[4];
    for (int i = 0; i < 4; i++) {
      p[i] = h.beyond(row - 1 + j, column - 1 + i);
    }
    heights[j] = hermite(p, a, slopes[j]);
  }
  Surface out;
  double unused = 0;
  out.height = hermite(heights, b, out.along_y);
  out.along_x = hermite(slopes, b, unused) / spacing;
  out.along_y /= spacing;
  return out;
}

inline ObjectPtr terrain_of(const Heights &h, double spacing, int64_t margin)
{
  string why;
  ObjectPtr made = terrain::make_terrain(h.rows, h.columns, h.z.data(), spacing, margin, why);
  if (!made) {
    fprintf(stderr, "no terrain: %s\n", why.c_str());
    UT_CHECK(false);
    exit(1);
  }
  return made;
}

/* ---- Graphs ---- */

/** What the inputs of the two ops get. */
struct GroundOptions {
  double spacing = 5;
  int64_t margin = 0, block = 4;
  const char *material = "grass";
  double depth = 20;
  const char *earth = "earth";
};

inline Value heights_value(const Heights &h, const OpTable &table = product_table())
{
  return grid_value(table.find_type(terrain::kHeightGridType), h.grid());
}
inline std::string add_terrain(DefMaker &d, const Heights &h, const GroundOptions &o)
{
  return d.add("terrain.grid",
               {{"heights", heights_value(h)}, {"spacing", number(o.spacing)}, {"margin", whole(o.margin)}});
}
inline std::string add_ground(DefMaker &d, const std::string &ground, const GroundOptions &o)
{
  return d.add("terrain.body", {{"terrain", ground},
                                {"block", whole(o.block)},
                                {"material", text_value(o.material)},
                                {"depth", number(o.depth)},
                                {"earth", text_value(o.earth)}});
}

/** The outputs 0, the terrain, and 1, its body. The nodes are 1 and 2 of the definition d1. */
struct GroundBench : Bench {
  GroundBench(const Heights &h, const GroundOptions &o)
  {
    table = &product_table();
    options.tier = RunTier::Strict;
    DefMaker d(*table, "d1");
    const std::string ground = add_terrain(d, h, o);
    d.out("terrain", ground);
    d.out("body", add_ground(d, ground, o));
    use_defs(*this, {&d});
  }
  void heights(const Heights &h)
  {
    set("d1", 1, heights_value(h));
  }
  const Terrain &terrain() const
  {
    return static_cast<const Terrain &>(*r.outputs[0].object());
  }
  const Body &body() const
  {
    return static_cast<const Body &>(*r.outputs[1].object());
  }
};

/* ---- Bodies ---- */

/** How many faces have each class: `16 terrain 1 terrain_bottom 4 terrain_side`. */
inline std::string classes_of(const Body &body)
{
  std::map<std::string, int> count;
  const auto &names = *topo::attr::find<shape::FaceClassName>(body.k.faces.group());
  for (uint32_t f = 0; f < body.k.faces.live_count(); f++) {
    count[body.classes[int(names[f])].c_str()]++;
  }
  std::string out;
  for (const auto &[name, n] : count) {
    out += (out.empty() ? "" : " ") + std::to_string(n) + " " + name;
  }
  return out;
}

/** The full check, and one closed and solid space beside the outside. */
inline bool is_good_ground(const Body &body)
{
  const topo::ValidationReport report = topo::validate(body.k, topo::ValidateLevel::Global);
  if (!report.ok()) {
    report.print(stderr);
  }
  return report.ok() && body.k.regions.live_count() == 2 &&
         topo::occupancy(body.k, topo::RegionRef(1)) == topo::Occupancy::Solid;
}

/** All ids that the body has, those of vertices, faces and its space. */
inline std::set<PersistentId> ids_of(const Object &body)
{
  const SavedForm form(shape::kBodyType, product_table());
  const IdList list = listed_ids(form.fns, body);
  std::set<PersistentId> out;
  for (const PersistentId &id : list.elements) {
    out.insert(id);
  }
  for (const PersistentId &id : list.mentions) {
    out.insert(id);
  }
  return out;
}

/** Of a value, and of its saved form. */
inline std::array<std::string, 2> hashes_of(const Object &v, const char *type)
{
  const SavedForm form(type, product_table());
  Hasher128 h(ident::tag::TestOnly);
  h.str(form.bytes(v));
  return {hash_text(form.hash(v)), hash_text(h.finish())};
}

} // namespace ubertopo::test
