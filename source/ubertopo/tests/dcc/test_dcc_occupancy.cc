/* ubertopo.complex.setOccupancy and the faces' occupancyFront and
 * occupancyBack (plan 2026-12-20-occupancy-command).
 *
 * The complex is a room with walls: a box in a box. The walls are the region
 * between the two, the room is inside the inner box. The inner box's faces
 * point into the walls, but for its -z face, which points into the room. */

#include "dcc_rig.h"
#include "nothing_to_do.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/api/resolve.h"
#include "coredcc/command/literal.h"
#include "coredcc/command/set_property.h"
#include "coredcc/lib/io/load.h"

#include <string>
#include <vector>

namespace {

using O = topo::Occupancy;
using dcc::id_key;

constexpr int kFront = 0, kBack = 1;

enum class Col { None, OtherType, OtherDefault };
enum class Regions { Built, CantBuild };

struct Room {
  Rig r;
  cd::BlockHandle h;
  const cd::CommandDef *def = nullptr;
  ident::PersistentId outer, inner, inner_turned; /* faces */

  explicit Room(Col col = Col::None, Regions regions = Regions::Built)
  {
    test::GridBuilder<C> g;
    g.box({0, 0, 0}, {8, 8, 8});
    /* before the box, which then leaves this face as it is */
    g.face({{{2, 2, 2}, {6, 2, 2}, {6, 6, 2}, {2, 6, 2}}});
    g.box({2, 2, 2}, {6, 6, 6});
    if (regions == Regions::CantBuild) {
      /* lies on the outer box, and no contact is recorded */
      g.face({{{3, 3, 8}, {4, 3, 8}, {3, 4, 8}}});
    }
    Complex<C> k;
    BuildReport br;
    RegionReport rr;
    UT_CHECK(g.b.build(k, br));
    UT_CHECK(build_regions(k, rr) == (regions == Regions::Built));
    UT_CHECK(k.regions_dirty == (regions != Regions::Built));
    if (col == Col::OtherType) {
      k.regions.group().template ensure<litestl::attr::Column<float>>("medium.occupancy");
    }
    else if (col == Col::OtherDefault) {
      k.regions.group().template ensure<litestl::attr::Column<uint8_t>>("medium.occupancy", uint8_t(1));
    }
    outer = at(k, {0, 0, 8}, {8, 8, 8});
    inner = at(k, {2, 2, 6}, {6, 6, 6});
    inner_turned = at(k, {2, 2, 2}, {6, 6, 2});
    cd::Result<cd::BlockHandle> b = dcc::create_complex_block<C>(r.lib, "Room", std::move(k));
    UT_CHECK(b.ok());
    h = *b;
    r.lib.setFlag(h, cd::BlockFlags::FakeUser, true);
    def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexSetOccupancyCommand);
    UT_CHECK(def != nullptr);
  }

  /* the face with these two opposite corners */
  static ident::PersistentId at(const Complex<C> &k, test::I3 a, test::I3 b)
  {
    ident::PersistentId id{};
    k.faces.for_each_live([&](uint32_t f) {
      int hit = 0;
      k.for_each_loop(FaceRef(f), [&](LoopRef l) {
        k.for_each_coedge(l, [&](CoedgeRef c) {
          const auto &p = k.pos(k.start_vert(c));
          hit += geom::lex_compare<C>(p, test::pt<C>(a)) == 0;
          hit += geom::lex_compare<C>(p, test::pt<C>(b)) == 0;
        });
      });
      if (hit == 2) {
        id = k.faces.template get<".id">()[f];
      }
    });
    UT_CHECK(!(id == ident::kNoId));
    return id;
  }

