#pragma once

/* The commands and the world the dcc tests run in (plan
 * 2026-11-29-delegated-undo, S3 and S4). Test-only: one translation unit per
 * test program includes it. */

#include "ubertopo/dcc/complex_api.h"
#include "ubertopo/dcc/edit_command.h"

#include "dcc_test_access.h"

#include "coredcc/base/runtime.h"
#include "coredcc/command/block_commands.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/library_commands.h"
#include "coredcc/scene/scene.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/builtins.h"

#include "../support/edit_fixture.h"
#include "../ut_test.h"

#include <functional>
#include <map>
#include <set>

using namespace ubertopo;
using namespace ubertopo::topo;
namespace cd = coredcc;
using dcc::ComplexBlock;
using dcc::TxnHandle;

namespace {

using C = double;

/* Writes to a complex that no command can take back (outside writes,
 * uncommanded commits), counted per complex. They break the hash chain of
 * the commands made before them: a command with no transactions undoes
 * nothing, so it can't give its old hash back. */
std::map<const Complex<C> *, int> &unowned_writes()
{
  static std::map<const Complex<C> *, int> m;
  return m;
}

/* The hash chain: what an EditCommand's undo and redo must give. */
struct Probe {
  const Complex<C> *k = nullptr;
  ident::PersistentId pre{}, post{};
  bool has_post = false;
  int epoch = 0; /* unowned_writes() of k at exec */
  void probe_start(const Complex<C> &c)
  {
    k = &c;
    pre = content_hash(c);
    epoch = unowned_writes()[k];
  }
  bool chain_holds() const
  {
    return k && unowned_writes()[k] == epoch;
  }
};

/* ---- the live EditCommands, for the ownership invariant ---- */

struct Live {
  const std::vector<TxnHandle> *handles;
  std::function<std::shared_ptr<dcc::JournalCell<C>>()> cell;
};
std::map<const void *, Live> &live_commands()
{
  static std::map<const void *, Live> m;
  return m;
}

/* A test EditCommand: registers itself, and records its hashes around the body. */
template <class Self> struct TestEdit : dcc::EditCommand<C, Self>, Probe {
  TestEdit()
  {
    live_commands()[this] = Live{&this->handles(), [this] { return this->cell(); }};
  }
  ~TestEdit()
  {
    live_commands().erase(this);
  }
  TestEdit(const TestEdit &) = delete;
  TestEdit &operator=(const TestEdit &) = delete;

  cd::Result<cd::BlockHandle> target(cd::Context &ctx) const
  {
    return dcc::EditCommand<C, Self>::block_input(ctx);
  }
  cd::Status edit(dcc::EditSession<C> &s, cd::Context &ctx)
  {
    probe_start(s.complex());
    cd::Status st = static_cast<Self *>(this)->body(s, ctx);
    post = content_hash(s.complex());
    has_post = true;
    return st;
  }
};

int64_t input_int(cd::Context &ctx, const char *name)
{
  return ctx.inputs()->get(name)->asInt();
}

EditCode add_vertex(Editor<C> &ed, int64_t n)
{
  return ed.make_vertex(test::pt<C>({int(20 + n), 0, 0}), test::pid(uint64_t(7000 + n)));
}

/* One vertex, in one transaction. */
struct AddVertex : TestEdit<AddVertex> {
  static constexpr const char *kLabel = "ut.addVertex";
  cd::Status body(dcc::EditSession<C> &s, cd::Context &ctx)
  {
    const int64_t n = input_int(ctx, "n");
    return s.txn("add", [&](Editor<C> &ed) { return add_vertex(ed, n); });
  }
  static cd::lbt::Struct<AddVertex> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<AddVertex>("ut::AddVertex", sizeof(AddVertex));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

/* A triangle outside everything, sheet_face(n); the regions are dirty after it. */
ident::PersistentId sheet_face(int64_t n)
{
  return test::pid(uint64_t(10000000 + 10 * n));
}

EditCode add_sheet(Editor<C> &ed, int64_t n)
{
  const uint64_t id = uint64_t(10000000 + 10 * n);
  std::vector<VertRef> v(3);
  const int64_t z = 100 + n;
  const test::I3 p[3] = {{3, 3, z}, {4, 3, z}, {3, 4, z}};
  for (int i = 0; i < 3; i++) {
    if (EditCode c = ed.make_vertex(test::pt<C>(p[i]), test::pid(id + 1 + uint64_t(i)), &v[size_t(i)]);
        c != EditCode::Ok)
    {
      return c;
    }
  }
  for (int i = 0; i < 3; i++) {
    if (EditCode c = ed.make_edge(v[size_t(i)], v[size_t((i + 1) % 3)], test::pid(id + 4 + uint64_t(i))); c != EditCode::Ok) {
      return c;
    }
  }
  const uint32_t three = 3;
  return ed.make_face(v, {&three, 1}, sheet_face(n));
}

struct AddSheet : TestEdit<AddSheet> {
  static constexpr const char *kLabel = "ut.addSheet";
  cd::Status body(dcc::EditSession<C> &s, cd::Context &ctx)
  {
    const int64_t n = input_int(ctx, "n");
    return s.txn("sheet", [&](Editor<C> &ed) { return add_sheet(ed, n); });
  }
  static cd::lbt::Struct<AddSheet> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<AddSheet>("ut::AddSheet", sizeof(AddSheet));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

/* Three transactions: a vertex, a barrier, a vertex; with fail = 1 it fails
 * after the second. */
struct AddTwo : TestEdit<AddTwo> {
  static constexpr const char *kLabel = "ut.addTwo";
  cd::Status body(dcc::EditSession<C> &s, cd::Context &ctx)
  {
    const int64_t n = input_int(ctx, "n");
    CDCC_TRY(s.txn("first", [&](Editor<C> &ed) { return add_vertex(ed, n); }));
    CDCC_TRY(s.rebuild_regions());
    if (input_int(ctx, "fail") == 1) {
      return cd::Status::error(cd::StatusCode::Internal, "ut.addTwo: asked to fail");
    }
    return s.txn("second", [&](Editor<C> &ed) { return add_vertex(ed, n + 1); });
  }
  static cd::lbt::Struct<AddTwo> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<AddTwo>("ut::AddTwo", sizeof(AddTwo));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

/* Runs ut.addVertex on the same block from inside its body: refused. */
struct Nest : TestEdit<Nest> {
  static constexpr const char *kLabel = "ut.nest";
  cd::Status inner;
  cd::Status body(dcc::EditSession<C> &, cd::Context &ctx);
  static cd::lbt::Struct<Nest> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<Nest>("ut::Nest", sizeof(Nest));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

/* A drag (§3.4): each live update makes one vertex at x = 20 + pos, with the
 * drag's own persistent id. */
struct Drag : dcc::EditCommand<C, Drag>, Probe {
  static constexpr const char *kLabel = "ut.drag";
  static constexpr bool kInteractive = true;
  Drag()
  {
    live_commands()[this] = Live{&this->handles(), [this] { return this->cell(); }};
  }
  ~Drag()
  {
    live_commands().erase(this);
  }
  Drag(const Drag &) = delete;
  Drag &operator=(const Drag &) = delete;

