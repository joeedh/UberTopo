/* Editor::edit_columns (plan 2026-12-21-uv-layout-commands): columns added,
 * removed and renamed in one barrier transaction, against the same edits made
 * directly on a copy, with undo, redo and later transactions across it. */

#include "support/edit_fixture.h"
#include "support/splitmix64.h"
#include "support/tess_cache_check.h"
#include "ubertopo/topo/edit/editor.h"
#include "ut_test.h"

#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace ubertopo;
using namespace ubertopo::topo;
using test::Fixture;
using F = litestl::attr::Column<float>;
using U = litestl::attr::Column<uint32_t>;
using ident::PersistentId;

namespace {

template <geom::CoordType C> void set_float(Editor<C> &ed, Grp g, uint32_t row, const char *name, float v)
{
  const int col = group_of(ed.complex(), g).index_of(name);
  UT_CHECK(col >= 0 && ed.begin("set") == EditCode::Ok);
  UT_CHECK(ed.set_attr(g, row, uint32_t(col), {reinterpret_cast<const uint8_t *>(&v), sizeof(v)}) == EditCode::Ok);
  UT_CHECK(ed.commit() == EditCode::Ok);
}

template <geom::CoordType C> float get_float(const Complex<C> &k, Grp g, uint32_t row, const char *name)
{
  const auto *c = static_cast<const F *>(group_of(k, g).find_any(name));
  UT_CHECK(c != nullptr);
  return c ? c->get(row) : -1;
}

template <geom::CoordType C> void undo_all(Editor<C> &ed, Journal<C> &j)
{
  while (j.undo_count() > 0) {
    UT_CHECK(ed.undo() == EditCode::Ok);
  }
}
template <geom::CoordType C> void redo_all(Editor<C> &ed, Journal<C> &j)
{
  while (j.redo_count() > 0) {
    UT_CHECK(ed.redo() == EditCode::Ok);
  }
}

/* one list of every kind over three groups */
template <geom::CoordType C> void test_mixed()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  fx.k.verts.group().template ensure<F>("a", 1.0f)->set(2, 5.0f);
  fx.k.verts.group().template ensure<F>("b", 2.0f)->set(3, 6.0f);
  fx.k.faces.group().template ensure<F>("a", 3.0f)->set(1, 7.0f);
  Editor<C> ed(fx.k, &fx.j);
  set_float(ed, Grp::Verts, 4, "a", 8.0f);
  const PersistentId before = content_hash(fx.k);

  Complex<C> ref(fx.k);
  UT_CHECK(ref.verts.group().rename("a", "a2") && ref.verts.group().remove("b"));
  UT_CHECK(ref.verts.group().template ensure<U>("c", 9u) != nullptr);
  UT_CHECK(ref.faces.group().rename("a", "z") && ref.edges.group().template ensure<F>("e", 4.0f) != nullptr);

  const ColumnEdit edits[] = {ColumnEdit::rename(Grp::Verts, "a", "a2"), ColumnEdit::remove(Grp::Verts, "b"),
                              ColumnEdit::add<U>(Grp::Verts, "c", 9u), ColumnEdit::rename(Grp::Faces, "a", "z"),
                              ColumnEdit::add<F>(Grp::Edges, "e", 4.0f)};
  uint64_t id = 0;
  const uint64_t gen = fx.j.generation();
  UT_CHECK(ed.edit_columns(edits, &id) == EditCode::Ok && id != 0);
  UT_CHECK(fx.j.undo_count() == 2);
  const PersistentId after = content_hash(fx.k);
  UT_CHECK(after == content_hash(ref) && !(after == before));
  UT_CHECK(get_float(fx.k, Grp::Verts, 2, "a2") == 5.0f && get_float(fx.k, Grp::Verts, 4, "a2") == 8.0f);
  UT_CHECK(get_float(fx.k, Grp::Faces, 1, "z") == 7.0f);
  uint64_t stamps[kGroupCount];
  for (uint32_t g = 0; g < kGroupCount; g++) {
    stamps[g] = group_of(fx.k, Grp(g)).schema_version();
  }

  /* transactions on both sides of it */
  set_float(ed, Grp::Verts, 2, "a2", 11.0f);
  set_float(ed, Grp::Faces, 0, "z", 12.0f);
  const PersistentId last = content_hash(fx.k);
  for (int round = 0; round < 2; round++) {
    UT_CHECK(ed.undo() == EditCode::Ok && ed.undo() == EditCode::Ok && content_hash(fx.k) == after);
    UT_CHECK(ed.undo() == EditCode::Ok && content_hash(fx.k) == before);
    UT_CHECK(ed.redo() == EditCode::Ok && content_hash(fx.k) == after);
    for (uint32_t g = 0; g < kGroupCount; g++) {
      UT_CHECK(group_of(fx.k, Grp(g)).schema_version() == stamps[g]);
    }
    undo_all(ed, fx.j);
    UT_CHECK(get_float(fx.k, Grp::Verts, 4, "a") == 1.0f);
    redo_all(ed, fx.j);
    UT_CHECK(content_hash(fx.k) == last && fx.j.generation() == gen && fx.j.undo_count() == 4);
  }
}

