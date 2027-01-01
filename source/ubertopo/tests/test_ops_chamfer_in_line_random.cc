/* ops::chamfer on random bodies with vertices in the middle of a straight edge: convex and concave edges with up to four
 * parts, with edges that divide the faces on both sides, any selection of parts, and equal, uneven and crossing distances.
 * checked() compares each result with the rules for side A and for the followed face. Every refusal has to have a reason.
 *
 *   test_ops_chamfer_in_line_random [--long] [--seed n] [--count n] [--type name] [--verbose] */

#include <cstdlib>
#include <cstring>

#include "support/chamfer_run.h"
#include "ubertopo/ops/chamfer/corner_log.h"

using namespace chamfer_test;
using geom::Lattice;
using ops::ChamferCornerStyle;

namespace {

bool g_verbose = false;
/* what happened, and the first seeds */
std::map<std::string, std::pair<int, std::vector<uint32_t>>> g_seen;

double between(std::mt19937 &rng, double a, double b)
{
  return a + (b - a) * double(rng()) / 4294967296.0;
}

/* A prism whose edge at the origin has vertices in the middle. That edge is upright, also if the top is larger or smaller
 * than the bottom, or slanted. */
struct LineBody {
  Shape shape;
  std::vector<D3> line; /* its vertices, from the bottom to the top */
  D3 into[2];           /* along the bottom, from the line into the face on each side */
  struct Divider {
    size_t from;  /* its vertex, an index of `line` */
    double slope; /* how far it rises per unit away from the line */
  };
  std::vector<Divider> dividers[2]; /* on each side */
};

constexpr double kHeight = 10;

LineBody random_body(std::mt19937 &rng)
{
  const auto in = [&](double a, double b) { return between(rng, a, b); };
  using Polygon = std::vector<std::array<double, 2>>;
  Polygon p;
  const int kind = int(rng() % 3);
  switch (kind) {
    case 0:
      p = {{0, 0}, {in(5, 8), in(-2, 2)}, {in(5, 8), in(5, 8)}, {in(-2, 2), in(5, 8)}};
      break;
    case 1: /* sharp or blunt */
      p = {{0, 0}, {in(4, 5), in(-4, 1)}, {9, 9}, {in(-4, 1), in(4, 5)}};
      break;
    default: /* concave at the line */
      p = {{0, 0}, {in(-2, 2), 6}, {-8, 6}, {-8, -8}, {6, -8}, {6, in(-2, 2)}};
      break;
  }
  const int top = int(rng() % 3);
  const double taper = top == 0 ? in(0.7, 1.3) : 1;
  LineBody out;
  out.shape = prism(p, kHeight, taper);
  /* how far the top rises along both sides, per unit; then the contact line on a side is longer than the last part */
  double rise[2] = {0, 0};
  if (top == 1) {
    const double most = kind == 2 ? 0.4 : 1.2;
    rise[0] = in(-0.4, most), rise[1] = rng() % 2 ? 0 : in(-0.4, most);
    const std::array<double, 2> a = p[1], b = p.back();
    const double ha = rise[0] * std::hypot(a[0], a[1]), hb = rise[1] * std::hypot(b[0], b[1]);
    const double det = a[0] * b[1] - a[1] * b[0];
    const double x = (ha * b[1] - hb * a[1]) / det, y = (a[0] * hb - b[0] * ha) / det;
    /* if the angle at the line is nearly 180 degrees, such a top can be very steep elsewhere */
    const bool good = std::all_of(p.begin(), p.end(), [&](const std::array<double, 2> &q) {
      return std::fabs(x * q[0] + y * q[1]) < 0.9 * kHeight;
    });
    for (D3 &v : out.shape.verts) {
      if (good && v[2] == kHeight) {
        v[2] += x * v[0] + y * v[1];
      }
    }
    if (!good) {
      rise[0] = rise[1] = 0;
    }
  }
  const D3 bottom[2] = {{p[1][0], p[1][1], 0}, {p.back()[0], p.back()[1], 0}};
  std::vector<double> heights;
  for (size_t n = 1 + rng() % 3; heights.size() < n;) {
    /* one part in three is short */
    const double z = heights.empty() || rng() % 3 ? in(1.5, 9.6) : heights.back() + in(0.4, 1.5);
    if (z < 9.61 && std::all_of(heights.begin(), heights.end(), [&](double h) { return std::fabs(z - h) > 0.35; })) {
      heights.push_back(z);
    }
  }
  std::sort(heights.begin(), heights.end());
  out.line.push_back({0, 0, 0});
  for (const double z : heights) {
    out.line.push_back({0, 0, z});
    insert(out.shape, out.line.back());
  }
  out.line.push_back({0, 0, kHeight});
  for (int side = 0; side < 2; side++) {
    out.into[side] = unit(bottom[side]);
    const auto far = [&](double z) {
      const double f = 1 + (taper - 1) * z / kHeight;
      return D3{bottom[side][0] * f, bottom[side][1] * f, z};
    };
    double last = 0.3;
    const double end = kHeight + std::min(0.0, rise[side] * len(bottom[side]));
    for (size_t i = 0; i < heights.size(); i++) {
      const double h = heights[i];
      for (size_t n = rng() % 3; n > 0; n--) {
        const double width = len(bottom[side]);
        const double kinds[] = {h, h + in(-0.002, 0.002), h + in(-0.1, 0.1), h + width, h - width, in(last, end), in(last, h + 2)};
        const double z = kinds[rng() % 7];
        /* the dividing edges don't cross */
        if (z > last + 0.4 && z < end - 0.3) {
          UT_CHECK(cut(out.shape, out.line[i + 1], far(z)));
          const D3 to = far(z);
          out.dividers[side].push_back({i + 1, (z - h) / std::hypot(to[0], to[1])});
          last = z;
        }
      }
    }
  }
  return out;
}

/* What the chamfers of one part are, on the two sides of the line. */
using Wide = std::array<double, 2>;

/* Whether both chamfers at a vertex are wider than the other one on one side, by more than @p much. */
bool cross_by(const Wide &a, const Wide &b, double much)
{
  const double one = a[0] - b[0], two = a[1] - b[1];
  return one * two < 0 && std::min(std::fabs(one), std::fabs(two)) > much;
}

/* The width of the end face between two chamfers at its narrow end. The normals of the two sides are @p n and @p m. */
double narrow_step(const Wide &a, const Wide &b, const D3 &n, const D3 &m)
{
  const double sine = len(cross(unit(n), unit(m))), cosine = -dot(unit(n), unit(m));
  const double chord = std::sqrt(a[0] * a[0] + a[1] * a[1] - 2 * a[0] * a[1] * cosine);
  const double one = std::fabs(a[0] - b[0]) * a[1] * sine / chord, two = std::fabs(a[1] - b[1]) * a[0] * sine / chord;
  return one == 0 || two == 0 ? std::max(one, two) : std::min(one, two);
}

/* Whether the chamfer of the part from vertex @p i of the line runs over an edge on one of the faces that isn't its own: one
 * that starts at another vertex, or at one of its ends and gets past the other one. No chamfer can be made there. */
bool runs_over(const LineBody &line, size_t i, const Wide &wide)
{
  for (int s = 0; s < 2; s++) {
    for (const LineBody::Divider &d : line.dividers[s]) {
      const double z = line.line[d.from][2] + d.slope * wide[size_t(s)];
      if (d.from <= i ? z > line.line[d.from == i ? i + 1 : i][2] - 0.01 : z < line.line[d.from == i + 1 ? i : i + 1][2] + 0.01) {
        return true;
      }
    }
  }
  return false;
}

template <geom::CoordType C> void one(uint32_t seed)
{
  std::mt19937 rng(seed);
  const auto in = [&](double a, double b) { return between(rng, a, b); };
  const LineBody line = random_body(rng);
  BuildHow how;
  how.projectable = true;
  how.map = turned(rng() % 4 ? in(0.1, 6) : 0);
  Body<C> b(line.shape, how);
  UT_CHECK(b.built);
  if (!b.built) {
    return;
  }
  const size_t parts = line.line.size() - 1;
  std::vector<EdgeRef> edges;
  for (size_t i = 0; i < parts; i++) {
    edges.push_back(b.edge(how.map(line.line[i]), how.map(line.line[i + 1])));
    UT_CHECK(edges.back());
  }
  const auto side_of = [&](PersistentId edge, PersistentId face) { /* 0 or 1, as in LineBody::into */
    const D3 dir = into_face(shape_of<C>(b.k, b.face(face)), picture<C>(b.k).edges.at(edge)).dir;
    const D3 to[2] = {sub(how.map(line.into[0]), how.map({0, 0, 0})), sub(how.map(line.into[1]), how.map({0, 0, 0}))};
    return dot(dir, to[0]) > dot(dir, to[1]) ? 0 : 1;
  };

  /* the parts that are chamfered, and how */
  const char *names[] = {"equal", "one part's distances", "nested", "any", "crossing"};
  const int mode = int(rng() % 5);
  const double most = rng() % 3 ? 0.6 : 1.6;
  const double a = in(0.1, most), d = rng() % 2 ? a : in(0.1, most);
  std::vector<ChamferEdge> input;
  uint32_t set = 0;
  while (set == 0) {
    set = rng() % 2 ? (1u << parts) - 1 : rng() % (1u << parts);
  }
  const bool name_all = mode >= 2;
  for (size_t i = 0; i < parts; i++) {
    if (!(set >> i & 1)) {
      continue;
    }
    ChamferEdge e = b.input({edges[i]}, a, d)[0];
    double f[2] = {1, 1};
    if (mode == 2) {
      f[0] = 1 + 0.15 * double(i);
      f[1] = rng() % 2 ? 1 : f[0];
    }
    else if (mode == 3) {
      f[0] = in(0.5, 1.5), f[1] = in(0.5, 1.5);
    }
    else if (mode == 4) {
      /* some cross by less than a step of the lattice */
      const double little = rng() % 4 ? 0.2 : 1e-4;
      f[0] = 1 + little * double(i), f[1] = 1 / f[0];
    }
    for (int s = 0; s < 2; s++) {
      e.distance[s] *= f[s];
    }
    if (name_all || (mode == 1 && rng() % 3 == 0)) {
      const PersistentId id = b.k.edge_id(edges[i]);
      b.k.for_each_radial(edges[i], [&](topo::CoedgeRef c) {
        const FaceRef face = b.k.face_of(c);
        e.side_a = side_of(id, b.k.face_id(face)) == 0 ? face : e.side_a;
      });
    }
    input.push_back(e);
  }
  if (rng() % 4 == 0) {
    /* other edges as well, but none that divides a face */
    const Picture p = picture<C>(b.k);
    for (const EdgeRef e : b.all_edges()) {
      const EdgeShape &shape = p.edges.at(b.k.edge_id(e));
      const D3 n = unit(p.faces.at(shape.faces[0]).normal), m = unit(p.faces.at(shape.faces[1]).normal);
      if (std::find(edges.begin(), edges.end(), e) == edges.end() && len(cross(n, m)) > 0.1 && rng() % 3 == 0) {
        input.push_back(b.input({e}, a)[0]);
      }
    }
  }
  b.style = ChamferCornerStyle(rng() % 4);

  /* side A by the rules, to see which distances cross */
  const Picture before = picture<C>(b.k);
  std::vector<PersistentId> ids, side_a;
  for (const ChamferEdge &e : input) {
    ids.push_back(b.k.edge_id(e.edge));
    side_a.push_back(e.side_a ? b.k.face_id(e.side_a) : ident::kNoId);
  }
  const Expected<C> rules(before, input, ids, side_a, Doubt::SamePlane);
  std::map<PersistentId, Wide> wide;
  for (size_t i = 0; i < input.size(); i++) {
    const int s = side_of(ids[i], rules.of(ids[i]).side_a);
    wide[ids[i]] = {input[i].distance[s], input[i].distance[1 - s]};
  }
  /* The vertices where distances cross. If it is by less than rounding, they count as equal. How much that is depends on the
   * line's size, so there are cases that can be refused but needn't be. */
  std::set<PersistentId> crossing, perhaps;
  /* The operator can't see that a triangle or another exactly flat face was rounded. If rounding has bent such a line, it can
   * take more than two planes for the line's two, and may then find no way. */
  bool doubt = false;
  /* An end face so narrow that rounding decides whether there is one. */
  bool narrow = false;
  const Fans fans(before);
  const Expected<C> two_planes(before, input, ids, side_a, Doubt::TwoPlanes);
  std::map<size_t, Wide> wide_parts;
  for (size_t i = 0; i < parts; i++) {
    if (const auto it = wide.find(b.k.edge_id(edges[i])); it != wide.end()) {
      wide_parts[i] = it->second;
    }
  }
  for (size_t i = 0; i + 1 < parts; i++) {
    const PersistentId v = b.k.vert_id(b.vert(how.map(line.line[i + 1])));
    const Fan &fan = fans.with(v, b.k.edge_id(edges[i]));
    doubt = doubt || rules.in_straight_edge(v, fan) != two_planes.in_straight_edge(v, fan);
    const auto x = wide.find(b.k.edge_id(edges[i])), y = wide.find(b.k.edge_id(edges[i + 1]));
    if (x != wide.end() && y != wide.end()) {
      const std::vector<PersistentId> &two = before.edges.at(b.k.edge_id(edges[i])).faces;
      const std::pair<D3, D3> at = {before.faces.at(two[0]).normal, before.faces.at(two[1]).normal};
      const double step = std::is_same_v<C, Lattice> ? 1 : std::is_same_v<C, float> ? 3e-5 : 1e-8;
      if (cross_by(x->second, y->second, step)) {
        crossing.insert(v);
      }
      const double width = narrow_step(x->second, y->second, at.first, at.second);
      narrow = narrow || (width > 0 && width < 2 * step);
      if (cross_by(x->second, y->second, 0)) {
        perhaps.insert(v);
      }
    }
  }

  const PersistentId h0 = content_hash(b.k);
  const std::string what = "seed " + std::to_string(seed);
  const auto r = checked<C>(b, input, what.c_str());
  std::string kind = std::string(names[mode]) + ": " + ops::chamfer_refusal_name(r.refusal);
  if (r.refusal != ChamferRefusal::None) {
    kind += " (" + r.message + ")";
  }
  const auto bad = [&](const std::string &text) {
    fprintf(stderr, "  seed %u: %s, but %s\n", seed, kind.c_str(), text.c_str());
    UT_CHECK(false);
  };
  const auto check_edit = [&](double factor) {
    bool found = doubt || narrow || input.size() != wide_parts.size(); /* other edges can be too close as well */
    for (const auto &[i, w] : wide_parts) {
      found = found || runs_over(line, i, {w[0] * factor / unit_of<C>(), w[1] * factor / unit_of<C>()});
    }
    if (!found) {
      bad("no chamfer runs over an edge");
    }
  };
  const auto again = [&](double factor) {
    while (!(content_hash(b.k) == h0) && b.ed->undo() == EditCode::Ok) {
    }
    std::vector<ChamferEdge> scaled = input;
    for (ChamferEdge &e : scaled) {
      e.distance[0] *= factor;
      e.distance[1] *= factor;
    }
    return checked<C>(b, scaled, what.c_str());
  };
  if (r.refusal == ChamferRefusal::EdgesInLine) {
    if (!(r.issue.kind == ident::ElemKind::Vertex) || !perhaps.count(r.issue.id) ||
        (!doubt && !crossing.empty() && *crossing.begin() < r.issue.id))
    {
      bad("another vertex is the first where distances cross, or none");
    }
  }
  else if (!crossing.empty() && !doubt) {
    bad("distances cross");
  }
  else if (r.refusal == ChamferRefusal::TooLong && !doubt) {
    const auto below = again(0.998 * r.scale), above = again(1.02 * r.scale);
    if (below.refusal == ChamferRefusal::TooLong || above.refusal != ChamferRefusal::TooLong) {
      bad("just below the scale it is " + std::string(ops::chamfer_refusal_name(below.refusal)) + ", and just above it " +
          ops::chamfer_refusal_name(above.refusal));
    }
    if (below.refusal == ChamferRefusal::Edit) {
      check_edit(0.998 * r.scale);
    }
    if (below.refusal != ChamferRefusal::None) {
      kind += ", smaller: " + std::string(ops::chamfer_refusal_name(below.refusal));
    }
  }
  else if (r.refusal == ChamferRefusal::Edit) {
    check_edit(1);
  }
  else if (r.refusal != ChamferRefusal::None && !doubt && !(r.refusal == ChamferRefusal::NoWay && narrow)) {
    bad("nothing explains it");
  }
  if (doubt) {
    kind += ", more than two planes?";
  }
  if (!perhaps.empty() && crossing.empty()) {
    kind += ", nearly crossing";
  }
  auto &[count, seeds] = g_seen[kind];
  count++;
  if (seeds.size() < 8) {
    seeds.push_back(seed);
  }
}

template <geom::CoordType C> void run(const char *name, const char *only, uint32_t seed, uint32_t count)
{
  if (only && strcmp(only, name)) {
    return;
  }
  g_seen.clear();
  for (uint32_t i = 0; i < count; i++) {
    one<C>(seed + i);
  }
  printf("%s\n", name);
  for (const auto &[kind, x] : g_seen) {
    printf("  %6d %s", x.first, kind.c_str());
    for (size_t i = 0; i < x.second.size() && g_verbose; i++) {
      printf("%s%u", i ? "," : "   seeds ", x.second[i]);
    }
    printf("\n");
  }
}

} // namespace