  cd::Result<cd::BlockHandle> target(cd::Context &ctx) const
  {
    return block_input(ctx);
  }
  cd::Status exec(cd::Context &ctx)
  {
    cd::Result<cd::BlockHandle> h = block_input(ctx);
    if (h.ok()) {
      if (ComplexBlock<C> *b = dcc::complex_block<C>(*ctx.library(), *h)) {
        probe_start(b->complex());
      }
    }
    id_ = uint64_t(input_int(ctx, "n"));
    return EditCommand::exec(ctx);
  }
  cd::Status finishInteractive(cd::Context &ctx)
  {
    cd::Status s = EditCommand::finishInteractive(ctx);
    if (s.ok()) {
      post = content_hash(*k);
      has_post = true;
    }
    return s;
  }
  /* one live update; @p fail makes it fail after its edit, @p pierce runs a
   * wire through the rig's box, which only validation refuses */
  cd::Status move_to(cd::Context &ctx, int pos, bool fail, bool pierce = false)
  {
    return update(ctx, [&](Editor<C> &ed) {
      if (pierce) {
        VertRef a, b;
        EditCode c = ed.make_vertex(test::pt<C>({1, -5, 1}), test::pid(id_), &a);
        c = c == EditCode::Ok ? ed.make_vertex(test::pt<C>({1, 50, 1}), test::pid(id_ + 500), &b) : c;
        UT_CHECK(c == EditCode::Ok);
        c = ed.make_edge(a, b);
        bool crosses = false;
        for (const auto &x : ed.report().validation.issues) {
          crosses = crosses || x.code == ValidateCode::WireCrossesFace;
        }
        UT_CHECK(c == EditCode::Invalid && crosses);
        return c;
      }
      const EditCode c = ed.make_vertex(test::pt<C>({20 + pos, 1, 0}), test::pid(id_));
      return c == EditCode::Ok && fail ? EditCode::BadArgument : c;
    });
  }
  static cd::lbt::Struct<Drag> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<Drag>("ut::Drag", sizeof(Drag));
    UBERTOPO_BIND_INTERACTIVE_EDIT_COMMAND(st);
    return st;
  }

private:
  uint64_t id_ = 0;
};

/* An object move: not an EditCommand, holds `mem` bytes. */
double g_object = 0;
struct MoveObject {
  double before = 0, after = 0;
  int64_t mem = 0;
  cd::Status canRun(cd::Context &) const
  {
    return cd::Status();
  }
  cd::Status exec(cd::Context &ctx)
  {
    before = g_object;
    g_object += double(input_int(ctx, "by"));
    after = g_object;
    mem = input_int(ctx, "mem");
    return cd::Status();
  }
  void undo(cd::Context &)
  {
    g_object = before;
  }
  cd::Status redo(cd::Context &)
  {
    g_object = after;
    return cd::Status();
  }
  uint64_t byteSize() const
  {
    return uint64_t(mem);
  }
  void discard() {}
  static cd::lbt::Struct<MoveObject> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<MoveObject>("ut::MoveObject", sizeof(MoveObject));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/* A composite with a redo slot: ut.addVertex as a sub on block `a`, then on
 * block `b`. With fail = 1 it fails after both. It remembers its subs, for
 * the oracle's expectations. */
struct Pair {
  std::vector<const void *> subs;
  cd::Status canRun(cd::Context &) const
  {
    return cd::Status();
  }
  cd::Status exec(cd::Context &ctx);
  void undo(cd::Context &) {}
  cd::Status redo(cd::Context &)
  {
    return cd::Status();
  }
  uint64_t byteSize() const
  {
    return 0;
  }
  void discard() {}
  static cd::lbt::Struct<Pair> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<Pair>("ut::Pair", sizeof(Pair));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/* A composite: runs ut.addVertex as a sub, then fails. */
struct FailAfterSub {
  cd::Status canRun(cd::Context &) const
  {
    return cd::Status();
  }
  cd::Status exec(cd::Context &ctx);
  void undo(cd::Context &) {}
  cd::Status redo(cd::Context &)
  {
    return cd::Status();
  }
  uint64_t byteSize() const
  {
    return 0;
  }
  void discard() {}
  static cd::lbt::Struct<FailAfterSub> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<FailAfterSub>("ut::FailAfterSub", sizeof(FailAfterSub));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/* An injected undo fault (plan 2026-11-30-datapath-undo D6): while
 * g_fault_arm > 0, its undo uses one up and fails, after an outside write to
 * its `block` when its `outside` input is 1. Its redo always passes, so D5
 * rolls it forward. Checked = true gives it a checkUndo that passes, so
 * LinearHistory keeps the record after one roll-forward (D5's barrier rule). */
int g_fault_arm = 0;
struct FaultFired {
  int n = 0;                        /* firings so far */
  bool checked = false;             /* of the last one */
  const Complex<C> *wrote = nullptr; /* the last one's outside write, or null */
};
FaultFired g_fault_fired;

template <bool Checked> struct FaultT {
  cd::BlockId block;
  bool outside = false;
  cd::Status canRun(cd::Context &) const
  {
    return cd::Status();
  }
  cd::Status exec(cd::Context &ctx)
  {
    const cd::PropValue *v = ctx.inputs()->get("block");
    const cd::StableRef *ref = v ? v->tryPointer() : nullptr;
    if (ref) {
      block = ref->owner.block;
    }
    outside = input_int(ctx, "outside") != 0;
    return cd::Status();
  }
  cd::Status checkUndo(cd::Context &) const
  {
    return cd::Status();
  }
  void undo(cd::Context &ctx)
  {
    if (g_fault_arm <= 0) {
      return;
    }
    g_fault_arm--;
    g_fault_fired.n++;
    g_fault_fired.checked = Checked;
    g_fault_fired.wrote = nullptr;
    if (outside && ctx.library()) {
      if (ComplexBlock<C> *b = dcc::complex_block<C>(*ctx.library(), ctx.library()->find(block))) {
        auto k = dcc::test_access::mutable_complex(*b);
        k->verts.group().template find<litestl::attr::Column<int32_t>>("tag")->set(0, -7);
        unowned_writes()[&b->complex()]++;
        g_fault_fired.wrote = &b->complex();
      }
    }
    ctx.runtime().setStickyError(cd::Status::error(cd::StatusCode::Internal, "ut.fault: an injected undo fault"));
  }
  cd::Status redo(cd::Context &)
  {
    return cd::Status();
  }
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard() {}
  static cd::lbt::Struct<FaultT> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<FaultT>(Checked ? "ut::CheckedFault" : "ut::Fault", sizeof(FaultT));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    if constexpr (Checked) {
      BIND_STRUCT_METHOD(st, checkUndo, MARGS("ctx"));
    }
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};
using Fault = FaultT<false>;
using CheckedFault = FaultT<true>;

/* ---- the world ---- */

cd::PropValue block_ptr(cd::Library &lib, cd::BlockHandle h)
{
  cd::StableRef r;
  r.owner = cd::OwnerKey::ofBlock(lib.get(h)->id());
  return cd::PropValue::ofPointer(r);
}

/* What a drag does: updates move it; an outside write before update
 * `outside_at` (or after the last, = updates); history.clear() before update
 * `clear_at`; it ends by commit, cancel, or an undo (which only cancels). */
struct DragPlan {
  int updates = 3;
  bool fail_odd = false;
  int pierce_at = -1; /* this update is refused by validation */
  int outside_at = -1;
  bool raw_outside = false; /* the outside write skips the backdoor: the guard aborts it */
  int clear_at = -1;
  enum End { Commit, Cancel, Undo } end = Commit;
};

struct Rig {
  cd::Runtime rt;
  cd::Library lib{&rt};
  cd::LinearHistory history;
  cd::CommandExecutor ex{&rt, &history};
  cd::Context ctx{&rt, &lib, cd::PointerRef()};
  const cd::CommandDef *add = nullptr, *add_noundo = nullptr, *add_barrier = nullptr, *two = nullptr,
                       *nest = nullptr, *move = nullptr, *fail_after_sub = nullptr, *pair = nullptr,
                       *drag_def = nullptr, *sheet = nullptr, *fault = nullptr, *fault_checked = nullptr;
  cd::BlockHandle a, b; /* two complex blocks */

