#include "ubertopo/shape/scatter/plant_size.h"

#include "ubertopo/shape/units.h"
#include "ubertopo/topo/tess_cache.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using topo::FaceRef;

/* ---- Heights and radius ---- */

/* By name in Body::classes; one that no face has if there is no such class. */
static uint32_t class_number(const Body &body, std::string_view name)
{
  uint32_t at = 0;
  while (at < uint32_t(body.classes.size()) && std::string_view(body.classes[at].c_str()) != name) {
    at++;
  }
  return at;
}

namespace {

/* In steps of the grid. */
struct Extent {
  bool any = false;
  int64_t low = 0, high = 0;
  int64_t radius_squared = 0;

  void add(const geom::Point<geom::Lattice> &p)
  {
    const int64_t x = p[0].raw, y = p[1].raw, z = p[2].raw;
    low = any ? std::min(low, z) : z;
    high = any ? std::max(high, z) : z;
    radius_squared = std::max(radius_squared, x * x + y * y);
    any = true;
  }
};

} // namespace

/* False, with a reason, if a face is curved: its corners don't tell how high it is. */
static bool find_extents(const Body &body, std::string_view crown_class, Extent &all, Extent &crown, string &why)
{
  const auto &k = body.k;
  const auto *classes = topo::attr::find<FaceClassName>(k.faces.group());
  const uint32_t wanted = class_number(body, crown_class);
  bool curved = false;
  k.verts.for_each_live([&](uint32_t v) { all.add(k.pos(topo::VertRef(v))); });
  k.faces.for_each_live([&](uint32_t row) {
    const FaceRef f(row);
    const bool in_crown = classes && (*classes)[f.i] == wanted;
    curved = curved || !k.faces.get<".f.surface">()[f.i].none();
    k.for_each_loop(f, [&](topo::LoopRef l) {
      k.for_each_coedge(l, [&](topo::CoedgeRef c) {
        curved = curved || !k.edges.get<".e.curve">()[k.edge_of(c).i].none();
        if (in_crown) {
          crown.add(k.pos(k.start_vert(c)));
        }
      });
    });
  });
  if (curved) {
    why = "has curved faces, which can't be measured";
  }
  return !curved;
}

bool measure_plant(const Body &body, std::string_view crown_class, PlantSize &out, string &why)
{
  Extent all, crown;
  if (!find_extents(body, crown_class, all, crown, why)) {
    return false;
  }
  out.height = double(all.high) * kStep;
  out.crown_base = crown.any ? double(crown.low) * kStep : out.height;
  out.crown_radius = std::sqrt(double(crown.radius_squared)) * kStep;
  return true;
}

/* ---- The volume below a height ---- */

namespace {

/* A triangle of the surface. Heights are in steps, and going up. */
struct Slope {
  int64_t low, middle, high;
  /* twice what the triangle covers in plan, above 0 if the inside of the body is above it */
  int64_t covers;
};

} // namespace

static Slope slope_of(const geom::Point<geom::Lattice> &a, const geom::Point<geom::Lattice> &b,
                      const geom::Point<geom::Lattice> &c, int outward)
{
  int64_t z[3] = {a[2].raw, b[2].raw, c[2].raw};
  std::sort(z, z + 3);
  const int64_t area = (b[0].raw - a[0].raw) * (c[1].raw - a[1].raw) - (b[1].raw - a[1].raw) * (c[0].raw - a[0].raw);
  return Slope{z[0], z[1], z[2], -area * outward};
}

/* The triangles between the body and the outside that aren't upright. */
static bool find_slopes(const Body &body, Vector<Slope> &out, string &why)
{
  const auto &k = body.k;
  topo::TessCache<geom::Lattice> triangles;
  triangles.build(k);
  bool open = false, flat = true;
  k.faces.for_each_live([&](uint32_t row) {
    const FaceRef f(row);
    const bool inside[2] = {k.region(f, 0).i != 0, k.region(f, 1).i != 0};
    open = open || (!inside[0] && !inside[1]);
    if (inside[0] == inside[1]) {
      return;
    }
    const topo::TessFace<geom::Lattice> face = triangles.face(f.i);
    if (face.status != topo::TessFaceStatus::Ok) {
      flat = false;
      return;
    }
    for (const geom::Triangle &t : face.tris) {
      const Slope slope = slope_of(face.pts[t[0]], face.pts[t[1]], face.pts[t[2]], inside[0] ? -1 : 1);
      if (slope.covers != 0) {
        out.append(slope);
      }
    }
  });
  if (open || !flat) {
    why = open ? "isn't closed, so its crown has no volume" : "has a face that can't be divided into triangles";
  }
  return !open && flat;
}