int main(int argc, char **argv)
{
  constexpr uint32_t kFew = 100;
  uint32_t seed = 1, count = kFew;
  const char *type = nullptr;
  for (int i = 1; i < argc; i++) {
    g_verbose = g_verbose || !strcmp(argv[i], "--verbose");
    count = strcmp(argv[i], "--long") ? count : 4000;
    if (i + 1 < argc && !strcmp(argv[i], "--seed")) {
      seed = uint32_t(atoi(argv[i + 1]));
    }
    if (i + 1 < argc && !strcmp(argv[i], "--count")) {
      count = uint32_t(atoi(argv[i + 1]));
    }
    if (i + 1 < argc && !strcmp(argv[i], "--type")) {
      type = argv[i + 1];
    }
  }
  ops::set_corner_log([](std::string_view) {}); /* a style that doesn't fit isn't a mistake */
  run<double>("double", type, seed, count);
  run<float>("float", type, seed, count);
  run<Lattice>("lattice", type, seed, count);
  if (count == kFew) {
    /* Here, an edge that divides a side is so nearly flat that the line where the planes of its two faces meet has another
     * direction. */
    for (const uint32_t s : {624u, 2483u, 2505u, 2619u, 2672u, 3838u}) {
      run<Lattice>("lattice, chosen", type, s, 1);
    }
  }
  return ut_test_end();
}
