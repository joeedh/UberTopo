/* TessCache's storage sizes (plan 2026-12-21-tess-cache-small):
 *  - a box's cache takes under 4 KiB built and under 16 KiB edited or
 *    refreshed, and stays there over many edits;
 *  - a large cache takes no more than 64 KiB pages throughout would, plus
 *    128 KiB, in at most six more pages;
 *  - the first slot page grows from 16 to 512 slots, one row at a time and in
 *    jumps, before there is a second; rows an update wasn't given stay
 *    Unbuilt; a copy keeps its page and contents;
 *  - entry pages: entries that fill a page exactly, one that no longer fits,
 *    one larger than the next page, and ones over 64 KiB first, between and
 *    last;
 *  - compaction starts exactly at its limit; a reader is then told "all",
 *    and after that exact lists; a drag never compacts. */

#include <algorithm>
#include <cstdint>
#include <vector>

#include "gen/bench_models.h"
#include "litestl/util/alloc.h"
#include "support/edit_fixture.h"
#include "support/tess_cache_check.h"
#include "support/tess_cache_fixtures.h"
#include "ubertopo/topo/tess_cache.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using test::all_rows;
using test::sp;
namespace util = litestl::util;

namespace {

using D = double;
using Cache = TessCache<D>;

size_t mem()
{
  return litestl::alloc::getMemorySize();
}

/* moves every vertex up by @p dz: every entry changes, and keeps its size
 * (one vertex moved could bend a face, which then has no triangles) */
void lift(Complex<D> &k, double dz)
{
  for (uint32_t v = 0; v < k.verts.capacity(); v++) {
    auto p = k.pos(VertRef(v));
    p[2] += dz;
    k.verts.get<"pos">().set(v, p);
  }
}

uint64_t page_total(const Cache &tc)
{
  uint64_t n = 0;
  for (uint32_t p = 0; p < tc.page_count(); p++) {
    n += tc.page_bytes(p);
  }
  return n;
}

bool matches_fresh(const Complex<D> &k, const Cache &tc)
{
  Cache fresh;
  fresh.build(k);
  return tc.same_entries(fresh);
}

/* ---- bytes ---- */

void test_box_bytes()
{
  test::Fixture<D> fx;
  UT_CHECK(fx.box({0, 0, 0}, {256, 256, 256}));
  Complex<D> &k = fx.k;
  const util::Vector<uint32_t> rows = all_rows(k);
  UT_CHECK(rows.size() == 6);
  size_t m = mem();
  Cache tc;
  tc.build(k);
  const size_t built = mem() - m;
  lift(k, -1);
  tc.update(k, sp(rows));
  const size_t edited = mem() - m;
  m = mem();
  Cache other;
  other.build(k);
  other.refresh(k);
  const size_t refreshed = mem() - m;
  const bool small = built < 4096 && edited < 16384 && refreshed < 16384;
  UT_CHECK(small);
  if (!small) {
    fprintf(stderr, "a box: %zu bytes built, %zu edited, %zu refreshed\n", built, edited, refreshed);
  }
  /* a drag, given three of the six faces: the keys' places are used again,
   * nothing moves, and nothing compacts */
  m = mem();
  const void *page = tc.page_id(0);
  const util::Vector<uint32_t> some = test::faces_at<D>(k, VertRef(0));
  UT_CHECK(some.size() == 3);
  bool compacted = false;
  for (int i = 0; i < 500; i++) {
    lift(k, 1);
    const TessUpdate up = tc.update(k, sp(some));
    compacted = compacted || up.compacted || up.changed.size() != 3;
  }
  UT_CHECK(!compacted && tc.dead_bytes() == 0 && tc.page_count() == 1 && tc.page_id(0) == page);
  UT_CHECK(mem() <= m + 1024);
  tc.update(k, sp(rows)); /* the other three too */
  UT_CHECK(tc.dead_bytes() == 0 && matches_fresh(k, tc));
}

/* what 64 KiB pages throughout would take, from the entries */
void test_large_bytes()
{
  Complex<D> k;
  UT_CHECK(test::bench::build_terrain(k, 120));
  const size_t m = mem();
  Cache tc;
  tc.build(k);
  const size_t took = mem() - m;
  uint32_t pages = 0, used = Cache::kPageBytes;
  const uint32_t bytes = uint32_t(tc.live_bytes() / tc.rows()); /* quads: all of one size */
  for (uint32_t f = 0; f < tc.rows(); f++) {
    if (used + bytes > Cache::kPageBytes) {
      pages++;
      used = 0;
    }
    used += bytes;
  }
  const uint32_t slot_pages = (tc.rows() + Cache::kSlotsPerPage - 1) / Cache::kSlotsPerPage;
  const uint64_t before = uint64_t(pages) * Cache::kPageBytes + uint64_t(slot_pages) * Cache::kSlotsPerPage * sizeof(TessSlot);
  UT_CHECK(pages > 20 && tc.live_bytes() == uint64_t(bytes) * tc.rows());
  UT_CHECK(took <= before + (128 << 10) && tc.page_count() <= pages + 6 && tc.slot_page_count() == slot_pages);
  uint32_t want = 2048, sum = 0;
  bool ok = true;
  for (uint32_t p = 0; p < tc.page_count(); p++) {
    ok = ok && tc.page_bytes(p) == want;
    sum += want;
    want = std::min(sum, Cache::kPageBytes);
  }
  UT_CHECK(ok);
  for (uint32_t p = 0; p < tc.slot_page_count(); p++) {
    ok = ok && tc.slot_page_slots(p) == Cache::kSlotsPerPage;
  }
  UT_CHECK(ok);
}

/* ---- slot pages ---- */

/* a complex whose faces are separate triangles, added one at a time */
struct Triangles {
  test::Fixture<D> fx;
  Editor<D> ed{fx.k, &fx.j};
  uint32_t n = 0;