  Rig()
  {
    ctx.setExecutor(&ex);
    const cd::Status registered = dcc::register_complex(rt);
    UT_CHECK(registered.ok());
    if (!registered.ok()) {
      fprintf(stderr, "  register_complex: %s\n", registered.message());
    }
    auto edit_def = [](const char *id) {
      return cd::CommandDef(id)
          .input(cd::PropertyDef::pointerProp("block", cd::StructId()))
          .input(cd::PropertyDef::intProp("n").defaultValue(cd::PropValue::ofInt(0)))
          .input(cd::PropertyDef::intProp("fail").defaultValue(cd::PropValue::ofInt(0)));
    };
    add = *cd::addNativeCommand<AddVertex>(rt, edit_def("ut.addVertex"));
    auto add_impl = [](cd::Runtime &r) {
      return cd::own<cd::Command>(r, "ut.addVertex#impl", litestl::alloc::New<AddVertex>("ut::AddVertex"));
    };
    add_noundo = *rt.ext<cd::CommandRegistry>().add(
        edit_def("ut.addVertexNoUndo").flags(cd::CommandFlags::NoUndo).impl("ut.addVertex#impl", add_impl));
    add_barrier = *rt.ext<cd::CommandRegistry>().add(
        edit_def("ut.addVertexBarrier").flags(cd::CommandFlags::UndoBarrier).impl("ut.addVertex#impl", add_impl));
    two = *cd::addNativeCommand<AddTwo>(rt, edit_def("ut.addTwo"));
    sheet = *cd::addNativeCommand<AddSheet>(rt, edit_def("ut.addSheet"));
    nest = *cd::addNativeCommand<Nest>(rt, edit_def("ut.nest"));
    drag_def = *cd::addNativeCommand<Drag>(rt, edit_def("ut.drag").flags(cd::CommandFlags::Interactive));
    move = *cd::addNativeCommand<MoveObject>(
        rt, cd::CommandDef("ut.move").input(cd::PropertyDef::intProp("by").defaultValue(cd::PropValue::ofInt(0))).input(cd::PropertyDef::intProp("mem").defaultValue(cd::PropValue::ofInt(0))));
    fail_after_sub = *cd::addNativeCommand<FailAfterSub>(
        rt, cd::CommandDef("ut.failAfterSub").input(cd::PropertyDef::pointerProp("block", cd::StructId())));
    pair = *cd::addNativeCommand<Pair>(rt,
                                       cd::CommandDef("ut.pair")
                                           .input(cd::PropertyDef::pointerProp("a", cd::StructId()))
                                           .input(cd::PropertyDef::pointerProp("b", cd::StructId()))
                                           .input(cd::PropertyDef::intProp("n").defaultValue(cd::PropValue::ofInt(0)))
                                           .input(cd::PropertyDef::intProp("fail").defaultValue(cd::PropValue::ofInt(0))));
    auto fault_def = [](const char *id) {
      return cd::CommandDef(id)
          .input(cd::PropertyDef::pointerProp("block", cd::StructId()))
          .input(cd::PropertyDef::intProp("outside").defaultValue(cd::PropValue::ofInt(0)));
    };
    fault = *cd::addNativeCommand<Fault>(rt, fault_def("ut.fault"));
    fault_checked = *cd::addNativeCommand<CheckedFault>(rt, fault_def("ut.faultChecked"));
    UT_CHECK(cd::registerBlockCommands(rt).ok());
    a = make_block("A");
    b = make_block("B");
    g_object = 0;
  }