  const Complex<C> &k()
  {
    return r.data(h).complex();
  }
  ident::PersistentId hash()
  {
    return content_hash(k());
  }
  bool has_column()
  {
    return k().regions.group().find_any("medium.occupancy") != nullptr;
  }
  cd::StableRef ref(ident::PersistentId id, const char *group = "faces", const char *type = dcc::kFaceStruct)
  {
    cd::StableRef s;
    s.owner = cd::OwnerKey::ofBlock(r.lib.get(h)->id());
    s.key.append(cd::KeySegment::member(group));
    s.key.append(cd::KeySegment::stringKey(id_key(id)));
    if (type) {
      s.type = cd::StructId::of(type);
    }
    return s;
  }
  cd::PropertyBag inputs(const cd::StableRef &face, int side, O v)
  {
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("face", cd::PropValue::ofPointer(face)).ok());
    UT_CHECK(in.set("side", cd::PropValue::ofEnum(side)).ok());
    UT_CHECK(in.set("value", cd::PropValue::ofEnum(int64_t(v))).ok());
    return in;
  }
  cd::Status run(cd::PropertyBag in)
  {
    return r.ex.run(r.ctx, *def, std::move(in)).status();
  }
  cd::Status mark(ident::PersistentId face, int side, O v)
  {
    return run(inputs(ref(face), side, v));
  }
  /* what a script reads */
  O read(ident::PersistentId face, int side)
  {
    cd::Context c(&r.rt, &r.lib, dcc::complex_ref(r.lib, h));
    const cd::Result<cd::PropValue> v = cd::getValue(c, path(face, side));
    UT_CHECK(v.ok());
    return v.ok() ? O(v->asEnum()) : O(99);
  }
  static std::string path(ident::PersistentId face, int side)
  {
    return "faces[\"" + id_key(face) + "\"]." + (side == kFront ? "occupancyFront" : "occupancyBack");
  }
  void dirty(int64_t n = 0)
  {
    const cd::Status s = r.run(r.sheet, h, n);
    UT_CHECK(s.ok() && k().regions_dirty);
  }
  /* refused with @p code and @p text in the message, and nothing changed: not
   * the complex, not the history, not what can be redone */
  void refused(cd::PropertyBag in, cd::StatusCode code, const char *text)
  {
    const ident::PersistentId before = hash();
    const int size = r.history.size(), cursor = r.history.cursor();
    const uint32_t undo = r.journal(h).undo_count(), redo = r.journal(h).redo_count();
    const cd::Status s = run(std::move(in));
    const bool as_said = !s.ok() && s.code() == code && std::string(s.message()).find(text) != std::string::npos;
    UT_CHECK(as_said);
    if (!as_said) {
      fprintf(stderr, "  expected '%s', got: %s\n", text, s.ok() ? "ok" : s.message());
    }
    UT_CHECK(hash() == before);
    UT_CHECK(r.history.size() == size && r.history.cursor() == cursor);
    UT_CHECK(r.journal(h).undo_count() == undo && r.journal(h).redo_count() == redo);
  }
};