/* The part of a triangle's plan that is below z, divided by the whole, is 0 below its lowest corner and 1 above its
 * highest one. Between them it is
 *   (z - low)^2 / ((middle - low) (high - low))          up to the middle corner,
 *   1 - (high - z)^2 / ((high - low) (high - middle))    above it.
 * The cross-section of the body at z is the sum of those parts, each times what its triangle covers: the plan of the
 * faces below z that have the inside above them, less the plan of those that have it below them. The volume is its
 * integral over z. */
bool CrownVolume::measure(const Body &body, std::string_view crown_class, CrownVolume &out, string &why)
{
  Extent all, crown;
  if (!find_extents(body, crown_class, all, crown, why)) {
    return false;
  }
  out = CrownVolume();
  out.height_ = double(all.high) * kStep;
  if (!crown.any) {
    return true;
  }
  Vector<Slope> slopes;
  if (!find_slopes(body, slopes, why)) {
    return false;
  }
  Vector<int64_t> heights;
  heights.append(crown.low);
  for (const Slope &s : slopes) {
    for (const int64_t z : {s.low, s.middle, s.high}) {
      if (z > crown.low) {
        heights.append(z);
      }
    }
  }
  std::sort(heights.data(), heights.data() + heights.size());
  heights.resize(size_t(std::unique(heights.data(), heights.data() + heights.size()) - heights.data()));

  /* The cross-section from each height up to the next: a[0] + a[1] t + a[2] t^2. In steps, and twice as large. */
  const int count = int(heights.size());
  struct Section {
    double a[3] = {0, 0, 0};
    /* what the triangles cover that end at this height */
    double ended = 0;
  };
  Vector<Section> sections;
  sections.resize(size_t(count));
  const auto place_of = [&](int64_t z) {
    return int(std::lower_bound(heights.data(), heights.data() + count, z) - heights.data());
  };
  for (const Slope &s : slopes) {
    const double covers = double(s.covers);
    const int end = place_of(s.high);
    sections[end].ended += covers;
    for (int i = place_of(s.low); i < end; i++) {
      double *a = sections[i].a;
      if (heights[i] < s.middle) {
        const double scale = covers / (double(s.middle - s.low) * double(s.high - s.low));
        const double from_low = double(heights[i] - s.low);
        a[0] += scale * from_low * from_low;
        a[1] += scale * 2 * from_low;
        a[2] += scale;
      }
      else {
        const double scale = covers / (double(s.high - s.low) * double(s.high - s.middle));
        const double to_high = double(s.high - heights[i]);
        a[0] += covers - scale * to_high * to_high;
        a[1] += scale * 2 * to_high;
        a[2] -= scale;
      }
    }
  }
  double volume = 0, ended = 0;
  for (int i = 0; i < count; i++) {
    const Section &s = sections[i];
    ended += s.ended;
    Piece piece;
    piece.from = double(heights[i]) * kStep;
    piece.c[0] = volume;
    if (i + 1 < count) {
      piece.c[1] = (s.a[0] + ended) / 2 * (kStep * kStep);
      piece.c[2] = s.a[1] / 4 * kStep;
      piece.c[3] = s.a[2] / 6;
      const double t = double(heights[i + 1] - heights[i]) * kStep;
      volume = piece.c[0] + t * (piece.c[1] + t * (piece.c[2] + t * piece.c[3]));
    }
    out.pieces_.append(piece);
  }
  return true;
}

Vector<double, 1> CrownVolume::numbers() const
{
  Vector<double, 1> out;
  out.append(height_);
  for (const Piece &p : pieces_) {
    out.append(p.from);
    for (const double c : p.c) {
      out.append(c);
    }
  }
  return out;
}

CrownVolume CrownVolume::from_numbers(const Vector<double, 1> &numbers)
{
  CrownVolume out;
  out.height_ = numbers[0];
  for (int i = 1; i + 5 <= int(numbers.size()); i += 5) {
    out.pieces_.append(Piece{numbers[i], {numbers[i + 1], numbers[i + 2], numbers[i + 3], numbers[i + 4]}});
  }
  return out;
}

} // namespace ubertopo::shape