  cd::BlockHandle make_block(const char *name)
  {
    test::Fixture<C> fx;
    UT_CHECK(fx.box());
    /* the column the outside-write cases write; made before the editor runs */
    fx.k.verts.group().template ensure<litestl::attr::Column<int32_t>>("tag");
    /* the face column the datapath exposes (plan 2026-11-30-datapath-undo D1) */
    fx.k.faces.group().template ensure<litestl::attr::Column<float>>(dcc::kFaceWeightColumn, 0.0f);
    cd::Result<cd::BlockHandle> h = dcc::create_complex_block<C>(lib, name, std::move(fx.k));
    UT_CHECK(h.ok());
    if (!h.ok()) {
      return cd::BlockHandle();
    }
    lib.setFlag(*h, cd::BlockFlags::Root, true); /* the NoUndo purge collects */
    return *h;
  }
  /* The block's data in any state that has it (Live, or InHistory). */
  ComplexBlock<C> *data_or_null(cd::BlockHandle h)
  {
    const cd::Datablock *d = lib.get(h);
    return d ? static_cast<ComplexBlock<C> *>(d->clientData()) : nullptr;
  }
  ComplexBlock<C> &data(cd::BlockHandle h)
  {
    return *data_or_null(h);
  }
  bool live(cd::BlockHandle h)
  {
    const cd::Datablock *d = lib.get(h);
    return d && d->state() == cd::BlockState::Live;
  }
  const Journal<C> &journal(cd::BlockHandle h)
  {
    return data(h).journal_cell().journal;
  }
  uint64_t gen(cd::BlockHandle h)
  {
    return journal(h).generation();
  }
  /* a write from outside the editor */
  void outside_write(cd::BlockHandle h, int32_t v)
  {
    auto k = dcc::test_access::mutable_complex(data(h));
    k->verts.group().template find<litestl::attr::Column<int32_t>>("tag")->set(0, v);
    unowned_writes()[&data(h).complex()]++;
  }
  /* An outside write past the access rules (a const_cast) and without the
   * backdoor's scope: in builds with LITESTL_WRITE_GUARD the guard aborts it. */
  void raw_write(cd::BlockHandle h, int32_t v)
  {
    auto &k = const_cast<Complex<C> &>(data(h).complex());
    k.verts.group().template find<litestl::attr::Column<int32_t>>("tag")->set(0, v);
  }
  /* the outside-write column's first value */
  int32_t tag(cd::BlockHandle h)
  {
    const auto *c = static_cast<const litestl::attr::Column<int32_t> *>(
        data(h).complex().verts.group().find_any("tag"));
    return c->get(0);
  }

