/* ops::chamfer: UVs and other corner values on the patches of the corner styles Flat and Square, and on the faces and
 * chamfers around them. What is expected is computed from the places of the corners, never with the operator's own
 * sources. */

#include "support/chamfer_uv.h"
#include "ubertopo/topo/edit/journal.h"

using namespace chamfer_test;
using geom::Lattice;
using ops::ChamferCornerStyle;
using ops::ChamferInput;
using From = ops::ChamferMaterial::From;

namespace {

const D3 kMiddle{4, 4, 4};

struct Named {
  const char *name;
  Shape shape;
  double most; /* chamfers up to this fit at all edges */
};

std::vector<Named> bodies()
{
  /* Flat faces that are divided in their plane: a triangle of the patch gets a fourth corner on one of its sides. */
  Shape halves = cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}}, 4);
  UT_CHECK(divide(halves, kMiddle, {8, 8, 4}) && divide(halves, kMiddle, {4, 0, 8}));
  Shape hill; /* four ridges and four valleys, not all of the same height */
  hill.verts.push_back({0, 0, 3});
  std::vector<uint32_t> bottom;
  for (uint32_t i = 0; i < 8; i++) {
    const double a = 0.78539816 * i, r = i % 2 ? 4 : 9 + i % 3;
    hill.verts.push_back({r * std::cos(a), r * std::sin(a), 0});
    bottom.push_back(8 - i);
    hill.faces.push_back({{0, 1 + i, 1 + (i + 1) % 8}});
  }
  hill.faces.push_back({bottom});
  return {
      {"box", box(4, 5, 6), 1},
      {"box on a slab", cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}}, 4), 1},
      {"notch", cells_of({2, 2, 2}, {{1, 0, 1}, {0, 1, 1}, {1, 1, 1}}, 4), 1},
      {"tower", cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 4), 1},
      {"frame", *cells({3, 3, 1}, [](int x, int y, int) { return x != 1 || y != 1; }, 4), 1},
      {"house", house(), 0.75},
      {"pyramid", pyramid(5, 6, 5), 0.75},
      {"hill", hill, 0.25},
      {"divided slab", halves, 0},
  };
}

/* Some of a body's edges with distances of their own. For the divided slab, only those at the corner that is meant. */
template <geom::CoordType C>
std::vector<ChamferEdge> some_edges(const Body<C> &b, const Named &n, const BuildHow &how, std::mt19937 &rng, bool all)
{
  std::vector<ChamferEdge> out;
  const double most = n.most > 0 ? n.most : 1;
  const auto add = [&](EdgeRef e) {
    const double x = most * double(8 + rng() % 9) / 16;
    const double y = most * double(8 + rng() % 9) / 16;
    out.push_back(b.input({e}, all ? most : x, all ? most : y)[0]);
  };
  if (n.most == 0) {
    for (const D3 &to : {D3{4, 4, 8}, D3{0, 4, 4}, D3{4, 0, 4}}) {
      add(b.edge(how.map(kMiddle), how.map(to)));
    }
    return out;
  }
  for (const EdgeRef e : b.all_edges()) {
    if (all || rng() % 3 != 0) {
      add(e);
    }
  }
  return out;
}

const char *type_name(double)
{
  return "double";
}
const char *type_name(float)
{
  return "float";
}
const char *type_name(Lattice)
{
  return "lattice";
}

/* About as much as rounding moves a point of these bodies, or for double, still well above what the mixing leaves out. */
template <geom::CoordType C> constexpr double step()
{
  return std::is_same_v<C, Lattice> ? 1 / unit_of<C>() : std::is_same_v<C, float> ? 1e-5 : 1e-4;
}

/* All bodies in both styles, upright and turned, with the followed face chosen by the vote or by the side. In the last
 * rounds, about half of the chamfers are only a few rounding steps wide. */
