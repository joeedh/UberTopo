/* ubertopo.complex.chamfer: islands of UV layouts that were apart stay apart. What uv::keep_islands() marks is checked by
 * test_uv_keep_islands.cc. Here the command is compared with the same chamfer there, and as a command: undo, redo, running
 * again, and refusals. */

#include "dcc_rig.h"

#include "chamfer_command.h"

#include "../support/uv_keep_islands.h"

#include <random>
#include <set>

namespace {

using namespace chamfer_test;
using keep_islands_test::Charts;
using keep_islands_test::charts;
using keep_islands_test::count;
using keep_islands_test::same_groups;
using uint2 = std::pair<uint32_t, uint32_t>;

int64_t number(const cd::PropertyBag &out, const char *name)
{
  const V *v = out.get(name);
  UT_CHECK(v && !v->isUndefined());
  return v ? v->asInt() : -1;
}

/* Whether it worked. Says why not. */
bool ok(const cd::Status &s)
{
  if (!s.ok()) {
    fprintf(stderr, "  %s\n", s.message());
  }
  return s.ok();
}

/* The rows of the edges between these faces. */
std::vector<uint32_t> between(const Complex<C> &k, const std::vector<uint2> &faces)
{
  std::vector<uint32_t> out;
  k.edges.for_each_live([&](uint32_t e) {
    std::set<PersistentId> at;
    k.for_each_radial(EdgeRef(e), [&](ident::CoedgeRef c) { at.insert(k.face_id(k.face_of(c))); });
    for (const auto &[a, b] : faces) {
      if (at == std::set<PersistentId>{face_name(a), face_name(b)}) {
        out.push_back(e);
      }
    }
  });
  return out;
}

void layout(Complex<C> &k, std::string_view name, const std::vector<uint32_t> &seams)
{
  UT_CHECK(uv::create_layout(k, name) && uv::ensure<"seam">(k, name));
  for (const uint32_t e : seams) {
    litestl::attr::set_bool(*uv::find<"seam">(k, name), e, true);
  }
}

/* A pyramid where two opposite sides are islands, and the other two are one with the bottom. Without marks a chamfer of all
 * edges joins all of them at the apex. */
const std::vector<uint2> kTwoSides = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {0, 4}, {2, 4}};

int layouts_apart(Chamfers &t, const std::vector<std::pair<std::string, Charts>> &was)
{
  int out = 0;
  for (const auto &[name, c] : was) {
    out += same_groups(c, charts<C>(t.k(), name));
  }
  return out;
}