  cd::Status run(const cd::CommandDef *def, cd::BlockHandle h, int64_t n = 0, int64_t fail = 0)
  {
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(lib, h)).ok());
    UT_CHECK(in.set("n", cd::PropValue::ofInt(n)).ok());
    UT_CHECK(in.set("fail", cd::PropValue::ofInt(fail)).ok());
    return ex.run(ctx, *def, std::move(in)).status();
  }
  /* ubertopo.complex.setOccupancy on face @p face of @p h. When it succeeds, its
   * hashes are kept for probe_at: it isn't a TestEdit, which keeps its own. */
  cd::Status run_occupancy(cd::BlockHandle h, ident::PersistentId face, int side, topo::Occupancy v)
  {
    const cd::CommandDef *def = rt.ext<cd::CommandRegistry>().find(dcc::kComplexSetOccupancyCommand);
    cd::StableRef f;
    f.owner = cd::OwnerKey::ofBlock(lib.get(h)->id());
    f.key.append(cd::KeySegment::member("faces"));
    f.key.append(cd::KeySegment::stringKey(dcc::id_key(face)));
    f.type = cd::StructId::of(dcc::kFaceStruct);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("face", cd::PropValue::ofPointer(f)).ok());
    UT_CHECK(in.set("side", cd::PropValue::ofEnum(side)).ok());
    UT_CHECK(in.set("value", cd::PropValue::ofEnum(int64_t(v))).ok());
    Probe p;
    p.probe_start(data(h).complex());
    const uint64_t serial = history.state().serial;
    const cd::Status s = ex.run(ctx, *def, std::move(in)).status();
    if (s.ok()) {
      p.post = content_hash(data(h).complex());
      p.has_post = true;
      keep_probe<dcc::ComplexSetOccupancy>(serial, p);
    }
    return s;
  }
  /* Keeps the hashes of a mark that succeeded, by its command. @p serial is the
   * history's before the run. A mark that changed nothing adds no step, and a
   * step holds at least one transaction. */
  template <class Mark> void keep_probe(uint64_t serial, const Probe &p)
  {
    if (history.state().serial == serial) {
      UT_CHECK(p.post == p.pre);
      return;
    }
    const auto *c = history.head() ? history.head()->command().as<Mark>() : nullptr;
    UT_CHECK(c != nullptr && !c->handles().empty());
    occupancy_probes[c] = p;
  }
  /* by command: setOccupancy's, setOccupancyAt's and unwrap's */
  std::map<const void *, Probe> occupancy_probes;