  Triangles()
  {
    ed.options().validate = ValidateMode::None;
  }
  void add_to(uint32_t count)
  {
    for (; n < count; n++) {
      VertRef v[3];
      const double x = 16.0 * n;
      const double xy[3][2] = {{x, 0}, {x + 8, 0}, {x, 8}};
      ed.begin("triangle");
      for (int i = 0; i < 3; i++) {
        EXPECT_EDIT(ed, ed.make_vertex(test::fpt<D>(xy[i][0], xy[i][1], 0), test::pid(10000 + 3 * uint64_t(n) + i), &v[i]),
                    EditCode::Ok);
      }
      for (int i = 0; i < 3; i++) {
        EXPECT_EDIT(ed, ed.make_edge(v[i], v[(i + 1) % 3]), EditCode::Ok);
      }
      const uint32_t sizes[1] = {3};
      FaceRef f;
      EXPECT_EDIT(ed, ed.make_face(v, sizes, test::pid(100000 + uint64_t(n)), 0, ident::kNoId, ident::kNoId, &f),
                  EditCode::Ok);
      UT_CHECK(ed.commit() == EditCode::Ok && f.i == n && fx.k.faces.capacity() == n + 1);
    }
  }
};

uint32_t first_slots(uint32_t rows)
{
  uint32_t s = 16;
  while (s < rows && s < 512) {
    s *= 2;
  }
  return s;
}

/* the table grown to @p rows rows has the right pages */
bool slot_pages_ok(const Cache &tc, uint32_t rows)
{
  bool ok = tc.rows() == rows && tc.slot_page_count() == (rows + 511) / 512 && tc.slot_page_slots(0) == first_slots(rows);
  for (uint32_t p = 1; ok && p < tc.slot_page_count(); p++) {
    ok = tc.slot_page_slots(p) == 512;
  }
  return ok;
}

void test_slot_growth()
{
  Triangles t;
  t.add_to(1);
  Cache tc;
  tc.build(t.fx.k);
  int bad = !slot_pages_ok(tc, 1);
  for (uint32_t n = 2; n <= 600; n++) {
    const bool held = n % 2 == 0 || first_slots(n) != first_slots(n - 1); /* every growth with a copy held */
    const Cache copy = held ? tc : Cache();
    const uint64_t digest = held ? test::cache_digest<D>(copy) : 0;
    const void *id = held ? copy.slot_page_id(0) : nullptr;
    t.add_to(n);
    const uint32_t f = n - 1;
    const TessUpdate up = tc.update(t.fx.k, std::span<const uint32_t>(&f, 1));
    bad += up.changed.size() != 1 || !slot_pages_ok(tc, n);
    if (held) {
      bad += copy.rows() != n - 1 || copy.slot_page_id(0) != id || test::cache_digest<D>(copy) != digest;
    }
    if (n % 37 == 0 || first_slots(n) != first_slots(n - 1) || n == 513) {
      bad += !matches_fresh(t.fx.k, tc);
    }
  }
  UT_CHECK(bad == 0 && matches_fresh(t.fx.k, tc));
}

void test_slot_jumps()
{
  const uint32_t jumps[][2] = {{6, 17}, {10, 513}, {10, 600}, {16, 17}, {500, 1100}};
  for (const auto &j : jumps) {
    for (const bool held : {false, true}) {
      Triangles t;
      t.add_to(j[0]);
      Cache tc;
      tc.build(t.fx.k);
      const Cache copy = held ? tc : Cache();
      const uint64_t digest = held ? test::cache_digest<D>(copy) : 0;
      t.add_to(j[1]);
      /* only the last new row given: the others have no entry yet */
      const uint32_t last = j[1] - 1;
      TessUpdate up = tc.update(t.fx.k, std::span<const uint32_t>(&last, 1));
      int bad = up.changed.size() != 1 || !slot_pages_ok(tc, j[1]);
      for (uint32_t f = j[0]; f < last; f++) {
        bad += tc.slot(f).page != NONE || tc.generation(f) != 0 || !tc.face(f).pts.empty();
      }
      up = tc.update(t.fx.k, sp(all_rows(t.fx.k)));
      bad += up.changed.size() != j[1] - j[0] - 1 || !matches_fresh(t.fx.k, tc);
      if (held) {
        bad += copy.rows() != j[0] || copy.slot_page_slots(0) != first_slots(j[0]) || test::cache_digest<D>(copy) != digest;
      }
      UT_CHECK(bad == 0);
      if (bad) {
        fprintf(stderr, "%u to %u rows, %s\n", j[0], j[1], held ? "copy held" : "no copy");
      }
    }
  }
}

/* ---- entry pages ---- */

/* flat convex polygons of these many corners. One of n (odd) corners takes
 * 40 n + 56 bytes in double: 256 for 5, 65536 for 1637 */
void polygons(test::Fixture<D> &fx, const std::vector<int> &corners)
{
  Editor<D> ed(fx.k, &fx.j);
  ed.options().validate = ValidateMode::None;
  uint64_t id = 10000;
  for (size_t p = 0; p < corners.size(); p++) {
    const uint32_t n = uint32_t(corners[p]);
    util::Vector<VertRef> v;
    ed.begin("polygon");
    for (uint32_t i = 0; i < n; i++) {
      VertRef r;
      EXPECT_EDIT(ed, ed.make_vertex(test::fpt<D>(i, double(i) * i, 10.0 * double(p)), test::pid(id++), &r), EditCode::Ok);
      v.append(r);
    }
    for (uint32_t i = 0; i < n; i++) {
      EXPECT_EDIT(ed, ed.make_edge(v[i], v[(i + 1) % n]), EditCode::Ok);
    }
    const uint32_t sizes[1] = {n};
    FaceRef f; /* rows in the order given, which the bulk builder doesn't promise */
    EXPECT_EDIT(ed, ed.make_face(std::span<const VertRef>(v.data(), v.size()), sizes, test::pid(id++), 0, ident::kNoId, ident::kNoId, &f), EditCode::Ok);
    UT_CHECK(ed.commit() == EditCode::Ok && f.i == p);
  }
}

/* the pages' sizes, and the page of each entry */
bool pages_are(const std::vector<int> &corners, const std::vector<uint32_t> &sizes, const std::vector<uint32_t> &at)
{
  test::Fixture<D> fx;
  polygons(fx, corners);
  const Complex<D> &k = fx.k;
  Cache tc;
  tc.build(k);
  bool ok = tc.page_count() == sizes.size() && test::check_cache<D>(k, tc) == 0;
  for (uint32_t p = 0; ok && p < tc.page_count(); p++) {
    ok = tc.page_bytes(p) == sizes[p];
  }
  for (uint32_t f = 0; ok && f < tc.rows(); f++) {
    ok = tc.slot(f).page == at[f];
  }
  if (!ok) {
    fprintf(stderr, "pages:");
    for (uint32_t p = 0; p < tc.page_count(); p++) {
      fprintf(stderr, " %u", tc.page_bytes(p));
    }
    fprintf(stderr, "; entries at");
    for (uint32_t f = 0; f < tc.rows(); f++) {
      fprintf(stderr, " %u", tc.slot(f).page);
    }
    fprintf(stderr, "\n");
  }
  return ok;
}

void test_entry_pages()
{
  /* eight entries of 256 bytes fill the first page; the ninth starts the next */
  UT_CHECK(pages_are({5, 5, 5, 5, 5, 5, 5, 5}, {2048}, {0, 0, 0, 0, 0, 0, 0, 0}));
  UT_CHECK(pages_are({5, 5, 5, 5, 5, 5, 5, 5, 5}, {2048, 2048}, {0, 0, 0, 0, 0, 0, 0, 0, 1}));
  /* 3056 bytes: larger than the next page, so a page of that size, which is
   * the tail from then on, and counts towards the next one's size */
  UT_CHECK(pages_are({75, 5}, {3056, 3056}, {0, 1}));
  UT_CHECK(pages_are({5, 75, 5}, {2048, 3056, 5104}, {0, 1, 2}));
  /* exactly 64 KiB is a shared page; more is a page of its own, which is
   * never the tail and doesn't count */
  UT_CHECK(pages_are({1637, 5}, {65536, 65536}, {0, 1}));
  UT_CHECK(pages_are({1639, 5, 5}, {65616, 2048}, {0, 1, 1}));
  UT_CHECK(pages_are({5, 1639, 5}, {2048, 65616}, {0, 1, 0}));
  UT_CHECK(pages_are({5, 5, 1639}, {2048, 65616}, {0, 0, 1}));
}

/* ---- compaction ---- */

uint64_t limit(uint64_t live)
{
  return std::clamp<uint64_t>(4 * live, 16 << 10, 256 << 10);
}

/* faces killed and revived in turn, each time leaving a hole, for @p steps
 * updates: the cache compacts when the holes reach the limit and not before.
 * Returns how many times it did. */
int churn(Complex<D> &k, Cache &tc, int steps, uint64_t *most_pages)
{
  int compactions = 0, bad = 0;
  *most_pages = 0;
  uint64_t seen = tc.generation();
  const uint32_t F = k.faces.capacity();
  for (int i = 0; i < steps; i++) {
    const uint32_t f = uint32_t(i / 2) % F;
    const uint64_t live = tc.live_bytes(), dead = tc.dead_bytes();
    const uint64_t entry = tc.slot(f).page == NONE ? 0 : 224; /* a quad's bytes */
    attr::set_bool(k.faces.get<".live">(), f, i % 2 == 1);
    const TessUpdate up = tc.update(k, std::span<const uint32_t>(&f, 1));
    const uint64_t dead_now = dead + entry, live_now = i % 2 == 1 ? live + 224 : live - 224;
    const bool want = dead_now > live_now && dead_now >= limit(live_now);
    bad += up.compacted != want || tc.dead_bytes() != (want ? 0 : dead_now) || tc.live_bytes() != live_now;
    const TessChanges ch = tc.changed_since(seen);
    const int listed = int(ch.added.size() + ch.deleted.size());
    bad += ch.all != want || (!want && (listed != 1 || ch.changed.size() != 0));
    seen = ch.generation;
    compactions += up.compacted;
    *most_pages = std::max(*most_pages, page_total(tc));
  }
  UT_CHECK(bad == 0 && matches_fresh(k, tc) && test::check_cache<D>(k, tc) == 0);
  return compactions;
}

void test_compaction()
{
  uint64_t most = 0;
  {
    test::Fixture<D> fx;
    UT_CHECK(fx.box({0, 0, 0}, {256, 256, 256}));
    Cache tc;
    tc.build(fx.k);
    UT_CHECK(tc.live_bytes() == 6 * 224);
    UT_CHECK(churn(fx.k, tc, 1000, &most) >= 5 && most <= (32 << 10));
  }
  for (const int n : {8, 20}) { /* a limit between the two bounds, then the upper bound */
    Complex<D> k;
    UT_CHECK(test::bench::build_terrain(k, n));
    Cache tc;
    tc.build(k);
    const uint64_t live = tc.live_bytes();
    UT_CHECK(live == uint64_t(n) * n * 224 && limit(live) > (16 << 10) && (n == 20) == (limit(live) == (256 << 10)));
    UT_CHECK(churn(k, tc, n == 20 ? 3000 : 1500, &most) >= 1);
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  test_box_bytes();
  test_large_bytes();
  test_slot_growth();
  test_slot_jumps();
  test_entry_pages();
  test_compaction();
  return ut_test_end();
}
