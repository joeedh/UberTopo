#include "spike_ops.h"

#include "ubertopo/proc/value/bytes.h"
#include "ubertopo/topo/io.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ubertopo::proc_spike {

using litestl::io::ByteReader;
using litestl::io::ByteWriter;
using proc::Hasher128;
using proc::IdList;
using proc::IdMap;
using proc::Object;
using proc::ObjectPtr;

namespace {

const topo::Complex<double> &complex_of(const Object &v)
{
  return static_cast<const Body &>(v).k;
}

void append_bytes(const ByteWriter &w, string &out)
{
  proc::append(out, std::string_view(reinterpret_cast<const char *>(w.data()), w.size()));
}

void put_id(ByteWriter &w, PersistentId id)
{
  uint8_t bytes[16];
  id.to_le_bytes(bytes);
  w.put(bytes, sizeof(bytes));
}

PersistentId take_id(ByteReader &r)
{
  uint8_t bytes[16];
  r.get(bytes, sizeof(bytes));
  return PersistentId::from_le_bytes(bytes);
}

/* What every body takes besides the pages of its columns and its own block: the columns themselves, the pools of
 * its geometry, the sets of free slots. Measured with test_proc_cache --measure. */
constexpr int64_t kComplexBytes = 13800;

/* The allocated pages, not the rows: a body of 8 vertices has pages for 16 of each element. */
int64_t column_bytes(const litestl::attr::ColumnBase &c)
{
  constexpr int64_t kPageHeader = proc::kBlockBytes + 32; /* RcBuffer's header and alignment */
  int64_t sum = c.page_count() > 1 ? proc::kBlockBytes + int64_t(c.resize_bytes(c.size())) : 0;
  const int64_t page = int64_t(1) << c.page_shift();
  for (uint32_t p = 0; p < c.page_count(); p++) {
    if (c.page_state(p) == litestl::attr::PageState::Dense) {
      int64_t rows = page;
      if (p + 1 == c.page_count()) {
        rows = std::min<int64_t>(litestl::attr::kTailMinCapacity, page);
        while (rows < int64_t(c.size()) - int64_t(p) * page) {
          rows *= 2;
        }
      }
      sum += kPageHeader + rows * c.elem_size();
    }
  }
  return sum;
}

int64_t body_bytes(const topo::Complex<double> &k)
{
  int64_t sum = proc::kBlockBytes + int64_t(sizeof(Body)) + kComplexBytes;
  for (const litestl::attr::AttrGroup *g :
       {&k.verts.group(), &k.edges.group(), &k.coedges.group(), &k.loops.group(), &k.faces.group(),
        &k.faces.sides().group(), &k.shells.group(), &k.regions.group(), &k.global.group()})
  {
    for (uint32_t i = 0; i < g->column_count(); i++) {
      sum += column_bytes(g->column(i));
    }
  }
  const topo::FrozenCaches &c = k.caches;
  for (const Vector<uint32_t> *v : {&c.v2e_off, &c.v2e, &c.shell_off, &c.shell_sides, &c.face_incl_off, &c.face_incl,
                                    &c.region_incl_off, &c.region_incl})
  {
    sum += proc::heap_bytes(*v);
  }
  return sum;
}

} // namespace

proc::TypeFns body_fns()
{
  proc::TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) { h.h128(topo::content_hash(complex_of(v))); };
  f.ids = [](const Object &v, IdList &out) {
    const topo::Complex<double> &k = complex_of(v);
    k.verts.for_each_live([&](uint32_t i) { out.element(k.vert_id(topo::VertRef(i))); });
    k.faces.for_each_live([&](uint32_t i) { out.element(k.face_id(topo::FaceRef(i))); });
  };
  f.rename = [](const Object &v, const IdMap &map, string &why) {
    Body out;
    if (!rename_body(complex_of(v), map, out.k, why)) {
      return ObjectPtr();
    }
    return proc::make_object(std::move(out));
  };
  f.write = [](const Object &v, string &out) {
    ByteWriter w;
    topo::write(complex_of(v), w);
    append_bytes(w, out);
  };
  f.read = [](const proc::ReadContext &, std::string_view bytes, string &why) {
    Body out;
    ByteReader r(bytes.data(), bytes.size());
    topo::ReadOptions options;
    options.validate = true;
    /* no element takes less than a byte */
    options.limits.max_elements = uint32_t(std::min(bytes.size(), size_t(options.limits.max_elements)));
    const char *error = nullptr;
    if (!topo::read(out.k, r, options, &error) || !r.at_end()) {
      why = string("not a complex: ") + (error ? error : "bytes are left over");
      return ObjectPtr();
    }
    /* an older format would be written in another way */
    ByteWriter w;
    if (!topo::try_write(out.k, w, &error) || w.size() != bytes.size() ||
        memcmp(w.data(), bytes.data(), bytes.size()) != 0)
    {
      why = "a complex that isn't in the form it would be written in";
      return ObjectPtr();
    }
    return proc::make_object(std::move(out));
  };
  f.bytes = [](const Object &v) { return body_bytes(complex_of(v)); };
  return f;
}

