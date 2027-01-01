#pragma once

/* For the tests of ubertopo.complex.chamfer: a body in a block, the command, and short ways to write its inputs and to read its
 * outputs. Include it after dcc_rig.h. */

#include "ubertopo/dcc/complex_chamfer.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/validate.h"

#include "../support/chamfer_picture.h"

#include <cstring>
#include <functional>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace {

using chamfer_test::BuildHow;
using chamfer_test::D3;
using chamfer_test::face_name;
using chamfer_test::Picture;
using chamfer_test::Shape;
using chamfer_test::vert_name;
using ident::PersistentId;
using SC = cd::StatusCode;
using V = cd::PropValue;
using Ids = std::vector<PersistentId>;
using Bytes = std::vector<uint8_t>;
/* The inputs of a call, by name. */
using Inputs = std::vector<std::pair<const char *, V>>;

V text(std::string_view s)
{
  return V::ofString(s);
}
V num(double d)
{
  return V::ofFloat(d);
}
V bytes(const Bytes &b)
{
  return V::ofBytes(std::span<const uint8_t>(b.data(), b.size()));
}
Bytes bytes_of(const Ids &ids)
{
  Bytes b(ids.size() * 16);
  for (size_t i = 0; i < ids.size(); i++) {
    dcc::views_detail::put_id(b.data() + 16 * i, ids[i]);
  }
  return b;
}
V ids(const Ids &list)
{
  return bytes(bytes_of(list));
}
V key(const PersistentId &id)
{
  return text(dcc::id_key(id));
}
V list(const std::vector<V> &items)
{
  litestl::util::Vector<V> out;
  for (const V &v : items) {
    out.append(v);
  }
  return V::ofList(std::move(out));
}
V numbers(const std::vector<double> &d)
{
  return V::ofNumbers(std::span<const double>(d.data(), d.size()));
}
/* a struct */
V fields(const Inputs &in)
{
  litestl::util::Vector<V::Field> out;
  for (const auto &[name, v] : in) {
    out.append({name, v});
  }
  return V::ofStruct(std::move(out));
}
template <typename T> Bytes raw(const T &x)
{
  Bytes b(sizeof x);
  std::memcpy(b.data(), &x, sizeof x);
  return b;
}

Ids ids_in(const V &v)
{
  const std::span<const uint8_t> b = v.asBytes();
  UT_CHECK(b.size() % 16 == 0);
  Ids out;
  for (size_t i = 0; i + 16 <= b.size(); i += 16) {
    PersistentId id;
    id.hi = dcc::elements_detail::get_u64_be(b.data() + i), id.lo = dcc::elements_detail::get_u64_be(b.data() + i + 8);
    out.push_back(id);
  }
  return out;
}

bool has(const cd::Status &s, SC code, const std::string &what)
{
  const bool ok = s.code() == code && std::string(s.message()).find(what) != std::string::npos;
  if (!ok) {
    fprintf(stderr, "  -> wanted %s with \"%s\", got %s: %s\n", cd::statusCodeName(code), what.c_str(),
            cd::statusCodeName(s.code()), s.message());
  }
  return ok;
}

/* A rig with a body in a third block, and the command. Faces and vertices have the names face_name() and vert_name().
 * If it isn't @p solid, its regions may be missing, as for a body that crosses itself. */
struct Chamfers {
  Rig r;
  cd::BlockHandle h;
  const cd::CommandDef *def = nullptr;
  bool outside = false; /* changed without a command. The next command then clears the journal */

  explicit Chamfers(const Shape &s, BuildHow how = {}, bool solid = true,
                    const std::function<void(Complex<C> &)> &prepare = {}, bool must_build = true)
  {
    def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexChamferCommand);
    UT_CHECK(def != nullptr);
    Complex<C> k;
    if (!chamfer_test::build<C>(s, k, how) && (solid || k.faces.live_count() == 0)) {
      UT_CHECK(!must_build);
      return; /* without the block `h` */
    }
    if (solid) {
      k.regions.for_each_live([&](uint32_t i) {
        if (i != 0) {
          topo::set_occupancy(k, RegionRef(i), topo::Occupancy::Solid);
        }
      });
    }
    if (prepare) {
      prepare(k);
    }
    cd::Result<cd::BlockHandle> made = dcc::create_complex_block<C>(r.lib, "Body", std::move(k));
    UT_CHECK(made.ok());
    if (made.ok()) {
      h = *made;
      r.lib.setFlag(h, cd::BlockFlags::Root, true);
    }
  }
  const Complex<C> &k()
  {
    return r.data(h).complex();
  }
  const topo::Editor<C> &ed()
  {
    return r.data(h).editor();
  }
  PersistentId hash()
  {
    return content_hash(k());
  }
  Picture now()
  {
    return chamfer_test::picture<C>(k());
  }
  bool live(Grp g, const PersistentId &id)
  {
    return ed().find_id(g, id).count == 1;
  }
  PersistentId vert(const D3 &p)
  {
    PersistentId out;
    for (const auto &[id, at] : now().verts) {
      out = chamfer_test::len(chamfer_test::sub(at, p)) < 1e-9 ? id : out;
    }
    UT_CHECK(out != ident::kNoId);
    return out;
  }
  PersistentId edge(const D3 &p, const D3 &q)
  {
    const PersistentId a = vert(p), b = vert(q);
    PersistentId out;
    for (const auto &[id, e] : now().edges) {
      out = (e.ends[0] == a && e.ends[1] == b) || (e.ends[0] == b && e.ends[1] == a) ? id : out;
    }
    UT_CHECK(out != ident::kNoId);
    return out;
  }
  Ids edges_at(const D3 &p)
  {
    const PersistentId v = vert(p);
    Ids out;
    for (const auto &[id, e] : now().edges) {
      if (e.ends[0] == v || e.ends[1] == v) {
        out.push_back(id);
      }
    }
    return out;
  }
  Ids all_edges()
  {
    Ids out;
    for (const auto &[id, e] : now().edges) {
      out.push_back(id);
    }
    return out;
  }

  cd::PropertyBag bag(const Inputs &in)
  {
    cd::PropertyBag b = def->newInputs();
    UT_CHECK(b.set("block", block_ptr(r.lib, h)).ok());
    for (const auto &[name, v] : in) {
      const cd::Status s = b.set(name, v);
      if (!s.ok()) {
        fprintf(stderr, "  input %s: %s\n", name, s.message());
        UT_CHECK(false);
      }
    }
    return b;
  }
  cd::Result<cd::PropertyBag> run(const Inputs &in)
  {
    return r.ex.run(r.ctx, *def, bag(in));
  }
  cd::Status can_run(const Inputs &in)
  {
    return r.ex.canRun(r.ctx, *def, bag(in));
  }
  cd::Status undo()
  {
    return r.ex.undo(r.ctx);
  }
  cd::Status redo()
  {
    return r.ex.redo(r.ctx);
  }
};

} // namespace
