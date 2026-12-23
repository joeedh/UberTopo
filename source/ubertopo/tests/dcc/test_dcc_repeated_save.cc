/* Repeated saves (forgedcc's plan 2026-12-23-large-scene-speed, stage 2): the
 * block keeps the stream it wrote and writes it again while the complex's
 * stamp (topo/stream_stamp.h) is the same. A kept stream must always be the
 * one a fresh write would give, whatever was edited, undone or redone. */

#include "dcc_rig.h"

#include "ubertopo/dcc/complex_layouts.h"
#include "ubertopo/dcc/complex_unwrap.h"
#include "ubertopo/topo/stream_stamp.h"

#include "coredcc/lib/io/library_io.h"
#include "coredcc/lib/io/load.h"

#include <string>
#include <vector>

namespace {

using Bytes = std::vector<uint8_t>;
using dcc::test_access::Access;

struct Saves {
  Rig r;

  ComplexBlock<C> &block()
  {
    return r.data(r.a);
  }
  Bytes fresh()
  {
    litestl::io::ByteWriter w;
    const char *err = nullptr;
    UT_CHECK(topo::try_write(block().complex(), w, &err));
    return Bytes(w.data(), w.data() + w.size());
  }
  cd::Result<litestl::util::Vector<uint8_t>> save(bool repeated)
  {
    cd::SaveOptions o;
    o.repeated = repeated;
    return cd::saveLibrary(r.lib, nullptr, o);
  }
  /* A repeated save, whose kept stream must be a fresh one. */
  bool saved()
  {
    const bool ok = save(true).ok();
    UT_CHECK(ok);
    const dcc::KeptStream *kept = Access::kept(block());
    const bool same = ok && kept && kept->bytes == fresh();
    UT_CHECK(same);
    return same;
  }
  cd::Status layout(std::string_view command, const char *layout, const char *name = nullptr)
  {
    const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(command);
    UT_CHECK(def != nullptr);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, r.a)).ok());
    UT_CHECK(in.set("layout", cd::PropValue::ofString(layout)).ok());
    if (name) {
      UT_CHECK(in.set("name", cd::PropValue::ofString(name)).ok());
    }
    return r.ex.run(r.ctx, *def, std::move(in)).status();
  }
};

/* Only a repeated save keeps a stream or uses one, and it is the one written. */
void test_kept_and_used()
{
  Saves s;
  UT_CHECK(s.save(false).ok() && Access::kept(s.block()) == nullptr);
  const uint64_t size = dcc::complex_bytes(s.block().complex());
  const dcc::ComplexProvider<C> provider;
  UT_CHECK(provider.byteSize(*s.r.lib.get(s.r.a)) == size);
  UT_CHECK(s.saved());
  dcc::KeptStream &kept = *Access::kept(s.block());
  UT_CHECK(provider.byteSize(*s.r.lib.get(s.r.a)) == size + kept.bytes.size());

  /* a load of a repeated save has the same complex */
  const auto plain = s.save(false), once = s.save(true);
  UT_CHECK(plain.ok() && once.ok());
  {
    Rig to;
    cd::Runtime &rt = to.rt;
    cd::Library lib(&rt);
    cd::Context ctx{&rt, &lib, cd::PointerRef()};
    UT_CHECK(cd::loadLibrary(ctx, std::span<const uint8_t>(once->data(), size_t(once->size()))).ok());
    const cd::Result<litestl::util::Vector<uint8_t>> again = cd::saveLibrary(lib);
    UT_CHECK(again.ok() && Bytes(again->begin(), again->end()) == Bytes(plain->begin(), plain->end()));
  }

  /* a changed byte shows which saves read the kept stream */
  kept.bytes.back() ^= 1;
  const auto changed = s.save(true), other = s.save(false);
  UT_CHECK(changed.ok() && Bytes(changed->begin(), changed->end()) != Bytes(once->begin(), once->end()));
  UT_CHECK(other.ok() && Bytes(other->begin(), other->end()) == Bytes(plain->begin(), plain->end()));
  UT_CHECK(s.r.run(s.r.add, s.r.a, 1).ok() && s.saved());

  /* an open edit is refused although there is a kept stream */
  auto ed = dcc::test_access::mutable_editor(s.block());
  UT_CHECK(ed->begin("open") == EditCode::Ok);
  UT_CHECK(s.save(true).status().code() == cd::StatusCode::Busy);
  UT_CHECK(ed->commit() == EditCode::Ok);
}

