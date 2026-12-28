#pragma once

/* For the tests of proc's evaluator: value types that have ids and references and no geometry, and
 * ops on them. A body and points are lists of elements; an element has an id, a number that stands
 * for its geometry, and may name another element.
 *
 * What an op does is written once, in run_kernel(). Both the evaluator's op functions and the
 * reference evaluator (proc_reference.h) call it, each with ids of its own. So a kernel may compare
 * ids, and nothing in its result may depend on their values or their order. */

#include "ubertopo/proc/nodes/columns/number_ops.h"
#include "ubertopo/proc/nodes/place/prototype.h"
#include "ubertopo/proc/run/ids.h"
#include "ubertopo/proc/run/op_call.h"
#include "ubertopo/proc/run/run.h"

#include "proc_rig.h"

#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ubertopo::test {

struct Element {
  PersistentId id;
  /** The element it names, in the same body or not; or the null id. */
  PersistentId other;
  uint64_t geo = 0;
};

/** The value of any of the test's types: `n`umber, `b`ody, `p`oints, `r`ef or `c`hoice (a bool); 0 for
 * none. */
struct Val {
  char kind = 0;
  /** For a choice 1 or 0. */
  double n = 0;
  std::vector<Element> items;
  PersistentId ref;
};

struct Elements : Object {
  std::vector<Element> items;
};
struct ElementRef : Object {
  PersistentId id;
};

inline uint64_t mix(uint64_t a, uint64_t b, uint64_t c = 0)
{
  Random r(a * 0x9e3779b97f4a7c15ull + b * 0xbf58476d1ce4e5b9ull + c * 31 + 7);
  return r.next();
}

/** Names of cases that a graph met, for counting. */
using Features = std::set<std::string>;

struct Kernel {
  std::vector<Val> in;
  int64_t v = 0;
  const Value *snapshot = nullptr;
  /** An id for an element made from @p a and @p b, the @p i-th of its kind. */
  std::function<PersistentId(const char *what, uint64_t i, PersistentId a, PersistentId b)> make;
  Features *features = nullptr;

  Val out[2];
  std::string error;

  void saw(const char *feature)
  {
    if (features) {
      features->insert(feature);
    }
  }
};

inline constexpr size_t kMostElements = 40;

inline const Element *find_element(const std::vector<Element> &items, PersistentId id)
{
  for (const Element &e : items) {
    if (e.id == id) {
      return &e;
    }
  }
  return nullptr;
}

struct KernelDef {
  const char *name;
  /** Types of the inputs and outputs; an upper case letter is an optional input. */
  const char *in;
  const char *out;
  void (*run)(Kernel &k);
};

