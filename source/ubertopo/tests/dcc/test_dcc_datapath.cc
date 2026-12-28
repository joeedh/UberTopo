/* Stage D1 of plan 2026-11-30-datapath-undo (§3.3.1-§3.3.4): datapath writes
 * into a held complex, through ubertopo.complex.set.
 *
 * - setValueUndo on a face's custom column and a vertex's co undoes and redoes
 *   through the journal, never the setter;
 * - a raw setValue refuses outside an EditCommand's transaction;
 * - a gesture folds into one record, one transaction per tick;
 * - inside an EditCommand's transaction a write joins it; inside its exec but
 *   outside a transaction it fails the exec; a command without redo that sets a
 *   complex is refused (coredcc's re-run rule);
 * - paths are keyed by persistent ID and survive row changes;
 * - foldFrom refuses transactions that aren't adjacent.
 *
 * - a co that would bend a face is refused with what helps, and bends it in a
 *   complex that allows that, as setPositions does;
 * - a write of the value that is there, and a drag that ends where it began,
 *   are no undo step;
 * - keys: a badly spelled one is InvalidArgument, a duplicated ID ambiguous;
 * - a sub without redo, run inside an EditCommand's transaction, is refused. */

#include "dcc_rig.h"
#include "nothing_to_do.h"

#include "coredcc/api/change_bus.h"
#include "coredcc/api/resolve.h"
#include "coredcc/api/struct.h"
#include "coredcc/command/set_property.h"

#include <string>

namespace {

using dcc::ComplexSet;
using dcc::id_key;
namespace dd = dcc::datapath_detail;

/* A runtime owner whose `a` and `b` point at the rig's blocks. */
struct Dp {
  Rig r;
  std::unique_ptr<cd::Context> ctx;

  Dp()
  {
    cd::ApiRegistry &reg = r.rt.ext<cd::ApiRegistry>();
    cd::ApiStruct root("ut.DpRoot");
    for (int i = 0; i < 2; i++) {
      const cd::BlockHandle h = i == 0 ? r.a : r.b;
      cd::PointerAccessor p;
      p.get = [h](const cd::PointerRef &, cd::Context &c) { return dcc::complex_ref(*c.library(), h); };
      root.addPointer(cd::PropertyDef::pointerProp(i == 0 ? "a" : "b", cd::StructId::of(dcc::kComplexStruct)),
                      std::move(p));
    }
    UT_CHECK(reg.add(std::move(root)).ok());
    static int unused = 0;
    UT_CHECK(reg.addRuntimeOwner("ut.dpRoot", cd::StructId::of("ut.DpRoot"), []() {
                  return static_cast<void *>(&unused);
                }).ok());
    ctx = std::make_unique<cd::Context>(&r.rt, &r.lib, reg.runtimeOwner("ut.dpRoot"));
    ctx->setExecutor(&r.ex);
  }