#define UT_OK(call)                                                                      \
  do {                                                                                   \
    const cd::Status st_ = (call);                                                       \
    UT_CHECK(st_.ok());                                                                  \
    if (!st_.ok()) {                                                                     \
      fprintf(stderr, "  %s: %s\n", #call, st_.message());                               \
    }                                                                                    \
  } while (0)

/* ---- marking and reading ---- */

void test_mark_and_read()
{
  Room w;
  /* nothing is stated; the outside is known */
  UT_CHECK(w.read(w.outer, kFront) == O::Empty && w.read(w.outer, kBack) == O::Unknown);
  UT_CHECK(w.read(w.inner, kFront) == O::Unknown && w.read(w.inner, kBack) == O::Unknown);

  UT_OK(w.mark(w.inner, kBack, O::Empty)); /* the room, from behind */
  UT_OK(w.mark(w.inner, kFront, O::Solid)); /* the walls, from in front */
  UT_CHECK(w.read(w.inner, kFront) == O::Solid && w.read(w.inner, kBack) == O::Empty);
  UT_CHECK(w.read(w.outer, kFront) == O::Empty && w.read(w.outer, kBack) == O::Solid);
  /* a face wound the other way */
  UT_CHECK(w.read(w.inner_turned, kFront) == O::Empty && w.read(w.inner_turned, kBack) == O::Solid);
  UT_OK(w.mark(w.inner_turned, kFront, O::Solid));
  UT_CHECK(w.read(w.inner, kBack) == O::Solid);
  UT_OK(w.mark(w.inner_turned, kBack, O::Unknown)); /* taken back */
  UT_CHECK(w.read(w.outer, kBack) == O::Unknown && w.read(w.inner, kBack) == O::Solid);

  /* every face of the outer box says the same of the walls */
  UT_OK(w.mark(w.outer, kBack, O::Solid));
  int walls = 0;
  w.k().faces.for_each_live([&](uint32_t f) {
    const ident::PersistentId id = w.k().faces.template get<".id">()[f];
    walls += (w.read(id, kFront) == O::Solid) + (w.read(id, kBack) == O::Solid);
  });
  UT_CHECK(walls == 12 + 6); /* both sides of the inner box, one of the outer */

  /* `side` is the front if it isn't given */
  cd::PropertyBag in = w.def->newInputs();
  UT_CHECK(in.set("face", cd::PropValue::ofPointer(w.ref(w.inner_turned))).ok());
  UT_CHECK(in.set("value", cd::PropValue::ofEnum(int64_t(O::Empty))).ok());
  UT_OK(w.run(std::move(in)));
  UT_CHECK(w.read(w.inner, kBack) == O::Empty && w.read(w.inner, kFront) == O::Solid);
}

/* ---- undo ---- */

/* one step back and forth, and the hashes return */
void undo_redo(Room &w, ident::PersistentId before, int size)
{
  const ident::PersistentId after = w.hash();
  UT_CHECK(w.r.history.size() == size + 1);
  UT_OK(w.r.ex.undo(w.r.ctx));
  UT_CHECK(w.hash() == before);
  UT_OK(w.r.ex.redo(w.r.ctx));
  UT_CHECK(w.hash() == after);
}

void test_one_undo_step()
{
  Room w;
  ident::PersistentId h0 = w.hash();
  int size = w.r.history.size();
  UT_CHECK(!w.has_column());
  UT_OK(w.mark(w.inner, kBack, O::Empty)); /* adds the column */
  UT_CHECK(w.r.journal(w.h).undo_count() == 2);
  undo_redo(w, h0, size);

  h0 = w.hash();
  size = w.r.history.size();
  UT_OK(w.mark(w.inner, kFront, O::Solid)); /* has it */
  UT_CHECK(w.r.journal(w.h).undo_count() == 3);
  undo_redo(w, h0, size);

  w.dirty();
  h0 = w.hash();
  size = w.r.history.size();
  UT_OK(w.mark(w.inner, kBack, O::Solid)); /* rebuilds */
  UT_CHECK(!w.k().regions_dirty && w.read(w.inner, kBack) == O::Solid && w.read(w.inner, kFront) == O::Solid);
  undo_redo(w, h0, size);
  UT_OK(w.r.ex.undo(w.r.ctx));
  UT_CHECK(w.k().regions_dirty);

  /* the first mark on dirty regions: a rebuild, a column and a value */
  Room d;
  d.dirty();
  h0 = d.hash();
  size = d.r.history.size();
  UT_OK(d.mark(d.inner, kBack, O::Empty));
  UT_CHECK(d.r.journal(d.h).undo_count() == 4 && d.read(d.inner, kBack) == O::Empty);
  undo_redo(d, h0, size);
  UT_OK(d.r.ex.undo(d.r.ctx));
  UT_CHECK(!d.has_column());
  const auto &c = d.r.data(d.h).journal_cell().clears;
  UT_CHECK(c.uncommanded == 0 && c.refused == 0);
}

void test_group()
{
  Room w;
  w.dirty();
  const ident::PersistentId before = w.hash();
  UT_OK(w.r.ex.beginGroup(w.r.ctx, "marks"));
  UT_OK(w.mark(w.inner, kBack, O::Empty));
  UT_OK(w.mark(w.inner, kFront, O::Solid));
  UT_OK(w.r.ex.endGroup(w.r.ctx));
  undo_redo(w, before, 1);
  UT_CHECK(w.read(w.inner, kBack) == O::Empty && w.read(w.inner, kFront) == O::Solid);
}

/* a space that has the value already: no step */
void test_nothing_to_change()
{
  {
    Room w;
    w.r.a = w.h;
    check_nothing_to_do(
        w.r, [&] { UT_OK(w.mark(w.inner, kFront, O::Solid)); },
        [&] {
          UT_OK(w.mark(w.inner, kFront, O::Solid));
          UT_OK(w.mark(w.outer, kBack, O::Solid)); /* the walls again, by another face */
          UT_CHECK(w.read(w.inner, kFront) == O::Solid);
        });
  }
  /* unknown, and nothing was ever stated: no column is added */
  Room w;
  w.r.a = w.h;
  UT_OK(cd::registerSceneCommands(w.r.rt)); /* for saving */
  check_untouched(w.r, [&] { UT_OK(w.mark(w.inner, kBack, O::Unknown)); });
  UT_CHECK(!w.has_column() && w.r.history.size() == 0);
}

/* The space has the value, but the regions are out of date: the rebuild is a
 * step. The same call after it is none. */
void test_only_a_rebuild()
{
  for (const O v : {O::Unknown, O::Solid}) {
    Room w;
    w.r.a = w.h;
    UT_OK(cd::registerSceneCommands(w.r.rt));
    if (v != O::Unknown) {
      UT_OK(w.mark(w.inner, kFront, v));
    }
    w.dirty();
    const ident::PersistentId h0 = w.hash();
    const int size = w.r.history.size();
    const uint32_t n = w.r.journal(w.h).undo_count();
    UT_OK(w.mark(w.inner, kFront, v));
    UT_CHECK(!w.k().regions_dirty && w.read(w.inner, kFront) == v && w.has_column() == (v != O::Unknown));
    UT_CHECK(w.r.journal(w.h).undo_count() == n + 1);
    undo_redo(w, h0, size);
    check_untouched(w.r, [&] { UT_OK(w.mark(w.inner, kFront, v)); });
    UT_OK(w.r.ex.undo(w.r.ctx));
    UT_CHECK(w.hash() == h0 && w.k().regions_dirty);
  }
}

/* ---- refusals ---- */

void test_outside()
{
  Room w;
  using enum cd::StatusCode;
  w.refused(w.inputs(w.ref(w.outer), kFront, O::Solid), InvalidArgument, "in front of this face is the outside");
  w.refused(w.inputs(w.ref(w.outer), kFront, O::Empty), InvalidArgument, "the outside");

  /* with dirty regions and an edit to redo: the edit can still be redone */
  w.dirty(0);
  UT_OK(w.r.run(w.r.sheet, w.h, 1));
  const ident::PersistentId after = w.hash();
  UT_OK(w.r.ex.undo(w.r.ctx));
  UT_CHECK(w.k().regions_dirty && w.r.journal(w.h).redo_count() == 1);
  w.refused(w.inputs(w.ref(w.outer), kFront, O::Solid), InvalidArgument, "the outside");
  UT_CHECK(w.k().regions_dirty);
  /* both sides of a sheet are the outside; the stale regions don't know it */
  w.refused(w.inputs(w.ref(sheet_face(0)), kBack, O::Solid), InvalidArgument, "behind this face is the outside");
  UT_OK(w.r.ex.redo(w.r.ctx));
  UT_CHECK(w.r.history.lastNotice().empty() && w.hash() == after);
}

void test_regions_fail()
{
  Room w(Col::None, Regions::CantBuild);
  w.refused(w.inputs(w.ref(w.inner), kBack, O::Solid), cd::StatusCode::FailedPrecondition,
            "can't be rebuilt (TouchingShell)");
  UT_CHECK(w.k().regions_dirty);
}

void test_not_a_face()
{
  Room w;
  using enum cd::StatusCode;
  const ident::PersistentId vert = w.k().verts.template get<".id">()[dcc::datapath_detail::nth_live(w.k(), Grp::Verts, 0)];
  w.refused(w.inputs(w.ref(test::pid(4242)), kBack, O::Solid), NotFound, "face: ");
  w.refused(w.inputs(w.ref(vert, "verts", nullptr), kBack, O::Solid), TypeMismatch, "isn't a face");
  w.refused(w.inputs(w.ref(vert, "verts"), kBack, O::Solid), TypeMismatch, "face: ");
  cd::StableRef block;
  block.owner = cd::OwnerKey::ofBlock(w.r.lib.get(w.h)->id());
  w.refused(w.inputs(block, kBack, O::Solid), TypeMismatch, "isn't a face");
  /* a face's id under a vertex path, and the other way round */
  w.refused(w.inputs(w.ref(w.inner, "verts", nullptr), kBack, O::Solid), NotFound, "face: ");
  w.refused(w.inputs(w.ref(vert), kBack, O::Solid), NotFound, "face: ");
}

void test_missing_inputs()
{
  Room w;
  cd::PropertyBag no_face = w.def->newInputs();
  UT_CHECK(no_face.set("value", cd::PropValue::ofEnum(1)).ok());
  w.refused(std::move(no_face), cd::StatusCode::FailedPrecondition, "needs input 'face'");
  /* not read as UNKNOWN, also right after a call that gave one */
  UT_OK(w.mark(w.inner, kBack, O::Solid));
  cd::PropertyBag no_value = w.def->newInputs();
  UT_CHECK(no_value.set("face", cd::PropValue::ofPointer(w.ref(w.inner))).ok());
  UT_CHECK(no_value.set("side", cd::PropValue::ofEnum(kBack)).ok());
  w.refused(std::move(no_value), cd::StatusCode::FailedPrecondition, "needs input 'value'");
}

void test_other_column()
{
  for (const Col col : {Col::OtherType, Col::OtherDefault}) {
    Room w(col);
    for (const O v : {O::Solid, O::Unknown}) {
      w.refused(w.inputs(w.ref(w.inner), kBack, v), cd::StatusCode::FailedPrecondition, "of another kind");
    }
    w.dirty();
    w.refused(w.inputs(w.ref(w.inner), kBack, O::Solid), cd::StatusCode::FailedPrecondition, "of another kind");
    UT_CHECK(w.k().regions_dirty);
  }
}

void test_can_run()
{
  Room w;
  auto can = [&](const cd::StableRef &f, int side = kBack) {
    return w.r.ex.canRun(w.r.ctx, *w.def, w.inputs(f, side, O::Solid)).ok();
  };
  UT_CHECK(can(w.ref(w.inner)));
  UT_CHECK(can(w.ref(w.outer), kFront)); /* only running it says that this is the outside */
  UT_CHECK(!can(w.ref(test::pid(4242))));
  const cd::StableRef was = w.ref(w.inner);
  UT_OK(w.r.run_delete(w.h));
  UT_CHECK(!can(was));
  UT_CHECK(!w.run(w.inputs(was, kBack, O::Solid)).ok());
}

/* ---- text, the read-only properties, dirty regions, files ---- */

void test_text()
{
  Room w;
  /* what forgedcc's faceAt gives */
  const std::string text = cd::formatRef(w.r.rt, w.ref(w.inner));
  UT_CHECK(text.find("@block(") == 0 && text.find("] : ubertopo.Face") != std::string::npos);
  cd::RawValue raw;
  raw.scalar.kind = cd::RawScalar::Kind::String;
  raw.scalar.text = text.c_str();
  const cd::PropertyDef face = cd::PropertyDef::pointerProp("face", cd::StructId::of(dcc::kFaceStruct));
  cd::Result<cd::PropValue> v = cd::parsePointer(w.r.ctx, face, raw);
  UT_CHECK(v.ok());
  if (v.ok()) {
    UT_OK(w.run(w.inputs(v->asPointer(), kBack, O::Empty)));
    UT_CHECK(w.read(w.inner, kBack) == O::Empty);
  }
}

void test_read_only()
{
  Room w;
  cd::Context c(&w.r.rt, &w.r.lib, dcc::complex_ref(w.r.lib, w.h));
  c.setExecutor(&w.r.ex);
  const ident::PersistentId before = w.hash();
  for (const int side : {kFront, kBack}) {
    const std::string p = Room::path(w.inner, side);
    UT_CHECK(!cd::setValueUndo(c, p, cd::PropValue::ofEnum(1)).ok());
    UT_CHECK(!cd::setValue(c, p, cd::PropValue::ofEnum(1)).ok());
    const cd::Result<cd::PropertyDef> d = cd::getMeta(c, p);
    UT_CHECK(d.ok() && d->hasAccess(cd::PropAccess::ReadOnly));
  }
  UT_CHECK(w.hash() == before && w.r.history.size() == 0);
}

void test_dirty_reads_unknown()
{
  Room w;
  UT_OK(w.mark(w.inner, kBack, O::Empty));
  UT_OK(w.mark(w.inner, kFront, O::Solid));
  w.dirty();
  for (const int side : {kFront, kBack}) {
    UT_CHECK(w.read(w.inner, side) == O::Unknown);
    UT_CHECK(w.read(w.outer, side) == O::Unknown); /* the outside too */
    UT_CHECK(w.read(sheet_face(0), side) == O::Unknown); /* a face with no region yet */
  }
  UT_OK(w.r.ex.undo(w.r.ctx));
  UT_CHECK(w.read(w.inner, kBack) == O::Empty && w.read(w.outer, kFront) == O::Empty);
}

void test_save_and_load()
{
  Room w, e;
  UT_OK(w.mark(w.inner, kBack, O::Empty));
  UT_OK(w.mark(w.inner, kFront, O::Solid));
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(w.r.lib);
  UT_CHECK(file.ok());
  if (!file.ok()) {
    return;
  }
  UT_OK(e.r.run_delete(e.h));
  cd::Library lib(&e.r.rt);
  UT_CHECK(cd::detail::loadLibrary(lib, std::span<const uint8_t>(file->data(), file->size()), {}).ok());
  cd::BlockHandle h;
  lib.forEach([&](cd::BlockHandle b, const cd::Datablock &d) {
    if (std::string_view(d.name().c_str()) == "Room") {
      h = b;
    }
  });
  UT_CHECK(bool(h));
  if (!h) {
    return;
  }
  cd::Context c(&e.r.rt, &lib, dcc::complex_ref(lib, h));
  cd::LinearHistory history;
  cd::CommandExecutor ex{&e.r.rt, &history};
  c.setExecutor(&ex);
  auto read = [&](int side) {
    const cd::Result<cd::PropValue> v = cd::getValue(c, Room::path(w.inner, side));
    return v.ok() ? O(v->asEnum()) : O(99);
  };
  UT_CHECK(read(kFront) == O::Solid && read(kBack) == O::Empty);
  cd::StableRef f = w.ref(w.inner);
  f.owner = cd::OwnerKey::ofBlock(lib.get(h)->id());
  UT_OK(ex.run(c, *e.def, e.inputs(f, kBack, O::Solid)).status());
  UT_CHECK(read(kBack) == O::Solid && read(kFront) == O::Solid);
  UT_OK(ex.undo(c));
  UT_CHECK(read(kBack) == O::Empty);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_mark_and_read();
  test_one_undo_step();
  test_group();
  test_nothing_to_change();
  test_only_a_rebuild();
  test_outside();
  test_regions_fail();
  test_not_a_face();
  test_missing_inputs();
  test_other_column();
  test_can_run();
  test_text();
  test_read_only();
  test_dirty_reads_unknown();
  test_save_and_load();
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
