/* The corner solver of ops/chamfer against an exact check that shares no code with it (support/chamfer_exact.h): all
 * ways, their order, and every outline. The rules for choosing, the log and the refusals are in
 * test_ops_chamfer_corner_rules.cc. */

#include <chrono>
#include <string_view>

#include "support/chamfer_check.h"
#include "ubertopo/ops/chamfer/corner_log.h"

using namespace chamfer_check;

namespace {

double now()
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/* Prints what a group of corners came to. @p none is how many of them had no way when this was written. If there are more,
 * the solver has become worse, or the corners are different ones. */
void finish(const char *what, const Tally &t, uint32_t none, double since)
{
  t.print(what);
  printf("    %.1f s\n", now() - since);
  UT_CHECK(t.none <= none);
}

void test_random(const char *what, uint32_t seed, Wanted want, int count, uint32_t none)
{
  const double since = now();
  std::mt19937 rng(seed);
  Tally t;
  for (int i = 0; i < count; i++) {
    const ex::Corner c = random_corner(rng, want);
    same_answer(c, rng(), what, &t);
  }
  finish(what, t, none, since);
}

/* Corners of @p make with random selections. */
template <typename Make>
void test_made(const char *what, uint32_t seed, int count, int most_selected, uint32_t none, const Make &make,
               Tally *result = nullptr)
{
  const double since = now();
  std::mt19937 rng(seed);
  Tally t;
  while (int(t.corners) < count) {
    std::optional<ex::Corner> c = make(rng);
    if (!c) {
      continue;
    }
    int selected = 0;
    for (size_t i = 0; i < c->size(); i++) {
      c->selected[i] = rng() % 2 && c->bend(i) != 0 && selected < most_selected;
      selected += c->selected[i];
    }
    if (selected == 0) {
      continue;
    }
    random_distances(rng, *c, int(rng() % 3));
    same_answer(*c, rng(), what, &t);
  }
  finish(what, t, none, since);
  if (result) {
    *result = t;
  }
}

/* Every selection at every corner that bodies of unit cubes have. None may be refused. The corners are solved with and
 * without the edges between faces in one plane, and also turned, where nothing is exact. */
void test_cubes(bool all)
{
  const double since = now();
  std::mt19937 rng(5);
  std::map<size_t, Tally> by_faces;
  int six = 0;
  for (uint32_t full = 1; full < 255; full++) {
    const std::optional<ex::Corner> with_flat = cube_corner(full);
    if (!with_flat) {
      continue;
    }
    ex::Corner c = without_flat_edges(*with_flat);
    const size_t k = c.size();
    if (k < 3 || (k == 6 && six++ > 0 && !all)) {
      continue;
    }
    for (uint32_t m = 1; m < 1u << k; m++) {
      for (int kind = 0; kind < 3; kind++) {
        if (!all && (m + uint32_t(kind) + full) % (k == 6 ? 5 : 13) != 0) {
          continue;
        }
        for (size_t i = 0; i < k; i++) {
          c.selected[i] = m >> i & 1;
        }
        random_distances(rng, c, kind);
        same_answer(c, rng(), "cubes", &by_faces[k]);
        if (all) {
          same_answer(turned(rng, c), rng(), "cubes, turned", &by_faces[k]);
        }
        if (with_flat->size() > k) {
          /* the same selection with the flat edges */
          ex::Corner f = *with_flat;
          size_t j = 0;
          for (size_t i = 0; i < f.size(); i++) {
            f.selected[i] = f.bend(i) != 0 && c.selected[j];
            j += f.bend(i) != 0;
          }
          random_distances(rng, f, kind);
          same_answer(f, rng(), "cubes with flat edges", &by_faces[k]);
        }
      }
    }
  }
  for (const auto &[k, t] : by_faces) {
    finish(("cubes, " + std::to_string(k) + " faces").c_str(), t, 0, since);
    UT_CHECK(k != 6 || t.joined > 0);
  }
  UT_CHECK(by_faces.size() == 3);
}

/* The corner that end faces were added for: every selection, with distances of 1 and 2 in every combination. */
void test_roof(bool all)
{
  const double since = now();
  Tally t;
  ex::Corner c = roof_corner();
  for (uint32_t m = 1; m < 16; m++) {
    for (uint32_t two = 0; two < 256; two++) {
      bool wanted = all || two == 0 || two == 0x55 || two == 0xAA || two == 0x0F || (m & 3) == m;
      for (size_t i = 0; i < 4; i++) {
        c.selected[i] = m >> i & 1;
        for (int s = 0; s < 2; s++) {
          const bool wide = two >> (2 * i + size_t(s)) & 1;
          wanted = wanted && (c.selected[i] || !wide || (!all && two != 0 && (m & 3) != m));
          c.set_distance(i, s, wide ? 2 : 1);
        }
      }
      if (wanted) {
        same_answer(c, m, "roof", &t);
      }
    }
  }
  finish("roof", t, 0, since);
  UT_CHECK(t.ends > 0);
}

/* Three faces in one plane that aren't neighbours. If two of the ridges between them are selected, they are often joined
 * into one, which is then divided twice. The exact list of ways is slow here, so mostly only the solver's own ways are
 * checked. */
void test_star(bool all)
{
  const double since = now();
  std::mt19937 rng(21);
  Tally exact;
  int solved = 0, twice = 0;
  for (int round = 0; round < (all ? 1200 : 150); round++) {
    ex::Corner c = star_corner(rng);
    if (!ex::original_valid(c)) {
      continue;
    }
    const int count = whole(rng, 1, 3);
    for (int i = 0; i < count; i++) {
      c.selected[rng() % 9] = true;
    }
    const bool ridges = round % 2 == 0;
    if (ridges) {
      const size_t kept = 3 * (rng() % 3) + 2;
      for (size_t i = 0; i < 9; i++) {
        c.selected[i] = i % 3 == 2 && i != kept;
      }
    }
    random_distances(rng, c, int(rng() % 3));
    if (round % 3 == 0) {
      c = turned(rng, c);
    }
    const uint32_t ids = rng();
    if (ridges ? all && round % 40 == 0 : count == 1 && round % 5 == 0) {
      same_answer(c, ids, "three faces in one plane", &exact);
    }
    const ops::ChamferCorner in = input_of(c, ids);
    const ops::CornerSolution s = ops::solve_corner(in);
    UT_CHECK(s.ok());
    solved += s.ok();
    for (const ops::CornerWay &w : s.ways) {
      const char *why = wrong_with(c, in, w);
      if (why) {
        fprintf(stderr, "  three faces in one plane, ids %u: %s\n", ids, why);
        print(c);
        UT_CHECK(false);
        break;
      }
      twice += w.joined > 1;
    }
  }
  finish("three faces in one plane", exact, 0, since);
  printf("    %d solved, %d ways with a face that is divided twice\n", solved, twice);
  UT_CHECK(twice > 0);
}

/* Hidden corners can be without a way: two selections at this one, with equal distances. */
void test_hidden()
{
  const double since = now();
  Tally t;
  ex::Corner c = corner_of({{2, -2, -2}, {5, 6, 8}, {6, -5, -7}, {-4, -8, 0}, {-1, 1, -3}, {1, 4, 7}});
  UT_CHECK(ex::original_valid(c) && !visible(c));
  for (uint32_t m = 1; m < 64; m++) {
    int selected = 0;
    for (size_t i = 0; i < 6; i++) {
      c.selected[i] = m >> i & 1;
      selected += c.selected[i];
    }
    for (size_t i = 0; i < 12; i++) {
      c.set_distance(i / 2, int(i % 2), 16);
    }
    if (selected > 2 && m != 44) {
      continue;
    }
    ops::CornerSolution s;
    same_answer(c, m, "hidden", &t, &s);
    UT_CHECK((s.code == ops::CornerCode::NoWay) == (m == 36 || m == 44));
  }
  finish("the hidden corner", t, 2, since);
}

/* Two single corners. */
void test_known()
{
  /* only an end face together with joined faces works here */
  ex::Corner c;
  c.ray = {{0, 0, 1}, {0, 0, -1}, {-1, 0, -1}, {-1, -1, -1}, {-1, 0, 0}};
  c.normal = {{1, 1, 0}, {0, 1, 0}, {-1, 0, 1}, {0, 1, -1}, {0, 1, 0}};
  c.selected = {true, false, false, true, false};
  c.foot.assign(5, {1, 1});
  for (const int s : {0, 1}) {
    c.set_distance(0, s, 11);
    c.set_distance(3, s, 22.5);
  }
  ops::CornerSolution s;
  same_answer(c, 1, "an end face and joined faces", nullptr, &s);
  UT_CHECK(s.ok() && s.ways[0].end.size() > 0 && s.ways[0].joined == 1);

  /* Both parts of a straight edge are chamfered, with different distances on the face that they share. No way is known for
   * this one. With equal distances there it works. */
  c = ex::Corner();
  c.ray = {{1, 0, -1}, {-1, 0, 1}, {0, 1, 0}, {0, 1, 1}};
  c.normal = {{0, -1, 0}, {-1, 0, -1}, {1, 0, 0}, {-1, 1, -1}};
  c.selected = {true, true, false, false};
  c.foot.assign(4, {1, 1});
  const double wide[4] = {1, 2, 1, 2};
  for (int i = 0; i < 4; i++) {
    c.set_distance(size_t(i / 2), i % 2, wide[i]);
  }
  same_answer(c, 1, "a jump in a straight edge", nullptr, &s);
  UT_CHECK(s.code == ops::CornerCode::NoWay);
  c.set_distance(1, 0, 2);
  same_answer(c, 1, "a straight edge without a jump", nullptr, &s);
  UT_CHECK(s.ok());
}

} // namespace