template <geom::CoordType C> void test_linear(uint32_t rounds, uint32_t narrow_rounds)
{
  Seen seen;
  int narrow_done = 0;
  for (const Named &n : bodies()) {
    for (uint32_t round = 0; round < rounds + narrow_rounds; round++) {
      for (const ChamferCornerStyle style : {ChamferCornerStyle::Flat, ChamferCornerStyle::Square}) {
        std::mt19937 rng(round);
        BuildHow how = rounded(round % 2 ? turned(0.3 + 0.4 * round) : [](const D3 &p) { return p; });
        if (round % 3 == 2) { /* some faces look inwards */
          how.inwards = [](uint32_t f) { return f % 3 == 1; };
        }
        const From side = std::array{From::Automatic, From::SideA, From::Automatic, From::SideB}[round % 4];
        const bool all = round < 2, narrow = round >= rounds;
        const auto edges = [&](const Body<C> &b) {
          std::vector<ChamferEdge> list = some_edges(b, n, how, rng, all);
          for (ChamferEdge &e : list) {
            const bool this_one = narrow && rng() % 2 == 0;
            for (double &d : e.distance) {
              const double steps = double(1 + rng() % 20);
              d = this_one ? steps * step<C>() * unit_of<C>() : d;
            }
          }
          return list;
        };
        const std::string what = std::string(n.name) + ", " + type_name(C()) + ", round " + std::to_string(round);
        const bool done = check_uvs<C>(n.shape, how, style, side, edges, what.c_str(), seen);
        UT_CHECK(done || narrow); /* with float, many of these aren't flat after rounding */
        narrow_done += done && narrow;
      }
    }
  }
  if (seen.patches < 500 || seen.divided < 200 || seen.most < 5 || seen.fourth == 0 || seen.patch_other_side < 50 || seen.none ||
      narrow_done < 10)
  {
    fprintf(stderr, "  %s: %d patches, %d divided, at most %d corners on one face, %d with a corner in a side, %d beside a "
            "chamfer that follows another face, %d without a chamfer beside them; %d bodies with narrow chamfers\n",
            type_name(C()), seen.patches, seen.divided, seen.most, seen.fourth, seen.patch_other_side, seen.none, narrow_done);
    UT_CHECK(false);
  }
}

bool any_of(litestl::attr::ColumnBase &col, const litestl::attr::MixBatch &m, const topo::PropEventInfo &)
{
  for (uint32_t t = 0; t < m.targets.size(); t++) {
    uint8_t out = 0;
    for (uint32_t s = m.offsets[t]; s < m.offsets[t + 1]; s++) {
      uint8_t x = 0;
      col.get_bytes(m.sources[s], &x);
      out |= x;
    }
    col.set_bytes(m.targets[t], &out);
  }
  return true;
}

/* Other columns: one that can't be interpolated, a default, a function, and a face without values. The sources are always
 * corners of the followed face. */