namespace kernels {

inline void num(Kernel &k)
{
  k.out[0].n = double(k.v);
}
inline void add(Kernel &k)
{
  k.out[0].n = std::fmod(2 * k.in[0].n + k.in[1].n, 7);
}
inline void odd(Kernel &k)
{
  k.out[0].n = int(k.in[0].n + double(k.v)) & 1;
}
inline void count(Kernel &k)
{
  k.out[0].n = double(k.in[0].items.size());
}
inline void box(Kernel &k)
{
  const int n = 2 + (int(k.in[0].n) & 1);
  for (int i = 0; i < n; i++) {
    Element e;
    e.id = k.make("corner", uint64_t(i), {}, {});
    e.other = i > 0 ? k.out[0].items[0].id : PersistentId();
    e.geo = mix(uint64_t(k.in[0].n), uint64_t(k.v), uint64_t(i));
    k.out[0].items.push_back(e);
  }
  k.out[1].ref = k.out[0].items[0].id;
  k.saw("op that makes elements");
}
inline void points(Kernel &k)
{
  const int n = 1 + int(k.in[0].n + double(k.v)) % 3;
  for (int i = 0; i < n; i++) {
    k.out[0].items.push_back(Element{k.make("point", uint64_t(i), {}, {}), {}, uint64_t(i) + 1});
  }
}
inline void document(Kernel &k)
{
  for (const SnapshotRow &row : k.snapshot->rows) {
    k.out[0].items.push_back(Element{row.id, {}, uint64_t(row.v[0] * 8)});
    k.saw("ids from the document");
  }
}
/* Keeps the body's elements and makes two from the face. */
inline void extrude(Kernel &k)
{
  k.out[0] = k.in[0];
  const Element *found = find_element(k.in[0].items, k.in[1].ref);
  if (!found) {
    k.saw(k.in[1].ref == PersistentId() ? "extrude without a face" : "a Ref its body doesn't have");
    return;
  }
  k.saw("a Ref finds its element");
  k.out[1] = k.in[1];
  const Element face = *found;
  std::vector<Element> &items = k.out[0].items;
  for (int j = 0; j < 2; j++) {
    const Element side{k.make("side", uint64_t(j), face.id, {}), face.id, mix(face.geo, uint64_t(j), 5)};
    bool known = false;
    for (Element &e : items) {
      if (e.id == side.id) {
        e.geo = mix(e.geo, 6);
        known = true;
        k.saw("an op meets what it made in an earlier run");
      }
    }
    if (!known && items.size() < kMostElements) {
      items.push_back(side);
      k.saw("op that keeps some elements and makes others");
    }
    if (j == 0 && (k.v & 1)) {
      k.out[1].ref = side.id;
    }
  }
}
inline void cut(Kernel &k)
{
  for (const Element &e : k.in[0].items) {
    if (mix(e.geo, uint64_t(k.v)) % 4 != 0 || (k.in[1].kind && e.id == k.in[1].ref)) {
      k.out[0].items.push_back(e);
    }
  }
}
inline void move(Kernel &k)
{
  k.out[0].items = k.in[0].items;
  for (Element &e : k.out[0].items) {
    e.geo = mix(e.geo, k.in[1].kind ? uint64_t(k.in[1].n) : 99, uint64_t(k.v));
  }
}
inline void pick(Kernel &k)
{
  const std::vector<Element> &items = k.in[0].items;
  if (!items.empty()) {
    const Element &e = items[size_t(k.v) / 2 % items.size()];
    k.out[0].ref = k.v & 1 ? e.other : e.id;
  }
}
inline void look(Kernel &k)
{
  const Element *e = find_element(k.in[0].items, k.in[1].ref);
  k.out[0].n = k.in[1].ref == PersistentId() ? 5 : e ? double(e->geo % 5) : 6;
  if (e) {
    k.saw("a Ref finds its element");
  }
}
/* Every element that names nothing names the ref. */
inline void link(Kernel &k)
{
  k.out[0].items = k.in[0].items;
  for (Element &e : k.out[0].items) {
    if (e.other == PersistentId() && !(k.in[1].ref == PersistentId())) {
      e.other = k.in[1].ref;
      k.saw("an element that names one elsewhere");
    }
  }
}
inline void place(Kernel &k)
{
  const std::vector<Element> &body = k.in[0].items;
  if (body.size() * k.in[1].items.size() > kMostElements) {
    return;
  }
  for (const Element &at : k.in[1].items) {
    for (const Element &e : body) {
      Element copy{k.make("copy", 0, at.id, e.id), e.other, mix(at.geo, e.geo)};
      if (find_element(body, e.other)) {
        copy.other = k.make("copy", 0, at.id, e.other);
      }
      k.out[0].items.push_back(copy);
      k.saw("place");
    }
  }
}
inline void merge(Kernel &k)
{
  k.out[0].items = k.in[0].items;
  for (const Element &e : k.in[1].items) {
    if (find_element(k.in[0].items, e.id)) {
      k.error = "both bodies have an element";
      k.saw("merge that fails");
      return;
    }
    if (k.out[0].items.size() < kMostElements) {
      k.out[0].items.push_back(e);
      k.saw("merge");
    }
  }
}
/* A merge that takes an element once if it comes twice. */
inline void join(Kernel &k)
{
  k.out[0].items = k.in[0].items;
  for (const Element &e : k.in[1].items) {
    if (find_element(k.in[0].items, e.id)) {
      k.saw("one element by two routes");
    }
    else if (k.out[0].items.size() < kMostElements) {
      k.out[0].items.push_back(e);
      k.saw("merge");
    }
  }
}
/* Each element of the second goes half way from where the first has it. */
inline void follow(Kernel &k)
{
  k.out[0].items = k.in[1].items;
  for (Element &e : k.out[0].items) {
    const Element *old = find_element(k.in[0].items, e.id);
    e.geo = mix(e.geo, old ? old->geo : 0, 8);
    if (old) {
      k.saw("follow finds an earlier position");
    }
  }
}

} // namespace kernels