proc::TypeFns points_fns()
{
  proc::TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) {
    const Points &p = static_cast<const Points &>(v);
    h.u64(p.items.size());
    for (const PathPoint &at : p.items) {
      h.h128(at.id).f64_bits(at.pos[0]).f64_bits(at.pos[1]).f64_bits(at.pos[2]);
    }
  };
  f.ids = [](const Object &v, IdList &out) {
    for (const PathPoint &at : static_cast<const Points &>(v).items) {
      out.element(at.id);
    }
  };
  f.rename = [](const Object &v, const IdMap &map, string &) {
    Points out = static_cast<const Points &>(v);
    for (PathPoint &at : out.items) {
      at.id = map(at.id);
    }
    return proc::make_object(std::move(out));
  };
  f.write = [](const Object &v, string &out) {
    ByteWriter w;
    for (const PathPoint &at : static_cast<const Points &>(v).items) {
      put_id(w, at.id);
      for (int c = 0; c < 3; c++) {
        const double x = at.pos[c];
        w.put(&x, sizeof(x));
      }
    }
    append_bytes(w, out);
  };
  f.read = [](const proc::ReadContext &, std::string_view bytes, string &why) {
    constexpr size_t kRow = 16 + 3 * sizeof(double);
    if (bytes.size() % kRow != 0) {
      why = "not a whole number of points";
      return ObjectPtr();
    }
    Points out;
    ByteReader r(bytes.data(), bytes.size());
    while (r.remaining() > 0) {
      PathPoint at;
      at.id = take_id(r);
      for (int c = 0; c < 3; c++) {
        double x = 0;
        r.get(&x, sizeof(x));
        if (!std::isfinite(x)) {
          why = "a point whose position isn't finite";
          return ObjectPtr();
        }
        at.pos[c] = x;
      }
      out.items.append(at);
    }
    return proc::make_object(std::move(out));
  };
  f.bytes = [](const Object &v) {
    return proc::kBlockBytes + int64_t(sizeof(Points)) + proc::heap_bytes(static_cast<const Points &>(v).items);
  };
  return f;
}

proc::TypeFns face_fns()
{
  proc::TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) { h.h128(static_cast<const FaceName &>(v).id); };
  f.ids = [](const Object &v, IdList &out) { out.mention(static_cast<const FaceName &>(v).id); };
  f.rename = [](const Object &v, const IdMap &map, string &) {
    FaceName out;
    out.id = map(static_cast<const FaceName &>(v).id);
    return proc::make_object(std::move(out));
  };
  f.write = [](const Object &v, string &out) {
    ByteWriter w;
    put_id(w, static_cast<const FaceName &>(v).id);
    append_bytes(w, out);
  };
  f.read = [](const proc::ReadContext &, std::string_view bytes, string &why) {
    if (bytes.size() != 16) {
      why = "not an id";
      return ObjectPtr();
    }
    FaceName out;
    ByteReader r(bytes.data(), bytes.size());
    out.id = take_id(r);
    return proc::make_object(std::move(out));
  };
  f.bytes = [](const Object &) { return proc::kBlockBytes + int64_t(sizeof(FaceName)); };
  return f;
}

bool add_op(proc::OpTable &table, const char *name, std::initializer_list<SocketSpec> inputs,
            std::initializer_list<SocketSpec> outputs, proc::OpFn fn, string &why)
{
  proc::OpDef op;
  op.name = name;
  for (const SocketSpec &s : inputs) {
    op.inputs.append(proc::InputDef{s.name, s.type, false, proc::Value()});
  }
  for (const SocketSpec &s : outputs) {
    op.outputs.append(proc::OutputDef{s.name, s.type});
  }
  op.fn = fn;
  op.tier = proc::OpTier::Exact; /* all of the spike's: + - * /, std::sqrt, std::floor and exact predicates */
  return table.add_op(std::move(op), why) >= 0;
}

bool add_spike_ops(proc::OpTable &table, SpikeTypes &types, string &why)
{
  auto add = [&](const char *name, proc::TypeKind kind, proc::TypeFns fns, proc::TypeId &id) {
    proc::TypeDef def;
    def.name = name;
    def.kind = kind;
    def.fns = fns;
    if (kind == proc::TypeKind::Snapshot) {
      def.row = "point";
      def.columns = 3;
    }
    id = table.add_type(std::move(def), why);
    return id >= 0;
  };
  return add("body", proc::TypeKind::Opaque, body_fns(), types.body) &&
         add("points", proc::TypeKind::Opaque, points_fns(), types.points) &&
         add("ref.face", proc::TypeKind::Ref, face_fns(), types.face) &&
         add("curve", proc::TypeKind::Snapshot, {}, types.curve) && add_points_ops(table, types, why) &&
         add_body_ops(table, types, why) && table.add_feedback(types.points, why) >= 0 &&
         table.add_feedback(types.body, why) >= 0;
}

} // namespace ubertopo::proc_spike