template <geom::CoordType C> void test_columns()
{
  int corners = 0, unset = 0, other = 0;
  for (uint32_t round = 0; round < 8; round++) {
    const PersistentId empty = face_name(round % 6);
    std::map<PersistentId, uint8_t> bit;
    std::map<Key, uint32_t> number;
    Body<C> b(box(4, 5, 6), rounded(round % 2 ? turned(round) : Map()), true, [&](topo::Complex<C> &k) {
      add_uvs(k);
      auto &numbers = column<uint32_t>(k, Grp::Coedges, "number");
      auto &pin = column<uint8_t>(k, Grp::Coedges, "pin");
      auto &bits = column<uint8_t>(k, Grp::Coedges, "bits");
      auto &some = column<float>(k, Grp::Coedges, "some", NAN);
      each_corner(k, [&](PersistentId f, PersistentId v, CoedgeRef c) {
        bit.insert({f, uint8_t(1u << bit.size())});
        numbers.set(c.i, number[{f, v}] = 10 + c.i);
        pin.set(c.i, 1);
        bits.set(c.i, bit.at(f));
        some.set(c.i, f == empty ? NAN : 3.f);
      });
    });
    const auto old = corner_values<double2>(b.k, "exact");
    topo::PropagationRules rules;
    topo::ColumnRule pin, bits;
    pin.group = bits.group = Grp::Coedges;
    pin.name = "pin";
    pin.interp = litestl::attr::MixPolicy::SetDefault;
    bits.name = "bits";
    bits.interp = litestl::attr::MixPolicy::Custom;
    bits.custom = any_of;
    rules.add(pin);
    rules.add(bits);
    topo::EditorOptions o;
    o.validate = topo::ValidateMode::OnCommit;
    b.ed = std::make_unique<topo::Editor<C>>(b.k, &b.j, &rules, o);
    b.style = round % 4 < 2 ? ChamferCornerStyle::Flat : ChamferCornerStyle::Square;
    std::mt19937 rng(round);
    std::vector<ChamferEdge> list;
    /* All edges, or one corner with chamfers so wide that another corner of the face can be nearer. */
    const bool one = round >= 4;
    const VertRef corner = b.k.edge_verts(b.all_edges()[0])[0];
    for (const EdgeRef e : one ? b.edges_at(corner) : b.all_edges()) {
      const double x = double(1 + rng() % 7) / 4 + (one ? 1.75 : 0);
      const double y = double(1 + rng() % 7) / 4 + (one ? 1.75 : 0);
      list.push_back(b.input({e}, x, y)[0]);
    }
    const auto r = b.run(list);
    UT_CHECK(r.refusal == ChamferRefusal::None);
    const auto exact = corner_values<double2>(b.k, "exact");
    const auto numbers = corner_values<uint32_t>(b.k, "number");
    const auto pins = corner_values<uint8_t>(b.k, "pin"), masks = corner_values<uint8_t>(b.k, "bits");
    const auto some = corner_values<float>(b.k, "some");
    for (const auto &c : r.corners) {
      for (const auto &x : c.closing) {
        for (const PersistentId v : uv_face(b, x.face).verts) {
          const Key key{x.face, v};
          corners++;
          unset += x.follows == empty;
          UT_CHECK(pins.at(key) == 0 && masks.at(key) == bit.at(x.follows) && std::isnan(some.at(key)) == (x.follows == empty));
          /* the layout has the distances, because the maps keep lengths */
          const auto far = [&](PersistentId corner) { return size(minus(old.at({x.follows, corner}), exact.at(key))); };
          PersistentId from;
          double least = 1e30;
          for (const auto &[k, n] : number) {
            if (k.first == x.follows) {
              least = std::min(least, far(k.second));
              from = n == numbers.at(key) ? k.second : from;
            }
          }
          UT_CHECK(!(from == ident::kNoId) && far(from) < least + 0.01);
          other += !(from == c.vertex);
        }
      }
    }
  }
  UT_CHECK(corners > 100 && unset > 0 && other > 0);
}

/* The same values for any order of the edges. */
template <geom::CoordType C> void test_order()
{
  for (const ChamferCornerStyle style : {ChamferCornerStyle::Flat, ChamferCornerStyle::Square}) {
    std::map<Key, float2> uv;
    std::mt19937 rng(77);
    for (int round = 0; round < 4; round++) {
      Body<C> b(cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 4), rounded(turned(0.7)), true,
                [&](topo::Complex<C> &k) { add_uvs(k); });
      b.style = style;
      std::vector<EdgeRef> edges = b.all_edges();
      std::sort(edges.begin(), edges.end(), [](EdgeRef p, EdgeRef q) { return p.i < q.i; });
      if (round) {
        std::shuffle(edges.begin(), edges.end(), rng);
      }
      const auto r = b.run(b.input(edges, 0.7));
      UT_CHECK(r.refusal == ChamferRefusal::None);
      const auto now = corner_values<float2>(b.k, "uv");
      UT_CHECK(round == 0 || now.size() == uv.size());
      for (const auto &[key, x] : now) {
        UT_CHECK(round == 0 || (uv.count(key) && std::memcmp(&uv.at(key), &x, sizeof x) == 0));
      }
      uv = now;
    }
  }
}

} // namespace

int main()
{
  const auto all = []<typename C>(C) {
    test_linear<C>(8, std::is_same_v<C, float> ? 40 : 6);
    test_columns<C>();
    test_order<C>();
  };
  all(double());
  all(float());
  all(Lattice());
  return ut_test_end();
}