inline const KernelDef kKernels[] = {
    {"t.num", "", "n", kernels::num},
    {"t.add", "nn", "n", kernels::add},
    {"t.count", "b", "n", kernels::count},
    {"t.odd", "n", "c", kernels::odd},
    {"t.box", "n", "br", kernels::box},
    {"t.points", "n", "p", kernels::points},
    {"t.document", "", "p", kernels::document},
    {"t.extrude", "br", "br", kernels::extrude},
    {"t.cut", "bR", "b", kernels::cut},
    {"t.move", "bN", "b", kernels::move},
    {"t.offset", "pN", "p", kernels::move},
    {"t.pick", "b", "r", kernels::pick},
    {"t.look", "br", "n", kernels::look},
    {"t.link", "br", "b", kernels::link},
    {"t.place", "bp", "b", kernels::place},
    {"t.merge", "bb", "b", kernels::merge},
    {"t.join", "Bb", "b", kernels::join},
    {"t.join_points", "Pp", "p", kernels::join},
    {"t.follow", "pp", "p", kernels::follow},
    {"t.blend", "bb", "b", kernels::follow},
};

/** The table's types and ops. */
struct ElementTable {
  OpTable table;
  TypeId body, points, ref, rows;

  TypeId type(char kind) const
  {
    return kind == 'n' ? kFloat : kind == 'c' ? kBool : kind == 'b' ? body : kind == 'p' ? points : ref;
  }
  char kind(TypeId type) const
  {
    return type == kFloat ? 'n' : type == kBool ? 'c' : type == body ? 'b' : type == points ? 'p' : type == ref ? 'r' : 0;
  }
  /** What a value of the evaluator holds. */
  Val val(const Datum &d) const
  {
    Val v;
    v.kind = kind(d.type());
    if (v.kind == 'n') {
      v.n = d.value().f[0];
    }
    else if (v.kind == 'c') {
      v.n = d.value().b;
    }
    else if (v.kind == 'r') {
      v.ref = static_cast<const ElementRef &>(*d.object()).id;
    }
    else if (v.kind) {
      v.items = static_cast<const Elements &>(*d.object()).items;
    }
    return v;
  }
};

namespace detail {

template <int kIndex> void op_function(OpCall &c);

inline void put_bytes(string &out, PersistentId id)
{
  uint8_t bytes[16];
  id.to_le_bytes(bytes);
  for (uint8_t b : bytes) {
    out += char(b);
  }
}
inline PersistentId take_id(std::string_view &bytes)
{
  const PersistentId id = PersistentId::from_le_bytes(reinterpret_cast<const uint8_t *>(bytes.data()));
  bytes.remove_prefix(16);
  return id;
}

} // namespace detail

/** The ids that @p v lists, one by one, also those that it keeps in order. */
inline IdList listed_ids(const TypeFns &fns, const Object &v)
{
  IdList out;
  fns.ids(v, out);
  for (const IdList::Ready &ready : out.ready_elements) {
    out.elements.concat(ready.sorted);
  }
  for (const std::span<const PersistentId> &ready : out.ready_mentions) {
    out.mentions.concat(ready);
  }
  out.ready_elements.clear();
  out.ready_mentions.clear();
  return out;
}