void test_pyramid()
{
  Chamfers t(pyramid(4, 5, 6), {}, true, [](Complex<C> &k) {
    layout(k, "L", between(k, kTwoSides));
    layout(k, "M", between(k, {{0, 1}, {1, 2}, {2, 3}, {3, 0}})); /* the four sides are joined by the bottom */
    uv::ensure<"coord">(k, "no seams");
  });
  std::vector<std::pair<std::string, Charts>> was;
  for (const char *name : {"L", "M", "no seams"}) {
    was.emplace_back(name, charts<C>(t.k(), name));
  }
  UT_CHECK(count(was[0].second) == 3 && count(was[1].second) == 1 && count(was[2].second) == 1);
  const Ids all = t.all_edges();
  const auto with = [&](double d) { return Inputs{{"ids", ids(all)}, {"distance", num(d)}}; };
  const PersistentId h0 = t.hash();
  const int steps = t.r.history.size();
  const uint32_t columns = t.k().edges.group().column_count();

  cd::Result<cd::PropertyBag> out = t.run(with(0.5));
  UT_CHECK(out.ok());
  UT_CHECK(layouts_apart(t, was) == 3);
  UT_CHECK(number(*out, "seams") > 0 && number(*out, "seamsMissing") == 0);
  UT_CHECK(uint64_t(number(*out, "version")) == t.k().version());
  UT_CHECK(t.k().edges.group().column_count() == columns && !uv::find<"seam">(t.k(), "no seams"));
  UT_CHECK(!t.k().regions_dirty && topo::validate(t.k(), topo::ValidateLevel::Global).ok());
  const PersistentId h1 = t.hash();

  /* one step for the chamfers, the regions and the seams of both layouts */
  UT_CHECK(t.r.history.size() == steps + 1);
  UT_CHECK(t.undo().ok() && t.hash() == h0 && layouts_apart(t, was) == 3);
  UT_CHECK(t.redo().ok() && t.hash() == h1 && layouts_apart(t, was) == 3);

  /* dragging: the same as a first run with that distance. After an undo or a redo there is no command to run again */
  UT_CHECK(!t.r.ex.rerunHead(t.r.ctx, t.bag(with(0.8))).ok());
  UT_CHECK(t.undo().ok() && t.run(with(0.5)).ok() && t.hash() == h1);
  UT_CHECK(ok(t.r.ex.rerunHead(t.r.ctx, t.bag(with(0.8)))) && t.r.history.size() == steps + 1);
  const PersistentId h2 = t.hash();
  UT_CHECK(h2 != h1 && layouts_apart(t, was) == 3);
  UT_CHECK(t.r.ex.rerunHead(t.r.ctx, t.bag(with(0.5))).ok() && t.hash() == h1);
  UT_CHECK(t.undo().ok() && t.hash() == h0 && t.run(with(0.8)).ok() && t.hash() == h2);
  t.r.check({t.r.a, t.r.b, t.h});
}

/* Without a layout, and where no edge needs a mark, the command makes the same transactions as before. */
void test_no_cost()
{
  const auto journal = [](const std::function<void(Complex<C> &)> &prepare, int64_t &seams) {
    Chamfers t(pyramid(4, 5, 6), {}, true, prepare);
    const cd::Result<cd::PropertyBag> out = t.run({{"ids", ids(t.all_edges())}, {"distance", num(0.5)}});
    UT_CHECK(out.ok());
    seams = out.ok() ? number(*out, "seams") : -1;
    return t.r.journal(t.h).undo_count();
  };
  int64_t seams = 0;
  const uint32_t plain = journal({}, seams);
  UT_CHECK(seams == 0);
  UT_CHECK(journal([](Complex<C> &k) { layout(k, "L", {}); }, seams) == plain && seams == 0);
  UT_CHECK(journal([](Complex<C> &k) { layout(k, "L", between(k, kTwoSides)); }, seams) == plain + 1 && seams > 0);
}

/* The seams can't be written, which is found out after the chamfers are made: all is taken back. */
void test_failure()
{
  Chamfers t(pyramid(4, 5, 6), {}, true, [](Complex<C> &k) {
    uv::ensure<"coord">(k, "L");
    /* commands can't write a column with this flag */
    auto *seam = k.edges.group().ensure<litestl::attr::BoolColumn>(
        std::string_view(uv::UvFamily::column_name<"seam">("L")), false, litestl::attr::ColumnFlags::Topo);
    UT_CHECK(seam && uv::find<"seam">(k, "L") == seam);
    for (const uint32_t e : between(k, kTwoSides)) {
      litestl::attr::set_bool(*seam, e, true);
    }
  });
  const PersistentId h0 = t.hash();
  const int steps = t.r.history.size();
  const uint32_t undo = t.r.journal(t.h).undo_count();
  UT_CHECK(has(t.run({{"ids", ids(t.all_edges())}, {"distance", num(0.5)}}).status(), SC::FailedPrecondition,
               "ubertopo.complex.chamfer: BadArgument"));
  UT_CHECK(t.hash() == h0 && t.r.history.size() == steps && !t.r.history.canRedo() && !t.k().regions_dirty);
  UT_CHECK(t.r.journal(t.h).undo_count() == undo);
  t.r.check({t.r.a, t.r.b, t.h});
}