  /* A scene, made on first use, and an object showing each complex that a
   * point names (setOccupancyAt). Not commands: no history. */
  cd::BlockHandle scene;
  std::map<cd::BlockId, cd::BlockHandle> objects;
  cd::BlockHandle object_for(cd::BlockHandle h)
  {
    if (!scene) {
      UT_CHECK(cd::registerSceneTypes(rt).ok());
      cd::Result<cd::BlockHandle> s = cd::newScene(lib, "Scene");
      UT_CHECK(s.ok());
      scene = *s;
      ctx.setScene(scene);
    }
    const cd::BlockId id = lib.get(h)->id();
    auto it = objects.find(id);
    if (it != objects.end() && lib.get(it->second)) {
      return it->second;
    }
    cd::Result<cd::BlockHandle> o = cd::newObject(lib, "Ob", cd::kTrsTransform);
    UT_CHECK(o.ok());
    rt.ext<cd::ChangeBus>().notify(cd::OwnerKey::ofBlock(lib.get(*o)->id()));
    auto &obj = *static_cast<cd::Object *>(lib.get(*o)->clientData());
    UT_CHECK(lib.writeRef(obj.data.cell(), id).ok());
    lib.setFlag(*o, cd::BlockFlags::FakeUser, true);
    objects[id] = *o;
    return *o;
  }
  /* ubertopo.complex.setOccupancyAt at @p world through @p h's object; its
   * outputs in @p face and @p side when it succeeds, its hashes kept as
   * run_occupancy keeps them */
  cd::Status run_occupancy_at(cd::BlockHandle h, const litestl::math::double3 &world, topo::Occupancy v,
                              ident::PersistentId *face = nullptr, int *side = nullptr)
  {
    const cd::BlockHandle ob = object_for(h);
    const cd::CommandDef *def = rt.ext<cd::CommandRegistry>().find(dcc::kComplexSetOccupancyAtCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("object", cd::detail::pointerTo(lib, ob)).ok());
    UT_CHECK(in.set("point", cd::PropValue::ofVec3(world[0], world[1], world[2])).ok());
    UT_CHECK(in.set("value", cd::PropValue::ofEnum(int64_t(v))).ok());
    Probe p;
    p.probe_start(data(h).complex());
    const uint64_t serial = history.state().serial;
    cd::Result<cd::PropertyBag> out = ex.run(ctx, *def, std::move(in));
    if (out.ok()) {
      p.post = content_hash(data(h).complex());
      p.has_post = true;
      keep_probe<dcc::ComplexSetOccupancyAt>(serial, p);
      const cd::StableRef *ref = out->get("face")->tryPointer();
      UT_CHECK(ref && ref->key.size() == 2);
      if (face && ref && ref->key.size() == 2) {
        UT_CHECK(dcc::parse_id_key(std::string_view(ref->key[1].text.c_str()), face));
      }
      if (side) {
        *side = int(out->get("side")->asEnum());
      }
    }
    return out.status();
  }
  cd::Status run_move(int64_t by, int64_t mem = 0)
  {
    cd::PropertyBag in = move->newInputs();
    UT_CHECK(in.set("by", cd::PropValue::ofInt(by)).ok());
    UT_CHECK(in.set("mem", cd::PropValue::ofInt(mem)).ok());
    return ex.run(ctx, *move, std::move(in)).status();
  }
  cd::Status run_pair(cd::BlockHandle x, cd::BlockHandle y, int64_t n, int64_t fail = 0)
  {
    cd::PropertyBag in = pair->newInputs();
    UT_CHECK(in.set("a", block_ptr(lib, x)).ok());
    UT_CHECK(in.set("b", block_ptr(lib, y)).ok());
    UT_CHECK(in.set("n", cd::PropValue::ofInt(n)).ok());
    UT_CHECK(in.set("fail", cd::PropValue::ofInt(fail)).ok());
    return ex.run(ctx, *pair, std::move(in)).status();
  }
  cd::Status run_delete(cd::BlockHandle h)
  {
    cd::PropertyBag in = rt.ext<cd::CommandRegistry>().find(cd::kDeleteBlockCommand)->newInputs();
    UT_CHECK(in.set("block", block_ptr(lib, h)).ok());
    return ex.run(ctx, cd::kDeleteBlockCommand, std::move(in)).status();
  }
  /* core.block.duplicate; the copy, or a null handle */
  cd::BlockHandle run_duplicate(cd::BlockHandle h)
  {
    cd::PropertyBag in = rt.ext<cd::CommandRegistry>().find(cd::kDuplicateBlockCommand)->newInputs();
    UT_CHECK(in.set("block", block_ptr(lib, h)).ok());
    cd::Result<cd::PropertyBag> out = ex.run(ctx, cd::kDuplicateBlockCommand, std::move(in));
    UT_CHECK(out.ok());
    if (!out.ok()) {
      return cd::BlockHandle();
    }
    const cd::StableRef *ref = out->get("block")->tryPointer();
    const cd::BlockHandle copy = ref ? lib.find(ref->owner.block) : cd::BlockHandle();
    if (copy) {
      lib.setFlag(copy, cd::BlockFlags::Root, true);
    }
    return copy;
  }
  /* a drag on @p h with the vertex id 7000 + n; the status of its end */
  cd::Status drag(cd::BlockHandle h, int64_t n, const DragPlan &p)
  {
    cd::PropertyBag in = drag_def->newInputs();
    UT_CHECK(in.set("block", block_ptr(lib, h)).ok());
    UT_CHECK(in.set("n", cd::PropValue::ofInt(7000 + n)).ok());
    CDCC_TRY(ex.beginInteractive(ctx, *drag_def, std::move(in)));
    for (int i = 0; i <= p.updates; i++) {
      if (i == p.outside_at) {
        p.raw_outside ? raw_write(h, 100 + i) : outside_write(h, 100 + i);
      }
      if (i == p.clear_at) {
        history.clear();
      }
      if (i == p.updates) {
        break;
      }
      const bool fail = p.fail_odd && (i % 2 == 1);
      const bool pierce = i == p.pierce_at;
      const cd::Status st = ex.updateInteractive(
          ctx, [&](cd::Context &c, cd::Command &cmd) { return cmd.as<Drag>()->move_to(c, int(n) + i, fail, pierce); });
      UT_CHECK(!pierce || (!st.ok() && ex.interactiveOpen()));
    }
    switch (p.end) {
      case DragPlan::Commit:
        return ex.commit(ctx);
      case DragPlan::Cancel:
        return ex.cancel(ctx);
      case DragPlan::Undo:
        return ex.undo(ctx);
    }
    return cd::Status();
  }