template <geom::CoordType C> void test_refusals()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  fx.k.verts.group().template ensure<F>("a", 1.0f);
  fx.k.verts.group().template ensure<F>("b", 1.0f);
  Editor<C> ed(fx.k, &fx.j);
  set_float(ed, Grp::Verts, 0, "a", 2.0f);
  UT_CHECK(ed.undo() == EditCode::Ok);
  const PersistentId before = content_hash(fx.k);
  const uint64_t gen = fx.j.generation(), version = fx.k.version();
  const ColumnEdit good = ColumnEdit::add<F>(Grp::Edges, "new");
  ColumnEdit bad_size = ColumnEdit::add<F>(Grp::Verts, "x");
  bad_size.def.pop_back();
  ColumnEdit bad_group = ColumnEdit::remove(Grp(200), "a");
  const struct {
    ColumnEdit e;
    const char *why;
  } cases[] = {{ColumnEdit::add<F>(Grp::Verts, "a", 2.0f), "another type"},
               {ColumnEdit::add<U>(Grp::Verts, "a"), "another type"},
               {ColumnEdit::add<F>(Grp::Verts, "a", 1.0f, litestl::attr::ColumnFlags::Topo), "another type"},
               {bad_size, "size"},
               {bad_group, "no group"},
               {ColumnEdit::remove(Grp::Verts, "none"), "no such"},
               {ColumnEdit::remove(Grp::Faces, "a"), "no such"},
               {ColumnEdit::remove(Grp::Verts, ".id"), "builtin"},
               {ColumnEdit::rename(Grp::Verts, ".id", "id"), "builtin"},
               {ColumnEdit::rename(Grp::Verts, "none", "n"), "no such"},
               {ColumnEdit::rename(Grp::Verts, "a", "b"), "taken"},
               {ColumnEdit::rename(Grp::Verts, "a", ".id"), "taken"},
               {ColumnEdit::rename(Grp::Verts, "a", "a"), "two column edits"},
               {ColumnEdit::rename(Grp::Edges, "new", "n"), "two column edits"},
               {ColumnEdit::rename(Grp::Verts, "a", ""), "usable name"},
               {ColumnEdit::rename(Grp::Verts, "a", std::string("x\0y", 3)), "usable name"},
               {ColumnEdit::remove(Grp::Verts, ""), "usable name"}};
  for (const auto &c : cases) {
    const ColumnEdit list[] = {good, c.e};
    uint64_t id = 7;
    const EditCode got = ed.edit_columns(list, &id);
    const char *detail = ed.report().detail ? ed.report().detail : "";
    const bool as_said = got == EditCode::BadArgument && id == 0 && strstr(detail, c.why);
    UT_CHECK(as_said);
    if (!as_said) {
      fprintf(stderr, "  expected '%s', got %s (%s)\n", c.why, edit_code_name(got), detail);
    }
  }
  /* nothing to do */
  uint64_t id = 7;
  UT_CHECK(ed.edit_columns({}, &id) == EditCode::Ok && id == 0);
  const ColumnEdit there = ColumnEdit::add<F>(Grp::Verts, "a", 1.0f);
  UT_CHECK(ed.edit_columns({&there, 1}, &id) == EditCode::Ok && id == 0);
  /* none of it cost anything */
  UT_CHECK(content_hash(fx.k) == before && fx.k.version() == version && fx.j.generation() == gen);
  UT_CHECK(fx.j.undo_count() == 0 && fx.j.redo_count() == 1);

  UT_CHECK(ed.begin("open") == EditCode::Ok);
  UT_CHECK(ed.edit_columns({&good, 1}) == EditCode::OpenTransaction && ed.rollback() == EditCode::Ok);
  /* one there and one new: the new one only */
  const ColumnEdit both[] = {there, good};
  UT_CHECK(ed.edit_columns(both, &id) == EditCode::Ok && id != 0 && fx.j.undo_count() == 1);
}

/* a column of geometry references stays */
template <geom::CoordType C> void test_refs()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  using R = litestl::attr::Column<litestl::attr::PoolRef>;
  UT_CHECK(fx.k.faces.group().template ensure<R>("refs") != nullptr);
  Editor<C> ed(fx.k, &fx.j);
  for (const ColumnEdit &e : {ColumnEdit::remove(Grp::Faces, "refs"), ColumnEdit::rename(Grp::Faces, "refs", "r")}) {
    UT_CHECK(ed.edit_columns({&e, 1}) == EditCode::BadArgument && strstr(ed.report().detail, "references"));
  }
}