/* The command makes the same mesh as the operator and uv::keep_islands() do in the test of the latter. */
void test_random()
{
  const Shape shapes[] = {pyramid(4, 5, 6),
                          pyramid(7, 6, 7),
                          house(),
                          *cells({3, 3, 2}, [](int x, int y, int z) { return z == 0 || (x == 1 && y == 1); }, 4),
                          *cells({2, 2, 2}, [](int x, int y, int z) { return x || y || !z; }, 4)};
  const std::pair<const char *, ops::ChamferCornerStyle> styles[] = {{"AUTOMATIC", ops::ChamferCornerStyle::Automatic},
                                                                     {"POINT", ops::ChamferCornerStyle::Point},
                                                                     {"FLAT", ops::ChamferCornerStyle::Flat},
                                                                     {"SQUARE", ops::ChamferCornerStyle::Square}};
  std::mt19937 rng(11);
  int made = 0, marked = 0, cleared = 0;
  for (int i = 0; i < 80; i++) {
    const Shape &s = shapes[rng() % 5];
    const uint32_t seed = uint32_t(rng());
    const auto prepare = [&](Complex<C> &k) {
      std::mt19937 r(seed);
      for (const char *name : {"L", "M"}) {
        std::vector<uint32_t> seams;
        k.edges.for_each_live([&](uint32_t e) {
          if (r() % 3) {
            seams.push_back(e);
          }
        });
        layout(k, name, seams);
      }
    };
    const auto &[style, as] = styles[rng() % 4];
    Chamfers t(s, {}, true, prepare);
    Body<C> b(s, {}, true, prepare);
    UT_CHECK(content_hash(b.k) == t.hash());
    Ids edges;
    std::vector<EdgeRef> rows;
    for (const PersistentId &id : t.all_edges()) {
      if (rng() % 3) {
        edges.push_back(id);
        rows.push_back(EdgeRef(std::as_const(*b.ed).find_id(Grp::Edges, id).row));
      }
    }
    /* The small faces at a corner can follow any side, so some are cut off from it and go to another island. */
    std::vector<ops::ChamferCornerMaterial> follow;
    std::vector<V> corners;
    std::set<uint32_t> seen;
    for (const EdgeRef e : rows) {
      for (const VertRef v : b.k.edge_verts(e)) {
        if (seen.insert(v.i).second && rng() % 2) {
          const bool a = rng() % 2;
          follow.push_back({v, {a ? ops::ChamferMaterial::From::SideA : ops::ChamferMaterial::From::SideB, {}}});
          corners.push_back(fields({{"key", key(b.k.vert_id(v))}, {"material", text(a ? "SIDE_A" : "SIDE_B")}}));
        }
      }
    }
    const std::vector<ChamferEdge> input = b.input(rows, 0.3);
    ops::ChamferInput in;
    in.edges = input;
    in.corner_materials = follow;
    in.corner_style = as;
    keep_islands_test::Sum sum;
    uv::KeptIslands kept;
    const bool can = !edges.empty() && keep_islands_test::chamfer_and_check<C>(b, in, "random", sum, &kept);
    const cd::Result<cd::PropertyBag> out =
        t.run({{"ids", ids(edges)}, {"distance", num(0.3)}, {"style", text(style)}, {"corners", list(corners)}});
    UT_CHECK(out.ok() == can);
    if (!out.ok() || !can) {
      continue;
    }
    UT_CHECK(!b.k.regions_dirty || b.ed->rebuild_regions() == EditCode::Ok);
    UT_CHECK(content_hash(b.k) == t.hash() && number(*out, "seams") == int64_t(kept.marked));
    made++;
    marked += kept.marked > 0;
    cleared += kept.cleared > 0;
  }
  printf("chamfer seams: %d chamfers, %d with new seams, %d with marks cleared\n", made, marked, cleared);
  UT_CHECK(made > 40 && marked > 10 && cleared > 0);
}

} // namespace

int main()
{
  test_pyramid();
  test_no_cost();
  test_failure();
  test_random();
  return ut_test_end();
}