  /* The Probe of the record at @p i, or null for a command without one. */
  Probe *probe_at(int i)
  {
    if (i < 0 || i >= history.size()) {
      return nullptr;
    }
    cd::Command &c = const_cast<cd::CommandRecord &>(history.at(i)).command();
    if (AddVertex *p = c.as<AddVertex>()) {
      return p;
    }
    if (AddTwo *p = c.as<AddTwo>()) {
      return p;
    }
    if (Drag *p = c.as<Drag>()) {
      return p;
    }
    if (AddSheet *p = c.as<AddSheet>()) {
      return p;
    }
    const void *occ = c.as<dcc::ComplexSetOccupancy>();
    occ = occ ? occ : c.as<dcc::ComplexSetOccupancyAt>();
    occ = occ ? occ : c.as<dcc::ComplexUnwrap>();
    occ = occ ? occ : c.as<dcc::ComplexDeleteLayout>();
    occ = occ ? occ : c.as<dcc::ComplexRenameLayout>();
    occ = occ ? occ : c.as<dcc::ComplexSetPositions<C>>();
    occ = occ ? occ : c.as<dcc::ComplexAddColumn<C>>();
    occ = occ ? occ : c.as<dcc::ComplexSetColumn<C>>();
    occ = occ ? occ : c.as<dcc::ComplexExtrude<C>>();
    occ = occ ? occ : c.as<dcc::ComplexCutHole<C>>();
    if (occ) {
      auto it = occupancy_probes.find(occ);
      return it == occupancy_probes.end() ? nullptr : &it->second;
    }
    return nullptr;
  }
  /* undo and redo, checking the hash chain when they succeed. An ok with a
   * notice is HistoryLost (datapath-undo D3, D4): nothing was undone or
   * redone, and the history set a barrier or dropped the redo side. */
  cd::Status undo()
  {
    Probe *p = probe_at(history.cursor() - 1);
    cd::Status s = ex.undo(ctx);
    if (s.ok() && history.lastNotice().empty() && p && p->chain_holds()) {
      UT_CHECK(content_hash(*p->k) == p->pre);
    }
    return s;
  }
  cd::Status redo()
  {
    Probe *p = probe_at(history.cursor());
    cd::Status s = ex.redo(ctx);
    if (s.ok() && history.lastNotice().empty() && p && p->has_post && p->chain_holds()) {
      UT_CHECK(content_hash(*p->k) == p->post);
    }
    return s;
  }