int main(int argc, char **argv)
{
  const bool all = argc > 1 && std::string_view(argv[1]) == "--long";
  const int more = all ? 20 : 1;
  ops::set_corner_log([](std::string_view) {});

  Wanted w;
  test_random("random, 3 faces", 1, w, 300 * more, 0);
  w.faces = 4;
  test_random("random, 4 faces", 2, w, 100 * more, 0);
  w.faces = 5;
  test_random("random, 5 faces", 3, w, 40 * more, 0);
  w.faces = 6;
  test_random("random, 6 faces", 4, w, 20 * more, 0);
  w.splits = true;
  for (w.faces = 3; w.faces < 6; w.faces++) {
    const std::string what = "random with flat edges, " + std::to_string(w.faces) + " faces";
    test_random(what.c_str(), uint32_t(w.faces), w, 60 * more, 0);
  }
  w.splits = false;
  w.hidden = true;
  w.faces = 5;
  test_random("random and hidden, 5 faces", 6, w, 3 * more, 0);
  if (all) {
    w.faces = 6;
    test_random("random and hidden, 6 faces", 7, w, 100, 0);
  }

  Tally t;
  test_made("plain, 4 faces", 8, 150 * more, 4, 0, [](std::mt19937 &rng) { return plain_corner(rng, 4); }, &t);
  UT_CHECK(t.ends > 0);
  test_made("plain, 5 faces", 9, 60 * more, 4, all ? 1 : 0, [](std::mt19937 &rng) { return plain_corner(rng, 5); }, &t);
  UT_CHECK(!all || (t.ends > 0 && t.joined > 0));
  test_made("plain, 6 faces", 10, 20 * more, 3, 0, [](std::mt19937 &rng) { return plain_corner(rng, 6); });
  test_made("bent, 4 faces", 11, 60 * more, 4, 0, [](std::mt19937 &rng) { return bent_corner(rng, 4); }, &t);
  UT_CHECK(t.far > 0);
  test_made("bent, 5 faces", 12, 20 * more, 3, 0, [](std::mt19937 &rng) { return bent_corner(rng, 5); });

  test_cubes(all);
  test_roof(all);
  test_star(all);
  test_hidden();
  test_known();
  return ut_test_end();
}