/* no cache is built again, in either direction, and all stay current */
template <geom::CoordType C> void test_caches()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  const auto same = [&] {
    ed.face_bvh();
    return ed.tess().current(fx.k) && test::check_cache<C>(fx.k, ed.tess()) == 0;
  };
  UT_CHECK(same());
  const uint32_t builds = ed.tess_builds(), bvh = ed.face_bvh_builds();
  const ColumnEdit lists[] = {ColumnEdit::add<F>(Grp::Verts, "a"), ColumnEdit::rename(Grp::Verts, "a", "b"),
                              ColumnEdit::remove(Grp::Verts, "b")};
  for (const ColumnEdit &e : lists) {
    UT_CHECK(ed.edit_columns({&e, 1}) == EditCode::Ok && same());
  }
  for (int round = 0; round < 2; round++) {
    for (int i = 0; i < 3; i++) {
      UT_CHECK(ed.undo() == EditCode::Ok && same());
    }
    for (int i = 0; i < 3; i++) {
      UT_CHECK(ed.redo() == EditCode::Ok && same());
    }
  }
  UT_CHECK(ed.tess_builds() == builds && ed.face_bvh_builds() == bvh);
  UT_CHECK(ed.face_bvh_stale_rebuilds() == 0);
  /* and the editor still finds things by them */
  UT_CHECK(ed.undo() == EditCode::Ok && ed.begin("v") == EditCode::Ok);
  UT_CHECK(ed.make_vertex(test::pt<C>({30, 0, 0}), test::pid(6000)) == EditCode::Ok && ed.commit() == EditCode::Ok);
  UT_CHECK(ed.find_id(Grp::Verts, test::pid(6000)).count == 1 && same());
}

/* random column edits, value writes, new vertices, undo and redo, against a
 * model of the names, and the hash each state had */
template <geom::CoordType C> void test_random(uint64_t seed)
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  litestl::test::SplitMix64 rng(seed);
  std::vector<PersistentId> done{content_hash(fx.k)}; /* of each state, up to the present one */
  std::vector<PersistentId> undone;
  const char *const names[] = {"a", "b", "c", "d"};
  int kinds[3] = {}, refused = 0;
  for (int i = 0; i < 1500; i++) {
    const uint32_t roll = uint32_t(rng.below(10));
    const Grp g = rng.below(2) == 0 ? Grp::Verts : Grp::Faces;
    const std::string n = names[rng.below(4)], m = names[rng.below(4)];
    const uint32_t before = fx.j.undo_count();
    const auto &gr = group_of(ed.complex(), g);
    const bool has = gr.find_any(n) != nullptr;
    if (roll < 4) {
      ColumnEdit e;
      bool want = true;
      switch (rng.below(3)) {
        case 0: e = ColumnEdit::add<F>(g, n, 1.0f); break;
        case 1: e = ColumnEdit::remove(g, n), want = has; break;
        default: e = ColumnEdit::rename(g, n, m), want = has && !gr.find_any(m); break;
      }
      const EditCode c = ed.edit_columns({&e, 1});
      UT_CHECK((c == EditCode::Ok) == want);
      refused += !want;
      if (want) {
        kinds[int(e.kind)]++;
      }
    }
    else if (roll < 6) {
      if (has) {
        set_float(ed, g, uint32_t(rng.below(6)), n.c_str(), float(i + 2));
      }
    }
    else if (roll == 6) {
      UT_CHECK(ed.begin("v") == EditCode::Ok);
      UT_CHECK(ed.make_vertex(test::pt<C>({100 + i, 0, 0}), test::pid(uint64_t(9000 + i))) == EditCode::Ok);
      UT_CHECK(ed.commit() == EditCode::Ok);
    }
    else if (roll < 9) {
      if (fx.j.undo_count() > 0) {
        UT_CHECK(ed.undo() == EditCode::Ok);
        undone.push_back(done.back());
        done.pop_back();
      }
      UT_CHECK(content_hash(fx.k) == done.back());
      continue;
    }
    else {
      if (fx.j.redo_count() > 0) {
        UT_CHECK(ed.redo() == EditCode::Ok);
        done.push_back(undone.back());
        undone.pop_back();
      }
      UT_CHECK(content_hash(fx.k) == done.back());
      continue;
    }
    if (fx.j.undo_count() != before) {
      undone.clear();
      done.push_back(content_hash(fx.k));
    }
    UT_CHECK(fx.j.undo_count() + 1 == done.size() && fx.j.redo_count() == undone.size());
    UT_CHECK(content_hash(fx.k) == done.back());
  }
  UT_CHECK(kinds[0] > 0 && kinds[1] > 0 && kinds[2] > 0 && refused > 0);
  redo_all(ed, fx.j);
  undo_all(ed, fx.j);
  UT_CHECK(content_hash(fx.k) == done.front());
}

template <geom::CoordType C> void run()
{
  test_mixed<C>();
  test_refusals<C>();
  test_refs<C>();
  test_caches<C>();
  for (uint64_t seed : {1, 2, 3}) {
    test_random<C>(seed);
  }
}

} // namespace

int main()
{
  register_column_types();
  run<double>();
  run<geom::Lattice>();
  return ut_test_end();
}