namespace detail {

inline TypeFns element_fns()
{
  TypeFns f;
  f.hash = [](const Object &o, Hasher128 &h) {
    const Elements &v = static_cast<const Elements &>(o);
    h.u64(v.items.size());
    for (const Element &e : v.items) {
      h.h128(e.id).h128(e.other).u64(e.geo);
    }
  };
  f.ids = [](const Object &o, IdList &out) {
    for (const Element &e : static_cast<const Elements &>(o).items) {
      out.element(e.id);
      out.mention(e.other);
    }
  };
  f.rename = [](const Object &o, const IdMap &map, string &) {
    Elements v = static_cast<const Elements &>(o);
    for (Element &e : v.items) {
      e.id = map(e.id);
      e.other = map(e.other);
    }
    return make_object(std::move(v));
  };
  f.write = [](const Object &o, string &out) {
    for (const Element &e : static_cast<const Elements &>(o).items) {
      put_bytes(out, e.id);
      put_bytes(out, e.other);
      put_bytes(out, PersistentId{e.geo, 0});
    }
  };
  f.read = [](const ReadContext &, std::string_view bytes, string &why) {
    Elements v;
    if (bytes.size() % 48 != 0) {
      why = "not a whole number of elements";
      return ObjectPtr();
    }
    while (!bytes.empty()) {
      const PersistentId id = take_id(bytes), other = take_id(bytes), geo = take_id(bytes);
      if (geo.hi != 0) {
        why = "an element has two numbers";
        return ObjectPtr();
      }
      v.items.push_back(Element{id, other, geo.lo});
    }
    return make_object(std::move(v));
  };
  f.bytes = [](const Object &o) {
    const Elements &v = static_cast<const Elements &>(o);
    return kBlockBytes + int64_t(sizeof(Elements) + v.items.capacity() * sizeof(Element));
  };
  return f;
}

inline TypeFns ref_fns()
{
  TypeFns f;
  f.hash = [](const Object &o, Hasher128 &h) { h.h128(static_cast<const ElementRef &>(o).id); };
  f.ids = [](const Object &o, IdList &out) { out.mention(static_cast<const ElementRef &>(o).id); };
  f.rename = [](const Object &o, const IdMap &map, string &) {
    ElementRef v = static_cast<const ElementRef &>(o);
    v.id = map(v.id);
    return make_object(std::move(v));
  };
  f.write = [](const Object &o, string &out) { put_bytes(out, static_cast<const ElementRef &>(o).id); };
  f.read = [](const ReadContext &, std::string_view bytes, string &why) {
    if (bytes.size() != 16) {
      why = "not an id";
      return ObjectPtr();
    }
    ElementRef v;
    v.id = take_id(bytes);
    return make_object(std::move(v));
  };
  f.bytes = [](const Object &) { return kBlockBytes + int64_t(sizeof(ElementRef)); };
  return f;
}

} // namespace detail

/** The one table of these tests, as op functions have no other way to its types. */
inline const ElementTable &element_table();

namespace detail {

template <int kIndex> void op_function(OpCall &c)
{
  const KernelDef &def = kKernels[kIndex];
  const ElementTable &t = element_table();
  Kernel k;
  for (int i = 0; def.in[i]; i++) {
    k.in.push_back(c.given(i) ? t.val(c.input(i)) : Val());
  }
  k.v = c.param(0).i;
  k.snapshot = &c.param(0);
  k.make = [&](const char *what, uint64_t i, PersistentId a, PersistentId b) { return c.make_id(what, i, a, b); };
  def.run(k);
  if (!k.error.empty()) {
    c.fail(k.error.c_str(), 1);
    return;
  }
  for (int i = 0; def.out[i]; i++) {
    if (def.out[i] == 'n') {
      c.give_number(i, k.out[i].n);
    }
    else if (def.out[i] == 'c') {
      Value choice;
      choice.type = kBool;
      choice.b = k.out[i].n != 0;
      c.give(i, choice);
    }
    else if (def.out[i] == 'r') {
      ElementRef r;
      r.id = k.out[i].ref;
      c.give(i, make_object(std::move(r)));
    }
    else {
      Elements e;
      e.items = std::move(k.out[i].items);
      c.give(i, make_object(std::move(e)));
    }
  }
}

template <int kIndex = 0> void add_ops(ElementTable &t)
{
  if constexpr (kIndex < int(std::size(kKernels))) {
    const KernelDef &def = kKernels[kIndex];
    OpDef op;
    op.name = def.name;
    const char *const names[] = {"a", "b"};
    for (int i = 0; def.in[i]; i++) {
      op.inputs.append(input(names[i], t.type(char(def.in[i] | 0x20)), !(def.in[i] & 0x20)));
    }
    for (int i = 0; def.out[i]; i++) {
      op.outputs.append(OutputDef{i ? "face" : "out", t.type(def.out[i])});
    }
    op.params.append(ParamDef{"v", def.run == kernels::document ? t.rows : kInt, false, Value()});
    op.fn = op_function<kIndex>;
    string why;
    UT_CHECK(t.table.add_op(std::move(op), why) >= 0);
    add_ops<kIndex + 1>(t);
  }
}

} // namespace detail