  /* The invariants for one block, whatever its state; returns the bytes its
   * journal holds for commands. @p uncommanded: ids committed without a
   * command, which the journal keeps, unowned, until it clears. */
  uint64_t check_block(cd::BlockHandle h, const std::multiset<uint64_t> *uncommanded = nullptr)
  {
    ComplexBlock<C> *cb = data_or_null(h);
    if (!cb) {
      return 0;
    }
    const Journal<C> &j = cb->journal_cell().journal;
    UT_CHECK(j.release_misses() == 0);
    UT_CHECK(ex.interactiveOpen() || cb->editor().depth() == 0);
    std::multiset<uint64_t> held, in_j;
    for (auto &[ptr, l] : live_commands()) {
      if (l.cell().get() != &cb->journal_cell()) {
        continue;
      }
      for (const TxnHandle &t : *l.handles) {
        if (t.gen == j.generation()) {
          held.insert(t.id);
        }
      }
    }
    /* ubertopo.complex.set, .drag (plan 2026-11-30-datapath-undo D1, D6) and
     * .setOccupancy commands aren't TestEdits: find them in the history, subs included */
    std::function<void(const cd::CommandRecord &)> visit = [&](const cd::CommandRecord &rec) {
      cd::Command &cmd = const_cast<cd::CommandRecord &>(rec).command();
      auto take = [&](const auto *c) {
        if (c && c->cell().get() == &cb->journal_cell()) {
          for (const TxnHandle &t : c->handles()) {
            if (t.gen == j.generation()) {
              held.insert(t.id);
            }
          }
        }
      };
      take(cmd.as<dcc::ComplexSet>());
      take(cmd.as<dcc::ComplexDrag>());
      take(cmd.as<dcc::ComplexSetOccupancy>());
      take(cmd.as<dcc::ComplexSetOccupancyAt>());
      take(cmd.as<dcc::ComplexUnwrap>());
      take(cmd.as<dcc::ComplexDeleteLayout>());
      take(cmd.as<dcc::ComplexRenameLayout>());
      take(cmd.as<dcc::ComplexSetPositions<C>>());
      take(cmd.as<dcc::ComplexAddColumn<C>>());
      take(cmd.as<dcc::ComplexSetColumn<C>>());
      take(cmd.as<dcc::ComplexExtrude<C>>());
      take(cmd.as<dcc::ComplexCutHole<C>>());
      take(cmd.as<dcc::ComplexAddFace<C>>());
      take(cmd.as<dcc::ComplexTriangulate<C>>());
      take(cmd.as<dcc::ComplexCutBands<C>>());
      take(cmd.as<dcc::ComplexChamfer<C>>());
      take(cmd.as<dcc::ComplexSetCrossing<C>>());
      for (int i = 0; i < rec.subCount(); i++) {
        visit(rec.sub(i));
      }
    };
    for (int i = 0; i < history.size(); i++) {
      visit(history.at(i));
    }
    if (uncommanded) {
      held.insert(uncommanded->begin(), uncommanded->end());
    }
    uint64_t bytes = 0;
    for (uint32_t i = 0; i < j.undo_count(); i++) {
      in_j.insert(j.txn(i).id);
      if (!uncommanded || !uncommanded->count(j.txn(i).id)) {
        bytes += j.txn(i).bytes;
      }
    }
    for (uint32_t i = 0; i < j.redo_count(); i++) {
      in_j.insert(j.undone_txn(i).id);
      bytes += j.undone_txn(i).bytes;
    }
    for (uint64_t id : j.truncated_ids()) {
      in_j.insert(id);
    }
    UT_CHECK(held == in_j);
    if (held != in_j) {
      fprintf(stderr, "  -> commands hold %zu ids, the journal %zu\n", held.size(), in_j.size());
    }
    return bytes;
  }
  void check(std::initializer_list<cd::BlockHandle> blocks)
  {
    UT_CHECK(history.validate().ok());
    UT_CHECK(!rt.hasStickyError());
    uint64_t bytes = 0;
    for (cd::BlockHandle h : blocks) {
      bytes += check_block(h);
    }
    UT_CHECK(history.memoryUsed() >= bytes);
  }
  void check()
  {
    check({a, b});
  }
};

cd::Status Nest::body(dcc::EditSession<C> &, cd::Context &ctx)
{
  const cd::CommandDef *add = ctx.runtime().ext<cd::CommandRegistry>().find("ut.addVertex");
  cd::PropertyBag in = add->newInputs();
  UT_CHECK(in.set("block", *ctx.inputs()->get("block")).ok());
  inner = ctx.executor()->runSub(ctx, *add, std::move(in)).status();
  return cd::Status();
}

cd::Status FailAfterSub::exec(cd::Context &ctx)
{
  const cd::CommandDef *add = ctx.runtime().ext<cd::CommandRegistry>().find("ut.addVertex");
  cd::PropertyBag in = add->newInputs();
  UT_CHECK(in.set("block", *ctx.inputs()->get("block")).ok());
  UT_CHECK(in.set("n", cd::PropValue::ofInt(50)).ok());
  CDCC_TRY(ctx.executor()->runSub(ctx, *add, std::move(in)).status());
  return cd::Status::error(cd::StatusCode::Internal, "ut.failAfterSub: asked to fail");
}

cd::Status Pair::exec(cd::Context &ctx)
{
  const cd::CommandDef *add = ctx.runtime().ext<cd::CommandRegistry>().find("ut.addVertex");
  const int64_t n = input_int(ctx, "n");
  for (const char *which : {"a", "b"}) {
    std::set<const void *> before;
    for (auto &[p, l] : live_commands()) {
      before.insert(p);
    }
    cd::PropertyBag in = add->newInputs();
    UT_CHECK(in.set("block", *ctx.inputs()->get(which)).ok());
    UT_CHECK(in.set("n", cd::PropValue::ofInt(which[0] == 'a' ? n : n + 1)).ok());
    cd::Status s = ctx.executor()->runSub(ctx, *add, std::move(in)).status();
    for (auto &[p, l] : live_commands()) {
      if (!before.count(p)) {
        subs.push_back(p);
      }
    }
    CDCC_TRY(s);
  }
  if (input_int(ctx, "fail") == 1) {
    return cd::Status::error(cd::StatusCode::Internal, "ut.pair: asked to fail");
  }
  return cd::Status();
}

} // namespace