  const Complex<C> &k(cd::BlockHandle h)
  {
    return r.data(h).complex();
  }
  /* the ID of the first live face / vertex */
  ident::PersistentId face_id(cd::BlockHandle h, int nth = 0)
  {
    const uint32_t row = dd::nth_live(k(h), Grp::Faces, nth);
    return k(h).faces.template get<".id">()[row];
  }
  ident::PersistentId vert_id(cd::BlockHandle h, int nth = 0)
  {
    const uint32_t row = dd::nth_live(k(h), Grp::Verts, nth);
    return k(h).verts.template get<".id">()[row];
  }
  /* a free vertex, added by a command, whose co can move without breaking a
   * face's planarity: the newest live vertex */
  ident::PersistentId free_vert(cd::BlockHandle h)
  {
    UT_CHECK(r.run(r.add, h, 900).ok());
    return vert_id(h, int(k(h).verts.live_count()) - 1);
  }
  std::string face_path(const char *blk, ident::PersistentId id)
  {
    return std::string(blk) + ".faces[\"" + id_key(id) + "\"].weight";
  }
  std::string vert_path(const char *blk, ident::PersistentId id)
  {
    return std::string(blk) + ".verts[\"" + id_key(id) + "\"].co";
  }
  double get(const std::string &path)
  {
    cd::Result<cd::PropValue> v = cd::getValue(*ctx, path);
    UT_CHECK(v.ok());
    return v.ok() ? v->asFloat() : -1;
  }
  cd::Status set(const std::string &path, double v, uint64_t gesture = 0)
  {
    return cd::setValueUndo(*ctx, path, cd::PropValue::ofFloat(v), gesture);
  }
  cd::Status set_co(const std::string &path, double x, double y, double z, uint64_t gesture = 0)
  {
    const double c[3] = {x, y, z};
    return cd::setValueUndo(
        *ctx, path, cd::PropValue::ofComponents(cd::valueTypeFor(cd::PropKind::Vec3), c), gesture);
  }
  const char *head_name()
  {
    cd::CommandRecord *h = r.history.head();
    return h ? h->def().name().c_str() : "";
  }
  void no_clears(cd::BlockHandle h)
  {
    const auto &c = r.data(h).journal_cell().clears;
    UT_CHECK(c.uncommanded == 0 && c.refused == 0 && c.drag == 0);
  }
  /* the bytes the head command's transactions take, by the journal */
  uint64_t txn_bytes_of(const ComplexSet &cs)
  {
    uint64_t n = 0;
    for (const TxnHandle &h : cs.handles()) {
      n += cs.cell()->journal.txn_bytes(h.id);
    }
    return n;
  }
};

/* ---- commands for the in-exec cases ---- */

/* edit(): mode 0 writes through setValueUndo inside its transaction; mode 1
 * calls setValueUndo in its exec, outside any transaction; mode 2 runs
 * g_sub (a command without redo that calls setValueUndo) as a sub-command from
 * inside its transaction. */
std::string g_path;
int g_mode = 0;
const cd::CommandDef *g_sub = nullptr;
struct DpEdit : TestEdit<DpEdit> {
  static constexpr const char *kLabel = "ut.dpEdit";
  cd::Status body(dcc::EditSession<C> &s, cd::Context &ctx)
  {
    if (g_mode == 1) {
      return cd::setValueUndo(ctx, g_path, cd::PropValue::ofFloat(7));
    }
    if (g_mode == 2) {
      return s.txn_status("dp", [&](topo::Editor<C> &) {
        return ctx.executor()->runSub(ctx, *g_sub, g_sub->newInputs()).status();
      });
    }
    return s.txn_status("dp", [&](topo::Editor<C> &) { return cd::setValueUndo(ctx, g_path, cd::PropValue::ofFloat(5)); });
  }
  static cd::lbt::Struct<DpEdit> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<DpEdit>("ut::DpEdit", sizeof(DpEdit));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

/* A script-style command: no redo slot, so it is re-run on redo; it sets a
 * complex member, which coredcc's re-run rule refuses (complex.set has a redo
 * slot and isn't RerunSafe). */
struct DpScript {
  cd::Status canRun(cd::Context &) const
  {
    return cd::Status();
  }
  cd::Status exec(cd::Context &ctx)
  {
    return cd::setValueUndo(ctx, g_path, cd::PropValue::ofFloat(9));
  }
  void undo(cd::Context &) {}
  uint64_t byteSize() const
  {
    return 0;
  }
  void discard() {}
  static cd::lbt::Struct<DpScript> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<DpScript>("ut::DpScript", sizeof(DpScript));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/* ---- cases ---- */

void test_set_undo_redo()
{
  Dp d;
  const std::string fp = d.face_path("a", d.face_id(d.r.a));
  const std::string vp = d.vert_path("a", d.free_vert(d.r.a));
  const ident::PersistentId h0 = content_hash(d.k(d.r.a));
  const int size0 = d.r.history.size();

  dd::setter_calls = 0;
  UT_CHECK(d.set(fp, 2.5).ok());
  UT_CHECK(d.get(fp) == 2.5 && std::string(d.head_name()) == dcc::kComplexSetCommand);
  const cd::Status sc = d.set_co(vp, 0.5, 0.25, 0.125);
  UT_CHECK(sc.ok());
  if (!sc.ok()) {
    fprintf(stderr, "  set_co: %s\n", sc.message());
  }
  UT_CHECK(d.r.history.size() == size0 + 2 && dd::setter_calls == 2);
  const ident::PersistentId h2 = content_hash(d.k(d.r.a));
  d.r.check();

  /* undo and redo are the journal's: the setter isn't called */
  UT_CHECK(d.r.undo().ok() && d.r.undo().ok());
  UT_CHECK(content_hash(d.k(d.r.a)) == h0 && d.get(fp) == 0.0);
  UT_CHECK(d.r.redo().ok() && d.r.redo().ok());
  UT_CHECK(content_hash(d.k(d.r.a)) == h2 && d.get(fp) == 2.5);
  UT_CHECK(dd::setter_calls == 2);
  d.r.check();
  d.no_clears(d.r.a);
}

void test_raw_set_refused()
{
  Dp d;
  const std::string fp = d.face_path("a", d.face_id(d.r.a));
  const uint64_t v0 = d.k(d.r.a).version();
  const cd::Status s = cd::setValue(*d.ctx, fp, cd::PropValue::ofFloat(3));
  UT_CHECK(s.code() == cd::StatusCode::FailedPrecondition);
  UT_CHECK(std::string(s.message()).find("use setValueUndo") != std::string::npos);
  UT_CHECK(d.k(d.r.a).version() == v0 && d.get(fp) == 0.0);
}

void test_gesture_folds()
{
  Dp d;
  const std::string fp = d.face_path("a", d.face_id(d.r.a));
  const ident::PersistentId h0 = content_hash(d.k(d.r.a));
  const int size0 = d.r.history.size();
  const uint64_t g = cd::beginGesture(d.r.rt);
  /* the first tick writes the value already there, which is no step. Neither is
   * the second of two ticks with one value, and the gesture goes on after it */
  UT_CHECK(d.set(fp, 0.0, g).ok() && d.r.history.size() == size0);
  for (int i = 1; i <= 20; i++) {
    UT_CHECK(d.set(fp, 0.1 * i, g).ok());
    UT_CHECK(d.set(fp, 0.1 * i, g).ok());
    cd::CommandRecord *head = d.r.history.head();
    const ComplexSet *cs = head ? head->command().as<ComplexSet>() : nullptr;
    UT_CHECK(cs && cs->byteSize() == d.txn_bytes_of(*cs));
  }
  UT_CHECK(d.r.history.size() == size0 + 1);
  const ComplexSet *cs = d.r.history.head()->command().as<ComplexSet>();
  UT_CHECK(cs && cs->handles().size() == 20); /* one transaction for each tick that changed the value */
  if (cs && cs->handles().size() != 20) {
    fprintf(stderr, "  gesture: %zu handles\n", cs->handles().size());
  }
  UT_CHECK(std::abs(d.get(fp) - 2.0) < 1e-6);
  /* one undo step; cancelGesture restores the hash */
  UT_CHECK(cd::cancelGesture(*d.ctx, g).ok());
  UT_CHECK(content_hash(d.k(d.r.a)) == h0 && d.r.history.size() == size0);
  d.no_clears(d.r.a);
}

/* the value that is there: no step, for a column's value and for a position */
void test_same_value()
{
  {
    Dp d;
    const std::string fp = d.face_path("a", d.face_id(d.r.a));
    check_nothing_to_do(
        d.r, [&] { UT_CHECK(d.set(fp, 0.1).ok()); }, /* f32: not 0.1 exactly */
        [&] { UT_CHECK(d.set(fp, 0.1).ok()); });
    d.no_clears(d.r.a);
  }
  Dp d;
  const std::string vp = d.vert_path("a", d.free_vert(d.r.a));
  check_nothing_to_do(
      d.r, [&] { UT_CHECK(d.set_co(vp, 0.5, 0.25, 0.0).ok()); },
      [&] { UT_CHECK(d.set_co(vp, 0.5, 0.25, 0.0).ok()); });
  /* -0 in place of 0 is a change */
  const std::string fp2 = d.face_path("a", d.face_id(d.r.a, 1));
  const auto z = [&] { return cd::getValue(*d.ctx, vp)->component(2); };
  const int size = d.r.history.size();
  UT_CHECK(!std::signbit(d.get(fp2)) && d.set(fp2, -0.0).ok() && std::signbit(d.get(fp2)));
  UT_CHECK(!std::signbit(z()) && d.set_co(vp, 0.5, 0.25, -0.0).ok() && std::signbit(z()));
  UT_CHECK(d.r.history.size() == size + 2);
  UT_CHECK(d.r.undo().ok() && d.r.undo().ok() && !std::signbit(d.get(fp2)) && !std::signbit(z()));
  UT_CHECK(d.r.redo().ok() && d.r.redo().ok() && std::signbit(d.get(fp2)) && std::signbit(z()));
  d.r.check();
  d.no_clears(d.r.a);
}

void test_in_exec()
{
  Dp d;
  cd::Result<const cd::CommandDef *> rd = cd::addNativeCommand<DpEdit>(
      d.r.rt, cd::CommandDef("ut.dpEdit").input(cd::PropertyDef::pointerProp("block", cd::StructId())));
  cd::Result<const cd::CommandDef *> rs = cd::addNativeCommand<DpScript>(d.r.rt, cd::CommandDef("ut.dpScript"));
  UT_CHECK(rd.ok() && rs.ok());
  if (!rd.ok() || !rs.ok()) {
    fprintf(stderr, "  register: %s / %s\n", rd.status().message(), rs.status().message());
    return;
  }
  const cd::CommandDef *dp_edit = *rd, *dp_script = *rs;
  g_path = d.face_path("a", d.face_id(d.r.a));

  /* inside the transaction: the write joins it (one handle) */
  g_mode = 0;
  cd::PropertyBag in = dp_edit->newInputs();
  UT_CHECK(in.set("block", block_ptr(d.r.lib, d.r.a)).ok());
  UT_CHECK(d.r.ex.run(*d.ctx, *dp_edit, in).ok());
  UT_CHECK(d.get(g_path) == 5.0 && std::string(d.head_name()) == "ut.dpEdit");
  const DpEdit *de = d.r.history.head()->command().as<DpEdit>();
  UT_CHECK(de && de->handles().size() == 1 && d.r.history.head()->subCount() == 0);
  UT_CHECK(d.r.undo().ok() && d.get(g_path) == 0.0 && d.r.redo().ok() && d.get(g_path) == 5.0);

  /* in exec but outside a transaction: complex.set runs as a sub and refuses
   * (another edit command is running on this complex), so the exec fails */
  g_mode = 1;
  const int size = d.r.history.size();
  const ident::PersistentId h = content_hash(d.k(d.r.a));
  UT_CHECK(!d.r.ex.run(*d.ctx, *dp_edit, in).ok());
  UT_CHECK(d.r.history.size() == size && content_hash(d.k(d.r.a)) == h);

  /* a sub without redo, run from inside the transaction: the handler refuses
   * it (the innermost record isn't the write scope's owner), so the parent's
   * exec fails */
  g_mode = 2;
  g_sub = dp_script;
  const cd::Status sub = d.r.ex.run(*d.ctx, *dp_edit, in).status();
  UT_CHECK(!sub.ok() && std::string(sub.message()).find("isn't that command") != std::string::npos);
  UT_CHECK(d.r.history.size() == size && content_hash(d.k(d.r.a)) == h);

  /* a command without redo that sets a complex: refused by the re-run rule */
  UT_CHECK(!d.r.ex.run(*d.ctx, *dp_script, dp_script->newInputs()).ok());
  UT_CHECK(d.r.history.size() == size && content_hash(d.k(d.r.a)) == h);
  d.r.check();
  d.no_clears(d.r.a);
}

void test_watcher()
{
  Dp d;
  const std::string fp = d.face_path("a", d.face_id(d.r.a));
  const cd::OwnerKey owner = cd::OwnerKey::ofBlock(d.r.lib.get(d.r.a)->id());
  int seen = 0;
  cd::ScopedConnection c = d.r.rt.ext<cd::ChangeBus>().addListener([&](const cd::OwnerKey *o) {
    if (o && *o == owner) {
      seen++;
    }
  });
  UT_CHECK(d.set(fp, 1.0).ok());
  const int after_exec = seen;
  UT_CHECK(after_exec > 0);
  UT_CHECK(d.r.undo().ok() && seen > after_exec);
  const int after_undo = seen;
  UT_CHECK(d.r.redo().ok() && seen > after_undo);
}

void test_keys()
{
  Dp d;
  const ident::PersistentId fid = d.face_id(d.r.a);
  const std::string fp = d.face_path("a", fid);
  /* a full 128-bit ID round-trips through a canonical path */
  UT_CHECK(fid.hi != 0 && fid.lo != 0);
  cd::Result<cd::ResolvedPath> rp = cd::resolve(*d.ctx, fp);
  UT_CHECK(rp.ok());
  if (rp.ok()) {
    bool has_key = false;
    for (const cd::KeySegment &s : rp->canonical.key) {
      has_key |= s.kind == cd::KeySegment::Kind::StringKey && std::string(s.text.c_str()) == id_key(fid);
    }
    UT_CHECK(has_key);
    UT_CHECK(cd::resolve(*d.ctx, rp->canonical).ok());
  }
  ident::PersistentId back;
  UT_CHECK(dcc::parse_id_key(id_key(fid), &back) && back == fid);

  /* other spellings and unknown IDs don't resolve */
  std::string upper = id_key(fid);
  for (char &ch : upper) {
    ch = char(std::toupper(ch));
  }
  const std::string bad[] = {"a.faces[\"" + upper + "\"].weight",
                             "a.faces[\"0x" + id_key(fid).substr(2) + "\"].weight",
                             "a.faces[\"" + id_key(fid).substr(1) + "\"].weight",
                             "a.faces[\"" + id_key(ident::PersistentId{1, 2}) + "\"].weight"};
  for (int i = 0; i < 4; i++) {
    const cd::StatusCode want = i < 3 ? cd::StatusCode::InvalidArgument : cd::StatusCode::NotFound;
    UT_CHECK(cd::getValue(*d.ctx, bad[i]).status().code() == want);
    UT_CHECK(cd::setValueUndo(*d.ctx, bad[i], cd::PropValue::ofFloat(1)).code() == want);
  }

  /* a path keeps naming its vertex after rows change: add a vertex (a new
   * row), undo, redo */
  const ident::PersistentId vid = d.free_vert(d.r.a);
  const std::string vp = d.vert_path("a", vid);
  UT_CHECK(d.set_co(vp, 0.5, 0.5, 0.5).ok());
  UT_CHECK(d.r.run(d.r.add, d.r.a, 1).ok());
  UT_CHECK(d.r.undo().ok() && d.r.undo().ok() && d.r.redo().ok());
  cd::Result<cd::PropValue> co = cd::getValue(*d.ctx, vp);
  UT_CHECK(co.ok() && co->component(0) == 0.5);
  UT_CHECK(d.r.redo().ok());
  co = cd::getValue(*d.ctx, vp);
  UT_CHECK(co.ok() && co->component(2) == 0.5);
  d.r.check();

  /* a duplicated ID (an outside write, through the backdoor): ambiguous,
   * never one of the two */
  {
    auto k = dcc::test_access::mutable_complex(d.r.data(d.r.b));
    k->faces.template get<".id">().set(dd::nth_live(*k, Grp::Faces, 1), d.face_id(d.r.b, 0));
  }
  unowned_writes()[&d.k(d.r.b)]++;
  const std::string dup = d.face_path("b", d.face_id(d.r.b, 0));
  const cd::Status amb = cd::getValue(*d.ctx, dup).status();
  UT_CHECK(amb.code() == cd::StatusCode::FailedPrecondition &&
           std::string(amb.message()).find("ambiguous persistent ID") != std::string::npos);
}

/* co follows setPositions' rule for bent faces */
void test_co_bends()
{
  constexpr double kU = 1.0 / 256; /* the rig's box is [0, 4]^3 in these units */
  for (const bool projectable : {false, true}) {
    Dp d;
    if (projectable) {
      dcc::test_access::mutable_complex(d.r.data(d.r.a))->set_allows_projectable(true);
      unowned_writes()[&d.k(d.r.a)]++;
    }
    ident::PersistentId corner;
    d.k(d.r.a).verts.for_each_live([&](uint32_t v) {
      const auto p = d.k(d.r.a).pos(topo::VertRef(v));
      corner = p[0] == 4 * kU && p[1] == 4 * kU && p[2] == 4 * kU ? d.k(d.r.a).vert_id(topo::VertRef(v)) : corner;
    });
    const std::string path = d.vert_path("a", corner);
    const ident::PersistentId h0 = content_hash(d.k(d.r.a));
    /* rounding doesn't bend a face */
    UT_CHECK(d.set_co(path, 4 * kU, 4 * kU, 4 * kU + 1e-17).ok() && d.r.undo().ok());
    UT_CHECK(content_hash(d.k(d.r.a)) == h0);
    const cd::Status s = d.set_co(path, 4 * kU, 4 * kU, 5 * kU);
    if (projectable) {
      UT_CHECK(s.ok() && validate(d.k(d.r.a), topo::ValidateLevel::Global).ok());
      UT_CHECK(d.r.undo().ok() && content_hash(d.k(d.r.a)) == h0);
      continue;
    }
    const std::string m = s.message();
    UT_CHECK(s.code() == cd::StatusCode::FailedPrecondition && content_hash(d.k(d.r.a)) == h0);
    UT_CHECK(m.find("NonPlanarFace at face ") != std::string::npos);
    UT_CHECK(m.find("the move would bend this face by 0.0009") != std::string::npos);
    UT_CHECK(m.find("or move its corners together with ubertopo.complex.setPositions") != std::string::npos);
  }
}

/* foldFrom on hand-made commands: transactions with another between them
 * aren't adjacent, and don't fold. */
void test_fold_adjacency()
{
  Dp d;
  const std::string fp = d.face_path("a", d.face_id(d.r.a));
  const std::string fp2 = d.face_path("a", d.face_id(d.r.a, 1));
  auto make = [&](const std::string &path, double v, uint64_t g) {
    ComplexSet *cs = litestl::alloc::New<ComplexSet>("ut::ComplexSet");
    cs->path = *cd::parsePath(path);
    cs->value = cd::PropValue::ofFloat(v);
    cs->ref = cd::resolve(*d.ctx, path)->canonical;
    cs->gesture = g;
    cd::Result<cd::Owned<cd::Command>> o = cd::own<cd::Command>(d.r.rt, "ubertopo.complex.set#impl", cs);
    UT_CHECK(o.ok());
    return std::move(o).value();
  };
  const uint64_t g = cd::beginGesture(d.r.rt);
  cd::Owned<cd::Command> x = make(fp, 1, g), z = make(fp2, 2, g), y = make(fp, 3, g);
  UT_CHECK(x->exec(*d.ctx).ok() && z->exec(*d.ctx).ok() && y->exec(*d.ctx).ok());
  UT_CHECK(x->foldKey() == y->foldKey() && x->foldKey() != 0);
  UT_CHECK(!x->foldFrom(y.get())); /* z's transaction is between */
  UT_CHECK(x->as<ComplexSet>()->handles().size() == 1 && y->as<ComplexSet>()->handles().size() == 1);
  /* adjacent: folds, and the size is re-measured */
  cd::Owned<cd::Command> w = make(fp, 4, g);
  UT_CHECK(w->exec(*d.ctx).ok());
  UT_CHECK(y->foldFrom(w.get()));
  const ComplexSet *ys = y->as<ComplexSet>();
  UT_CHECK(ys->handles().size() == 2 && w->as<ComplexSet>()->handles().empty());
  UT_CHECK(ys->byteSize() == d.txn_bytes_of(*ys));
  for (cd::Owned<cd::Command> *c : {&w, &y, &z, &x}) {
    (*c)->discard();
  }
}

/* ---- the kit ---- */

void test_kit()
{
  cd::Runtime rt;
  cd::Result<const cd::Kit *> k = rt.kits().add(dcc::ubertopo_kit());
  UT_CHECK(k.ok());
  if (!k.ok()) {
    fprintf(stderr, "  %s\n", k.status().message());
    return;
  }
  UT_CHECK((*k)->state() == cd::KitState::Loaded);
  UT_CHECK((*k)->def().versionNumber() == 1);
  UT_CHECK(rt.kits().find("ubertopo") == *k);
  /* it registered the block type, the struct and the commands, and owns them */
  UT_CHECK((*k)->ownedCount() > 0);
  UT_CHECK(rt.ext<cd::BlockTypeRegistry>().find(dcc::complex_type<double>()) != nullptr);
  UT_CHECK(rt.ext<cd::ApiRegistry>().find(cd::StructId::of(dcc::kComplexStruct)) != nullptr);
  UT_CHECK(rt.ext<cd::CommandRegistry>().find(dcc::kComplexSetCommand) != nullptr);
  UT_CHECK(rt.ext<cd::CommandRegistry>().find(dcc::kComplexNewObjectCommand) != nullptr);
  UT_CHECK(rt.validateAll().ok());
  /* a second add of the same id is refused */
  UT_CHECK(!rt.kits().add(dcc::ubertopo_kit()).ok());
}

/* ---- D4: the preflight (§3.3.6) ---- */

struct Hashes {
  ident::PersistentId a, b;
  bool operator==(const Hashes &o) const
  {
    return a == o.a && b == o.b;
  }
};
Hashes hashes(Dp &d)
{
  return {content_hash(d.k(d.r.a)), content_hash(d.k(d.r.b))};
}
uint64_t refused_clears(Dp &d)
{
  return d.r.data(d.r.a).journal_cell().clears.refused + d.r.data(d.r.b).journal_cell().clears.refused;
}

/* Two unfolded complex.set on one complex in a group: B's transaction is
 * above A's, so A's check must look below it (the pass's counter). */
void test_preflight_two_on_one()
{
  Dp d;
  const std::string f0 = d.face_path("a", d.face_id(d.r.a, 0));
  const std::string f1 = d.face_path("a", d.face_id(d.r.a, 1));
  const Hashes h0 = hashes(d);
  UT_CHECK(d.r.ex.beginGroup(d.r.ctx, "ut.group").ok());
  UT_CHECK(d.set(f0, 1).ok() && d.set(f1, 2).ok());
  UT_CHECK(d.r.ex.openGroup() && d.r.ex.openGroup()->subCount() == 2); /* not folded */
  UT_CHECK(d.r.ex.endGroup(d.r.ctx).ok());
  const Hashes h2 = hashes(d);
  for (int i = 0; i < 2; i++) {
    const cd::Status u = d.r.ex.undo(d.r.ctx);
    UT_CHECK(u.ok() && d.r.history.lastNotice().empty());
    if (!u.ok()) {
      fprintf(stderr, "  undo: %s\n", u.message());
    }
    UT_CHECK(hashes(d) == h0 && d.get(f0) == 0.0 && d.get(f1) == 0.0);
    UT_CHECK(d.r.ex.redo(d.r.ctx).ok() && d.r.history.lastNotice().empty());
    UT_CHECK(hashes(d) == h2 && d.get(f0) == 1.0 && d.get(f1) == 2.0);
  }
  d.r.check();
  d.no_clears(d.r.a);
}

/* [complex.set on X, delete X]: at the preflight X isn't Live; undoing the
 * delete restores it before the set's undo acts */
void test_preflight_set_then_delete()
{
  Dp d;
  const std::string fb = d.face_path("b", d.face_id(d.r.b));
  const Hashes h0 = hashes(d);
  UT_CHECK(d.r.ex.beginGroup(d.r.ctx, "ut.group").ok());
  UT_CHECK(d.set(fb, 3).ok());
  UT_CHECK(d.r.run_delete(d.r.b).ok());
  UT_CHECK(d.r.ex.endGroup(d.r.ctx).ok());
  UT_CHECK(d.r.lib.get(d.r.b)->state() == cd::BlockState::InHistory);
  for (int i = 0; i < 2; i++) {
    const cd::Status u = d.r.ex.undo(d.r.ctx);
    UT_CHECK(u.ok() && d.r.history.lastNotice().empty());
    if (!u.ok()) {
      fprintf(stderr, "  undo: %s\n", u.message());
    }
    UT_CHECK(d.r.lib.get(d.r.b)->state() == cd::BlockState::Live);
    UT_CHECK(hashes(d) == h0);
    UT_CHECK(d.r.ex.redo(d.r.ctx).ok() && d.r.history.lastNotice().empty());
    UT_CHECK(d.r.lib.get(d.r.b)->state() == cd::BlockState::InHistory);
  }
  d.no_clears(d.r.a);
}

/* [duplicate X, complex.set on the copy]: at the redo's preflight the copy
 * isn't Live; redoing the duplicate restores it before the set's redo acts */
void test_preflight_duplicate_then_set()
{
  Dp d;
  UT_CHECK(d.r.ex.beginGroup(d.r.ctx, "ut.group").ok());
  const cd::BlockHandle copy = d.r.run_duplicate(d.r.a);
  UT_CHECK(bool(copy));
  if (!copy) {
    d.r.ex.endGroup(d.r.ctx).ignore();
    return;
  }
  cd::Context cctx(&d.r.rt, &d.r.lib, dcc::complex_ref(d.r.lib, copy));
  cctx.setExecutor(&d.r.ex);
  const std::string fc = "faces[\"" + id_key(d.face_id(copy)) + "\"].weight";
  UT_CHECK(cd::setValueUndo(cctx, fc, cd::PropValue::ofFloat(4)).ok());
  UT_CHECK(d.r.ex.endGroup(d.r.ctx).ok());
  const ident::PersistentId hc = content_hash(d.k(copy));
  const ident::PersistentId ha = content_hash(d.k(d.r.a));
  for (int i = 0; i < 2; i++) {
    UT_CHECK(d.r.ex.undo(d.r.ctx).ok() && d.r.history.lastNotice().empty());
    UT_CHECK(d.r.lib.get(copy)->state() == cd::BlockState::InHistory);
    const cd::Status r = d.r.ex.redo(d.r.ctx);
    UT_CHECK(r.ok() && d.r.history.lastNotice().empty());
    if (!r.ok()) {
      fprintf(stderr, "  redo: %s\n", r.message());
    }
    UT_CHECK(d.r.lib.get(copy)->state() == cd::BlockState::Live);
    UT_CHECK(content_hash(d.k(copy)) == hc && content_hash(d.k(d.r.a)) == ha);
  }
  d.no_clears(d.r.a);
  d.no_clears(copy);
}

/* A group over two complexes, one with a transaction left open: the whole
 * undo refuses (an ordinary refusal: closing it lets the undo pass) */
void test_preflight_open_txn()
{
  Dp d;
  const std::string fa = d.face_path("a", d.face_id(d.r.a));
  const std::string fb = d.face_path("b", d.face_id(d.r.b));
  const Hashes h0 = hashes(d);
  UT_CHECK(d.r.ex.beginGroup(d.r.ctx, "ut.group").ok());
  UT_CHECK(d.set(fa, 1).ok() && d.set(fb, 2).ok());
  UT_CHECK(d.r.ex.endGroup(d.r.ctx).ok());
  const Hashes h2 = hashes(d);
  UT_CHECK(dcc::test_access::mutable_editor(d.r.data(d.r.a))->begin("ut.open") == EditCode::Ok);
  const cd::Status u = d.r.ex.undo(d.r.ctx);
  UT_CHECK(u.code() == cd::StatusCode::FailedPrecondition);
  /* refused by the preflight, before B's undo acted: not an act's failure
   * that D5 rolled forward */
  UT_CHECK(std::string(u.message()).find("can't be undone") != std::string::npos);
  UT_CHECK(std::string(u.message()).find("redone") == std::string::npos);
  UT_CHECK(d.r.history.canUndo() && d.r.history.lastNotice().empty());
  UT_CHECK(hashes(d) == h2 && refused_clears(d) == 0);
  dcc::test_access::mutable_editor(d.r.data(d.r.a))->rollback();
  UT_CHECK(d.r.ex.undo(d.r.ctx).ok() && hashes(d) == h0);
  d.r.check();
  d.no_clears(d.r.a);
  d.no_clears(d.r.b);
}

/* Each HistoryLost cause on A, in a group [set on A, set on B]: undo stops at
 * a barrier with a notice; neither complex's work is undone, and no journal
 * is cleared. */
void test_preflight_history_lost()
{
  enum Cause { Generation, Unowned, Stale, Schema };
  /* A column added from outside moves the complex's version too, so the stale
   * check answers before the column-set one (which mirrors the editor's undo
   * and stays as a guard) */
  const char *expect[] = {"was cleared", "in the way", "was changed outside", "was changed outside"};
  for (Cause cause : {Generation, Unowned, Stale, Schema}) {
    Dp d;
    const std::string fa = d.face_path("a", d.face_id(d.r.a));
    const std::string fb = d.face_path("b", d.face_id(d.r.b));
    UT_CHECK(d.r.ex.beginGroup(d.r.ctx, "ut.group").ok());
    UT_CHECK(d.set(fa, 1).ok() && d.set(fb, 2).ok());
    UT_CHECK(d.r.ex.endGroup(d.r.ctx).ok());
    switch (cause) {
      case Generation: /* a NoUndo edit above another clears the journal */
        UT_CHECK(d.r.run(d.r.add_noundo, d.r.a, 5).ok());
        break;
      case Unowned: /* a commit through the editor, without a command */
        UT_CHECK(dcc::test_access::mutable_editor(d.r.data(d.r.a))->rebuild_regions() == EditCode::Ok);
        break;
      case Stale: /* a write from outside the editor */
        dcc::test_access::mutable_complex(d.r.data(d.r.a))
            ->verts.group()
            .template find<litestl::attr::Column<int32_t>>("tag")
            ->set(0, 7);
        break;
      case Schema: /* a column added from outside the editor */
        dcc::test_access::mutable_complex(d.r.data(d.r.a))
            ->faces.group()
            .template ensure<litestl::attr::Column<float>>("ut_extra", 0.0f);
        break;
    }
    const Hashes h = hashes(d);
    const uint64_t ga = d.r.gen(d.r.a), gb = d.r.gen(d.r.b);
    const uint64_t refused = refused_clears(d);
    UT_CHECK(d.r.ex.undo(d.r.ctx).ok());
    const std::string notice(d.r.history.lastNotice());
    UT_CHECK(notice.find(expect[cause]) != std::string::npos);
    if (notice.find(expect[cause]) == std::string::npos) {
      fprintf(stderr, "  cause %d: notice \"%s\"\n", int(cause), notice.c_str());
    }
    UT_CHECK(!d.r.history.canUndo());
    UT_CHECK(hashes(d) == h && d.get(fa) == 1.0 && d.get(fb) == 2.0);
    UT_CHECK(d.r.gen(d.r.a) == ga && d.r.gen(d.r.b) == gb && refused_clears(d) == refused);
  }
}

/* ---- D6: ubertopo.complex.drag (§3.3.7) ---- */

cd::Status begin_drag(Dp &d, cd::BlockHandle h)
{
  const cd::CommandDef *def = d.r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexDragCommand);
  UT_CHECK(def != nullptr);
  cd::PropertyBag in = def->newInputs();
  UT_CHECK(in.set("block", block_ptr(d.r.lib, h)).ok());
  return d.r.ex.beginInteractive(*d.ctx, *def, std::move(in));
}
cd::Status write_f(Dp &d, const std::string &path, double v)
{
  return cd::writeInteractive(*d.ctx, path, cd::PropValue::ofFloat(v));
}
cd::Status write_co(Dp &d, const std::string &path, double x, double y, double z)
{
  const double c[3] = {x, y, z};
  return cd::writeInteractive(*d.ctx, path, cd::PropValue::ofComponents(cd::valueTypeFor(cd::PropKind::Vec3), c));
}
double co_x(Dp &d, const std::string &path)
{
  cd::Result<cd::PropValue> v = cd::getValue(*d.ctx, path);
  UT_CHECK(v.ok());
  return v.ok() ? v->component(0) : -1;
}
const dcc::ComplexDrag *open_drag(Dp &d)
{
  cd::Command *c = d.r.ex.interactiveCommand();
  return c ? c->as<dcc::ComplexDrag>() : nullptr;
}

/* Two paths per tick: both are kept; the drag is one record and one
 * transaction; undo and redo go along the hash chain. */
void test_drag_two_paths()
{
  Dp d;
  const std::string fa = d.face_path("a", d.face_id(d.r.a));
  const std::string vp = d.vert_path("a", d.free_vert(d.r.a));
  const Hashes h0 = hashes(d);
  const int size0 = d.r.history.size();
  const uint32_t txns0 = d.r.journal(d.r.a).undo_count();
  dd::setter_calls = 0;
  UT_CHECK(begin_drag(d, d.r.a).ok());
  for (int tick = 1; tick <= 5; tick++) {
    UT_CHECK(write_f(d, fa, tick).ok());
    UT_CHECK(write_co(d, vp, 0.1 * tick, 0.25, 0.125).ok());
    /* the face's weight wasn't lost when the vertex was written */
    UT_CHECK(d.get(fa) == double(tick) && std::abs(co_x(d, vp) - 0.1 * tick) < 1e-12);
  }
  /* one path written alone keeps the other's latest value */
  UT_CHECK(write_f(d, fa, 9).ok());
  UT_CHECK(d.get(fa) == 9.0 && std::abs(co_x(d, vp) - 0.5) < 1e-12);
  UT_CHECK(open_drag(d) && open_drag(d)->kept_count() == 2);
  UT_CHECK(d.r.ex.commit(*d.ctx).ok());
  const Hashes h1 = hashes(d);
  UT_CHECK(d.r.history.size() == size0 + 1 && std::string(d.head_name()) == dcc::kComplexDragCommand);
  UT_CHECK(d.r.journal(d.r.a).undo_count() == txns0 + 1);
  d.r.check();
  UT_CHECK(d.r.undo().ok() && hashes(d) == h0 && d.get(fa) == 0.0);
  UT_CHECK(d.r.redo().ok() && hashes(d) == h1 && d.get(fa) == 9.0);
  d.r.check();
  d.no_clears(d.r.a);
}

/* cancel, undo during the drag, a path into another complex, an outside
 * write */
void test_drag_ends()
{
  {
    Dp d;
    const std::string fa = d.face_path("a", d.face_id(d.r.a));
    const Hashes h0 = hashes(d);
    const int size0 = d.r.history.size();
    UT_CHECK(begin_drag(d, d.r.a).ok() && write_f(d, fa, 3).ok());
    UT_CHECK(d.r.ex.cancel(*d.ctx).ok());
    UT_CHECK(hashes(d) == h0 && d.r.history.size() == size0);
    d.r.check();
    /* undo during the drag cancels it */
    UT_CHECK(begin_drag(d, d.r.a).ok() && write_f(d, fa, 4).ok());
    UT_CHECK(d.r.ex.undo(*d.ctx).ok());
    UT_CHECK(!d.r.ex.interactiveOpen() && hashes(d) == h0 && d.r.history.size() == size0);
    d.r.check();
    d.no_clears(d.r.a);
  }
  {
    /* a path into another complex is refused; the drag stays where its last
     * good tick left it, and commits that */
    Dp d;
    const std::string fa = d.face_path("a", d.face_id(d.r.a));
    const std::string fb = d.face_path("b", d.face_id(d.r.b));
    const ident::PersistentId hb = content_hash(d.k(d.r.b));
    UT_CHECK(begin_drag(d, d.r.a).ok() && write_f(d, fa, 2).ok());
    const cd::Status s = write_f(d, fb, 5);
    UT_CHECK(s.code() == cd::StatusCode::InvalidArgument);
    UT_CHECK(d.get(fa) == 2.0 && content_hash(d.k(d.r.b)) == hb);
    UT_CHECK(d.r.ex.commit(*d.ctx).ok() && d.get(fa) == 2.0 && d.get(fb) == 0.0);
    d.r.check();
  }
  {
    /* writes that fail leave the kept values, and the complex, as the last
     * good tick left them: an unknown ID (refused while resolving), and a
     * value of the wrong kind for a kept path (refused by setValue, after the
     * path was kept: the command must put the old value back) */
    Dp d;
    const std::string fa = d.face_path("a", d.face_id(d.r.a));
    const std::string fa2 = d.face_path("a", d.face_id(d.r.a, 1));
    UT_CHECK(begin_drag(d, d.r.a).ok() && write_f(d, fa, 6).ok() && write_f(d, fa2, 8).ok());
    const std::string bad = d.face_path("a", ident::PersistentId{0x1234, 0x5678});
    UT_CHECK(!write_f(d, bad, 1).ok());
    UT_CHECK(d.get(fa) == 6.0 && d.get(fa2) == 8.0);
    UT_CHECK(!cd::writeInteractive(*d.ctx, fa, cd::PropValue::ofString("not a float")).ok());
    UT_CHECK(d.get(fa) == 6.0 && d.get(fa2) == 8.0);
    UT_CHECK(open_drag(d) && open_drag(d)->kept_count() == 2);
    UT_CHECK(write_f(d, fa2, 9).ok() && d.get(fa) == 6.0 && d.get(fa2) == 9.0);
    UT_CHECK(d.r.ex.commit(*d.ctx).ok() && d.get(fa) == 6.0);
    d.r.check();
  }
  {
    /* an outside write poisons the drag: commit fails and cancels */
    Dp d;
    const std::string fa = d.face_path("a", d.face_id(d.r.a));
    const int size0 = d.r.history.size();
    UT_CHECK(begin_drag(d, d.r.a).ok() && write_f(d, fa, 2).ok());
    dcc::test_access::mutable_complex(d.r.data(d.r.a))
        ->verts.group()
        .template find<litestl::attr::Column<int32_t>>("tag")
        ->set(0, 7);
    UT_CHECK(!write_f(d, fa, 3).ok());
    UT_CHECK(!d.r.ex.commit(*d.ctx).ok());
    UT_CHECK(!d.r.ex.interactiveOpen() && d.r.history.size() == size0);
    UT_CHECK(d.get(fa) == 0.0 && d.r.tag(d.r.a) == 7);
    d.r.rt.takeStickyError().ignore();
  }
}

/* A drag that ends with every value as it was is no step, whether it wrote others on the way or nothing at all. Its
 * writes did move the version, unlike a command's that finds nothing to do. */
void test_drag_back()
{
  Dp d;
  UT_CHECK(cd::registerSceneCommands(d.r.rt).ok()); /* for saving */
  const std::string fa = d.face_path("a", d.face_id(d.r.a));
  const std::string vp = d.vert_path("a", d.free_vert(d.r.a));
  UT_CHECK(d.set(fa, 1).ok() && d.set_co(vp, 0.5, 0.25, 0.125).ok());
  const ident::PersistentId h = content_hash(d.k(d.r.a));
  UT_CHECK(d.set(fa, 2).ok());
  const ident::PersistentId later = content_hash(d.k(d.r.a));
  UT_CHECK(d.r.undo().ok() && content_hash(d.k(d.r.a)) == h);
  cd::SnapshotAudit &audit = d.r.rt.ext<cd::SnapshotAudit>();
  audit.setEnabled(true);
  for (int ticks = 0; ticks < 4; ticks++) {
    const cd::HistoryState s0 = d.r.history.state();
    const uint32_t done = d.r.journal(d.r.a).undo_count();
    const std::vector<uint8_t> file = saved(d.r);
    UT_CHECK(begin_drag(d, d.r.a).ok());
    for (int i = ticks; i > 0; i--) { /* the last tick writes what was there */
      UT_CHECK(write_f(d, fa, i).ok() && write_co(d, vp, 0.5 * i, 0.25, 0.125).ok());
    }
    UT_CHECK(d.r.ex.commit(*d.ctx).ok());
    const cd::HistoryState s1 = d.r.history.state();
    UT_CHECK(s1.serial == s0.serial && s1.undoId == s0.undoId && s1.redoId == s0.redoId);
    UT_CHECK(d.r.journal(d.r.a).undo_count() == done && content_hash(d.k(d.r.a)) == h && saved(d.r) == file);
    UT_CHECK(d.r.redo().ok() && content_hash(d.k(d.r.a)) == later); /* still there */
    UT_CHECK(d.r.undo().ok() && content_hash(d.k(d.r.a)) == h);
    d.r.check();
  }
  audit.setEnabled(false);
  UT_CHECK(audit.findings() == 0);
  /* one value isn't back: a step */
  UT_CHECK(begin_drag(d, d.r.a).ok() && write_f(d, fa, 3).ok() && write_co(d, vp, 0.5, 0.25, 0.125).ok());
  const uint64_t before = d.r.history.state().undoId;
  UT_CHECK(d.r.ex.commit(*d.ctx).ok() && d.r.history.state().undoId != before);
  UT_CHECK(d.r.undo().ok() && content_hash(d.k(d.r.a)) == h && d.r.redo().ok() && d.get(fa) == 3.0);
  d.r.check();
  d.no_clears(d.r.a);
}

} // namespace

int main()
{
  register_column_types();
  test_set_undo_redo();
  test_raw_set_refused();
  test_gesture_folds();
  test_same_value();
  test_in_exec();
  test_watcher();
  test_keys();
  test_co_bends();
  test_fold_adjacency();
  test_kit();
  test_preflight_two_on_one();
  test_preflight_set_then_delete();
  test_preflight_duplicate_then_set();
  test_preflight_open_txn();
  test_preflight_history_lost();
  test_drag_two_paths();
  test_drag_ends();
  test_drag_back();
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