inline const ElementTable &element_table()
{
  static const ElementTable table = [] {
    ElementTable t;
    string why;
    TypeDef def;
    def.fns = detail::element_fns();
    def.name = "body";
    t.body = t.table.add_type(def, why);
    def.name = "points";
    t.points = t.table.add_type(def, why);
    def.name = "ref";
    def.kind = TypeKind::Ref;
    def.fns = detail::ref_fns();
    t.ref = t.table.add_type(def, why);
    def = TypeDef();
    def.name = "rows";
    def.kind = TypeKind::Snapshot;
    def.row = "row";
    def.columns = 1;
    t.rows = t.table.add_type(def, why);
    detail::add_ops(t);
    UT_CHECK(add_number_ops(t.table, why));
    for (TypeId type : {kFloat, kInt, t.body, t.points, t.ref}) {
      UT_CHECK(t.table.add_feedback(type, why) >= 0);
    }
    for (TypeId type : {kFloat, t.body, t.points, t.ref}) {
      UT_CHECK(t.table.add_switch(type, why) >= 0);
    }
    return t;
  }();
  return table;
}

/** An id from the document. */
inline PersistentId document_id(int i)
{
  return ident::derive(ident::tag::TestOnly, "document", i);
}

/** Makes the values of the column `prototype` that test.prototypes gives: a body with one element and no connectors.
 * Each @p i gives another one. The element is as if made in the root, or with @p levels from the document. */
inline ObjectPtr test_prototype(const OpTable &table, int i, bool levels = false)
{
  Elements body;
  body.items.push_back(Element{document_id(i), {}, uint64_t(i) + 1});
  const TypeId type = table.find_type("body");
  ObjectPtr object = make_object(std::move(body));
  IdBook book;
  if (levels) {
    book.others.append(IdBook::Level{document_id(i), -1});
  }
  bool has_ids = false;
  string why;
  UT_CHECK(check_book(table, type, *object, book, has_ids, why));
  return make_object(Prototype(table, Datum(table, type, std::move(object), std::move(book), has_ids), {}));
}

namespace detail {

inline void test_prototypes(OpCall &c)
{
  const int64_t count = c.input(0).value().i;
  if (count < 0 || count > c.max_ids()) {
    return c.fail("test.prototypes: the count is negative or too large", 0);
  }
  Rows rows{int(count)};
  CellsBuilder names(CellType::String, int(count)), prototypes(CellType::Prototype, int(count));
  for (int i = 0; i < int(count); i++) {
    string name;
    append_int(name, i);
    rows.add(c.make_id(view(name)), ident::derive(ident::tag::ProcDraw, "name", view(name)));
    names.add_text(view(name));
    prototypes.add_prototype(test_prototype(c.table(), i, c.param(0).b));
  }
  string why;
  Collection out(std::move(rows));
  out.set("name", names.finish(why));
  out.set("prototype", prototypes.finish(why));
  c.give(0, make_object(std::move(out)));
}

} // namespace detail

/** Adds `test.prototypes`: a collection with the columns `name` and `prototype` and a row for each number below
 * `count`, each with a prototype of its own. `levels` is test_prototype()'s. The table needs
 * add_prototype_ops() first. */
inline bool add_test_prototypes(OpTable &t, string &why)
{
  OpDef op;
  op.name = "test.prototypes";
  op.inputs.append(input("count", kInt, false));
  op.outputs.append(OutputDef{"items", t.find_type(kCollType)});
  op.params.append(ParamDef{"levels", kBool, false, Value()});
  op.fn = detail::test_prototypes;
  op.tier = OpTier::Exact;
  return t.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::test