/* What no command changes, but a write reads. */
void test_outside_versions()
{
  Saves s;
  UT_CHECK(s.saved());
  const auto stamp = [&] { return topo::stream_stamp(s.block().complex()); };
  const auto moves = [&](const std::function<void(Complex<C> &)> &change) {
    const topo::StreamStamp before = stamp();
    {
      auto k = dcc::test_access::mutable_complex(s.block());
      change(*k);
    }
    UT_CHECK(stamp() != before);
    UT_CHECK(s.saved() && stamp() == stamp());
  };
  moves([](Complex<C> &k) { k.frame.origin[1] += 0.5; });
  moves([](Complex<C> &k) { k.frame.frame_id++; });
  moves([](Complex<C> &k) { k.regions_dirty = !k.regions_dirty; });
  moves([](Complex<C> &k) { k.edges.set_gen_floor(k.edges.gen_floor() + 1); });
  moves([](Complex<C> &k) {
    static_cast<litestl::attr::Column<int32_t> *>(k.verts.group().find_any("tag"))->set(0, 42);
  });
}

/* Edits, new, renamed and deleted columns, undone and redone in every order a
 * walk finds, with saves at some of the steps. */
void test_walk()
{
  int saves = 0, undone = 0, redone = 0;
  for (uint32_t seed = 1; seed <= 5; seed++) {
    Saves s;
    uint32_t x = seed * 2654435761u;
    const auto next = [&](uint32_t n) {
      x ^= x << 13;
      x ^= x >> 17;
      x ^= x << 5;
      return x % n;
    };
    const char *names[] = {"UVMap", "Other", "Third"};
    for (int step = 0; step < 60; step++) {
      switch (next(9)) {
      case 0: (void)s.r.run(s.r.add, s.r.a, seed * 1000 + step); break;
      case 1: (void)s.layout(dcc::kComplexUnwrapCommand, names[next(3)]); break;
      case 2: (void)s.layout(dcc::kComplexRenameLayoutCommand, names[next(3)], names[next(3)]); break;
      case 3: (void)s.layout(dcc::kComplexDeleteLayoutCommand, names[next(3)]); break;
      case 4:
      case 5:
      case 6: undone += s.r.ex.undo(s.r.ctx).ok(); break;
      default: redone += s.r.ex.redo(s.r.ctx).ok(); break;
      }
      if (next(3) != 0) {
        saves++;
        if (!s.saved()) {
          fprintf(stderr, "  seed %u, step %d\n", seed, step);
          return;
        }
      }
    }
  }
  UT_CHECK(saves > 120 && undone > 20 && redone > 20);
}

/* The version of a group repeats here with another layout name (the schema
 * stamp a redo restores is older than the newest column): the stamp must not. */
void test_repeated_version()
{
  Saves s;
  UT_CHECK(s.layout(dcc::kComplexUnwrapCommand, "UVMap").ok());
  UT_CHECK(s.layout(dcc::kComplexRenameLayoutCommand, "UVMap", "Other").ok());
  UT_CHECK(s.layout(dcc::kComplexUnwrapCommand, "Third").ok());
  for (int i = 0; i < 2; i++) {
    int n = 0;
    while (s.r.history.cursor() > 0 && s.r.ex.undo(s.r.ctx).ok() && n++ < 10) {
      UT_CHECK(s.saved());
    }
    for (n = 0; s.r.history.cursor() < s.r.history.size() && s.r.ex.redo(s.r.ctx).ok() && n < 10; n++) {
      UT_CHECK(s.saved());
    }
  }
}

} // namespace

int main()
{
  test_kept_and_used();
  test_outside_versions();
  test_repeated_version();
  test_walk();
  return ut_test_end();
}
