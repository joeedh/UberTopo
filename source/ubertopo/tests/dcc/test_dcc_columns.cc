/* The column commands (forgedcc's script geometry plan §3.6): each type of the
 * first set added, written by keys and by ids, and read back whole and by keys;
 * the add and the write as separate undo steps; AlreadyExists leaving the
 * history as it was; each refusal; listColumns with UV layouts' decoded names;
 * a coedge column read whole; inputs that a later run doesn't inherit; and no
 * undo step for values that are there already. */

#include "dcc_rig.h"
#include "nothing_to_do.h"

#include "ubertopo/dcc/complex_columns.h"
#include "ubertopo/dcc/complex_unwrap.h"

#include "coredcc/command/last_used.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/scene.h"

#include <cstring>
#include <string>
#include <vector>

namespace {

using ident::PersistentId;
using SC = cd::StatusCode;

cd::PropValue bytes_of(const std::vector<uint8_t> &v)
{
  return cd::PropValue::ofBytes(std::span<const uint8_t>(v.data(), v.size()));
}

cd::PropValue keys_of(const std::vector<PersistentId> &ids)
{
  litestl::util::Vector<cd::PropValue> items;
  for (const PersistentId &id : ids) {
    items.append(cd::PropValue::ofString(dcc::id_key(id)));
  }
  return cd::PropValue::ofList(std::move(items));
}

cd::PropValue ids_of(const std::vector<PersistentId> &ids)
{
  std::vector<uint8_t> b(ids.size() * 16);
  for (size_t i = 0; i < ids.size(); i++) {
    dcc::views_detail::put_id(b.data() + 16 * i, ids[i]);
  }
  return bytes_of(b);
}

bool has(const cd::Status &s, cd::StatusCode code, const std::string &text)
{
  const bool ok = s.code() == code && std::string(s.message()).find(text) != std::string::npos;
  if (!ok) {
    fprintf(stderr, "  -> wanted %d with \"%s\", got %d: %s\n", int(code), text.c_str(), int(s.code()), s.message());
  }
  return ok;
}

/* One run's inputs: block a, then the named values. */
struct In {
  std::vector<std::pair<const char *, cd::PropValue>> v;
  In &set(const char *name, cd::PropValue value)
  {
    v.emplace_back(name, std::move(value));
    return *this;
  }
  In &str(const char *name, const char *s)
  {
    return set(name, cd::PropValue::ofString(s));
  }
};

struct Cols {
  Rig r;
  const cd::CommandDef *list = nullptr, *add = nullptr, *set = nullptr, *read = nullptr;

  Cols()
  {
    const cd::CommandRegistry &reg = r.rt.ext<cd::CommandRegistry>();
    list = reg.find(dcc::kComplexListColumnsCommand);
    add = reg.find(dcc::kComplexAddColumnCommand);
    set = reg.find(dcc::kComplexSetColumnCommand);
    read = reg.find(dcc::kComplexReadColumnCommand);
    UT_CHECK(list && add && set && read);
  }
  const Complex<C> &k()
  {
    return r.data(r.a).complex();
  }
  cd::Result<cd::PropertyBag> run(const cd::CommandDef *def, const In &in, cd::BlockHandle h = {})
  {
    cd::PropertyBag bag = def->newInputs();
    UT_CHECK(bag.set("block", block_ptr(r.lib, h ? h : r.a)).ok());
    for (const auto &[name, value] : in.v) {
      UT_CHECK(bag.set(name, value).ok());
    }
    return r.ex.run(r.ctx, *def, std::move(bag));
  }
  std::vector<PersistentId> face_ids()
  {
    std::vector<PersistentId> out;
    k().faces.for_each_live([&](uint32_t f) { out.push_back(k().face_id(FaceRef(f))); });
    return out;
  }
  std::vector<uint32_t> face_rows()
  {
    std::vector<uint32_t> out;
    k().faces.for_each_live([&](uint32_t f) { out.push_back(f); });
    return out;
  }
  /* the bytes of row @p row of the face column @p name, straight from the complex */
  std::vector<uint8_t> face_value(const char *name, uint32_t row)
  {
    const litestl::attr::ColumnBase *c = k().faces.group().find_any(name);
    std::vector<uint8_t> out(c ? c->elem_size() : 0);
    if (c) {
      c->get_bytes(row, out.data());
    }
    return out;
  }
  /* refused, with neither the complex nor the history changed */
  void refused(const cd::CommandDef *def, const In &in, SC code, const std::string &text, cd::BlockHandle h = {})
  {
    const PersistentId before = content_hash(k());
    const int size = r.history.size(), cursor = r.history.cursor();
    UT_CHECK(has(run(def, in, h).status(), code, text));
    UT_CHECK(content_hash(k()) == before && r.history.size() == size && r.history.cursor() == cursor);
  }
};

/* A value of @p size bytes for element @p i: 0 or 1 for bool, else a pattern. */
std::vector<uint8_t> value_for(const std::string &type, uint32_t size, uint32_t i)
{
  std::vector<uint8_t> v(size);
  for (uint32_t j = 0; j < size; j++) {
    v[j] = type == "bool" ? uint8_t((i + 1) % 2) : uint8_t(17 * i + 3 * j + 1);
  }
  return v;
}

/* ---- each type: added, written by keys and by ids, read back; undo and redo ---- */
void test_each_type()
{
  for (const std::string_view tv : dcc::kAddableTypes) {
    Cols c;
    const std::string type(tv), name = "c_" + type;
    const litestl::attr::ColumnType *t = litestl::attr::ColumnTypeRegistry::global().find(type);
    UT_CHECK(t != nullptr);
    if (!t) {
      continue;
    }
    const uint32_t size = t->value_size;
    const std::vector<uint8_t> def = value_for(type, size, 7);
    const uint64_t v0 = c.k().version();
    const int steps0 = c.r.history.size();
    UT_CHECK(c.run(c.add, In().str("domain", "faces").str("name", name.c_str()).str("type", type.c_str()).set(
                              "default", bytes_of(def)))
                 .ok());
    UT_CHECK(c.r.history.size() == steps0 + 1);
    const std::vector<uint32_t> rows = c.face_rows();
    const std::vector<PersistentId> ids = c.face_ids();
    for (const uint32_t f : rows) {
      UT_CHECK(c.face_value(name.c_str(), f) == def);
    }
    const uint64_t v1 = c.k().version();
    UT_CHECK(v1 != v0);

    /* the first two faces by keys, the next two by ids */
    std::vector<uint8_t> a, b;
    for (uint32_t i = 0; i < 2; i++) {
      const std::vector<uint8_t> x = value_for(type, size, i), y = value_for(type, size, i + 2);
      a.insert(a.end(), x.begin(), x.end());
      b.insert(b.end(), y.begin(), y.end());
    }
    cd::Result<cd::PropertyBag> out = c.run(c.set, In().str("domain", "faces")
                                                       .str("name", name.c_str())
                                                       .set("keys", keys_of({ids[0], ids[1]}))
                                                       .set("values", bytes_of(a)));
    UT_CHECK(out.ok());
    if (!out.ok()) {
      fprintf(stderr, "  %s: %s\n", type.c_str(), out.status().message());
      continue;
    }
    UT_CHECK(uint64_t(out->get("version")->asInt()) == c.k().version() && c.k().version() != v1);
    UT_CHECK(c.run(c.set, In().str("domain", "faces")
                              .str("name", name.c_str())
                              .set("ids", ids_of({ids[2], ids[3]}))
                              .set("values", bytes_of(b)))
                 .ok());
    for (uint32_t i = 0; i < rows.size(); i++) {
      UT_CHECK(c.face_value(name.c_str(), rows[i]) == (i < 4 ? value_for(type, size, i) : def));
    }

    /* read back: whole, in row order, and by keys, in input order */
    cd::Result<cd::PropertyBag> whole = c.run(c.read, In().str("domain", "faces").str("name", name.c_str()));
    UT_CHECK(whole.ok());
    if (whole.ok()) {
      const std::span<const uint8_t> w = whole->get("values")->asBytes();
      const litestl::attr::ColumnBase *col = c.k().faces.group().find_any(name);
      UT_CHECK(w.size() == size_t(col->size()) * size);
      for (const uint32_t f : rows) {
        UT_CHECK(std::memcmp(w.data() + size_t(f) * size, c.face_value(name.c_str(), f).data(), size) == 0);
      }
      UT_CHECK(std::string(whole->get("type")->asString().c_str()) == type);
      UT_CHECK(uint64_t(whole->get("version")->asInt()) == c.k().version());
    }
    cd::Result<cd::PropertyBag> some =
        c.run(c.read, In().str("domain", "faces").str("name", name.c_str()).set("keys", keys_of({ids[3], ids[0]})));
    UT_CHECK(some.ok());
    if (some.ok()) {
      std::vector<uint8_t> want = value_for(type, size, 3), first = value_for(type, size, 0);
      want.insert(want.end(), first.begin(), first.end());
      const std::span<const uint8_t> s = some->get("values")->asBytes();
      UT_CHECK(std::vector<uint8_t>(s.begin(), s.end()) == want);
    }

    /* three steps: the add, then each write; undo the writes, then the add */
    UT_CHECK(c.r.history.size() == steps0 + 3);
    UT_CHECK(c.r.undo().ok() && c.r.undo().ok());
    for (const uint32_t f : rows) {
      UT_CHECK(c.face_value(name.c_str(), f) == def);
    }
    /* an ordinary undo takes a new version; a barrier's gives back the one before it */
    UT_CHECK(c.r.undo().ok());
    UT_CHECK(c.k().faces.group().find_any(name) == nullptr && c.k().version() == v0);
    UT_CHECK(c.r.redo().ok() && c.r.redo().ok() && c.r.redo().ok());
    for (uint32_t i = 0; i < rows.size(); i++) {
      UT_CHECK(c.face_value(name.c_str(), rows[i]) == (i < 4 ? value_for(type, size, i) : def));
    }
    c.r.check();
  }
}

/* ---- a column of verts and one of edges, default zero ---- */
void test_verts_and_edges()
{
  Cols c;
  UT_CHECK(c.run(c.add, In().str("domain", "verts").str("name", "mass").str("type", "f64")).ok());
  UT_CHECK(c.run(c.add, In().str("domain", "edges").str("name", "crease").str("type", "bool")).ok());
  PersistentId v = ident::kNoId, e = ident::kNoId;
  uint32_t vr = 0, er = 0;
  c.k().verts.for_each_live([&](uint32_t i) {
    if (v == ident::kNoId) {
      v = c.k().vert_id(VertRef(i)), vr = i;
    }
  });
  c.k().edges.for_each_live([&](uint32_t i) {
    if (e == ident::kNoId) {
      e = c.k().edge_id(EdgeRef(i)), er = i;
    }
  });
  const double m = 2.5;
  std::vector<uint8_t> mb(8);
  std::memcpy(mb.data(), &m, 8);
  UT_CHECK(c.run(c.set, In().str("domain", "verts").str("name", "mass").set("ids", ids_of({v})).set("values", bytes_of(mb)))
               .ok());
  UT_CHECK(c.run(c.set, In().str("domain", "edges").str("name", "crease").set("keys", keys_of({e})).set(
                            "values", bytes_of({1})))
               .ok());
  double got = 0;
  c.k().verts.group().find_any("mass")->get_bytes(vr, reinterpret_cast<uint8_t *>(&got));
  UT_CHECK(got == 2.5);
  uint8_t crease = 0;
  c.k().edges.group().find_any("crease")->get_bytes(er, &crease);
  UT_CHECK(crease == 1);
  c.r.check();
}

/* ---- a second add of one name and type: AlreadyExists, the history as it was ---- */
void test_already_exists()
{
  Cols c;
  const In add = In().str("domain", "faces").str("name", "heat").str("type", "f32");
  UT_CHECK(c.run(c.add, add).ok());
  const std::vector<PersistentId> ids = c.face_ids();
  const float h = 3.0f;
  std::vector<uint8_t> hb(4);
  std::memcpy(hb.data(), &h, 4);
  UT_CHECK(c.run(c.set, In().str("domain", "faces").str("name", "heat").set("ids", ids_of({ids[0]})).set(
                            "values", bytes_of(hb)))
               .ok());
  UT_CHECK(c.r.undo().ok()); /* something to redo */
  c.refused(c.add, add, SC::AlreadyExists, "faces have a column heat already");
  UT_CHECK(c.r.redo().ok());
  UT_CHECK(c.face_value("heat", c.face_rows()[0]) == hb);
  /* the rig's weight is there already too, as f32 */
  c.refused(c.add, In().str("domain", "faces").str("name", "weight").str("type", "f32"), SC::AlreadyExists,
            "already");
  c.refused(c.add, In().str("domain", "faces").str("name", "weight").str("type", "f64"), SC::InvalidArgument,
            "faces have a column weight already, of type f32, not f64");
  c.r.check();
}

/* ---- each refusal, nothing changed ---- */
void test_refusals()
{
  Cols c;
  const std::vector<PersistentId> ids = c.face_ids();
  /* addColumn */
  c.refused(c.add, In().str("domain", "coedges").str("name", "x").str("type", "f32"), SC::InvalidArgument,
            "coedges columns are read only");
  c.refused(c.add, In().str("domain", "nope").str("name", "x").str("type", "f32"), SC::InvalidArgument,
            "no domain \"nope\": one of verts, edges, faces");
  c.refused(c.add, In().str("domain", "faces").str("name", "").str("type", "f32"), SC::InvalidArgument,
            "a column needs a name");
  c.refused(c.add, In().str("domain", "faces").str("name", ".f.mine").str("type", "f32"), SC::InvalidArgument,
            "topology's");
  c.refused(c.add, In().str("domain", "edges").str("name", "uv.Mine.seam").str("type", "bool"), SC::InvalidArgument,
            "UV layouts'");
  c.refused(c.add, In().str("domain", "faces").str("name", "x").str("type", "f16"), SC::InvalidArgument,
            "no type \"f16\": one of f32");
  c.refused(c.add, In().str("domain", "verts").str("name", "pos").str("type", "f64x3"), SC::InvalidArgument,
            "pos is a builtin column of verts");
  c.refused(c.add, In().str("domain", "faces").str("name", "x").str("type", "f32").set("default", bytes_of({1, 2})),
            SC::InvalidArgument, "default has 2 bytes, not the 4 of one f32");
  c.refused(c.add, In().str("domain", "faces").str("name", "x").str("type", "bool").set("default", bytes_of({2})),
            SC::InvalidArgument, "default[0] is 2: a bool is 0 or 1");

  /* setColumn */
  UT_CHECK(c.run(c.add, In().str("domain", "faces").str("name", "flag").str("type", "bool")).ok());
  const In weight = In().str("domain", "faces").str("name", "weight");
  c.refused(c.set, In(weight).set("ids", ids_of({ids[0], ids[1]})).set("values", bytes_of({0, 0, 0, 0})),
            SC::InvalidArgument, "values has 4 bytes, not 4 for each of 2 elements");
  c.refused(c.set, In().str("domain", "faces").str("name", "nope").set("ids", ids_of({ids[0]})).set(
                       "values", bytes_of({0, 0, 0, 0})),
            SC::NotFound, "faces have no column \"nope\"");
  c.refused(c.set, In().str("domain", "verts").str("name", "pos").set("ids", ids_of({})).set("values", bytes_of({})),
            SC::InvalidArgument, "the column pos of verts can't be written: it is builtin: move vertices with setPositions");
  c.refused(c.set, In().str("domain", "faces").str("name", "flag").set("ids", ids_of({ids[0], ids[1]})).set(
                       "values", bytes_of({1, 3})),
            SC::InvalidArgument, "values[1] is 3: a bool is 0 or 1");
  c.refused(c.set, In(weight).set("ids", ids_of({})).set("values", bytes_of({})), SC::InvalidArgument,
            "no elements given");
  c.refused(c.set, In(weight).set("values", bytes_of({})), SC::InvalidArgument, "no keys or ids given");
  c.refused(c.set, In(weight).set("ids", ids_of({ids[0], ids[0]})).set("values", bytes_of(std::vector<uint8_t>(8))),
            SC::InvalidArgument, "is given twice");
  c.refused(c.set, In(weight).set("ids", ids_of({ids[0]})).set("values", bytes_of({0, 0, 0, 0})).set(
                       "expectVersion", cd::PropValue::ofInt(int64_t(c.k().version() + 1))),
            SC::FailedPrecondition, "the complex moved on");
  c.refused(c.set, In().str("domain", "loops").str("name", "x").set("values", bytes_of({})), SC::InvalidArgument,
            "loops columns are read only");

  /* readColumn */
  c.refused(c.read, In().str("domain", "coedges").str("name", ".c.next").set("ids", ids_of({ids[0]})),
            SC::InvalidArgument, "coedges have no keys: read the column whole");
  c.refused(c.read, In().str("domain", "edges").str("name", ".e.curve"), SC::InvalidArgument,
            "holds geometry references");
  c.refused(c.read, In().str("domain", "faces").str("name", "nope"), SC::NotFound, "faces have no column");
  c.refused(c.read, In().str("domain", "faces").str("name", "weight").set(
                        "expectVersion", cd::PropValue::ofInt(int64_t(c.k().version() + 1))),
            SC::FailedPrecondition, "the complex moved on");

  /* a block that isn't a complex */
  UT_CHECK(cd::registerSceneCommands(c.r.rt).ok());
  const cd::Result<cd::BlockHandle> scene = cd::newScene(c.r.lib, "Scene");
  UT_CHECK(scene.ok());
  const In faces_weight = In().str("domain", "faces").str("name", "weight");
  c.refused(c.list, In(), SC::TypeMismatch, "the target isn't a complex block", *scene);
  c.refused(c.read, faces_weight, SC::TypeMismatch, "the target isn't a complex block", *scene);
  c.refused(c.add, In(faces_weight).str("type", "f32"), SC::TypeMismatch, "the target isn't a complex block", *scene);

  /* the output's cap */
  const litestl::attr::ColumnBase &w = *c.k().faces.group().find_any("weight");
  UT_CHECK(has(dcc::columns_detail::column_bytes("ut", w, nullptr, 8).status(), SC::OutOfRange,
               "are more than the 8 bytes an output holds"));
  c.r.check();
}

/* ---- listColumns, and UV layouts' columns read whole ---- */
void test_list_and_uvs()
{
  Cols c;
  const cd::CommandDef *unwrap = c.r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexUnwrapCommand);
  for (const char *layout : {"UVMap", "UVMap.001"}) {
    cd::PropertyBag in = unwrap->newInputs();
    UT_CHECK(in.set("block", block_ptr(c.r.lib, c.r.a)).ok());
    UT_CHECK(in.set("layout", cd::PropValue::ofString(layout)).ok());
    const cd::Result<cd::PropertyBag> out = c.r.ex.run(c.r.ctx, *unwrap, std::move(in));
    UT_CHECK(out.ok());
  }
  cd::Result<cd::PropertyBag> out = c.run(c.list, In());
  UT_CHECK(out.ok());
  if (!out.ok()) {
    return;
  }
  struct Row {
    std::string domain, name, type, layout, role;
    int64_t size;
    bool writable;
  };
  std::vector<Row> rows;
  const cd::PropValue &d = *out->get("domains");
  for (size_t i = 0; i < d.listSize(); i++) {
    rows.emplace_back();
  }
  const auto strings = [&](const char *name, std::string Row::*f) {
    out->get(name)->listEach([&](size_t i, const cd::PropValue &v) {
      rows[i].*f = v.asString().c_str();
      return true;
    });
  };
  strings("domains", &Row::domain);
  strings("names", &Row::name);
  strings("types", &Row::type);
  strings("layouts", &Row::layout);
  strings("roles", &Row::role);
  out->get("sizes")->listEach([&](size_t i, const cd::PropValue &v) {
    rows[i].size = v.asInt();
    return true;
  });
  out->get("writable")->listEach([&](size_t i, const cd::PropValue &v) {
    rows[i].writable = v.asBool();
    return true;
  });
  const auto find = [&](const char *domain, const char *name) -> const Row * {
    for (const Row &r : rows) {
      if (r.domain == domain && r.name == name) {
        return &r;
      }
    }
    fprintf(stderr, "  -> no %s column %s listed\n", domain, name);
    return nullptr;
  };
  const Row *w = find("faces", "weight");
  UT_CHECK(w && w->type == "f32" && w->size == 4 && w->writable && w->layout.empty());
  const Row *pos = find("verts", "pos");
  UT_CHECK(pos && pos->type == "f64x3" && pos->size == 24 && !pos->writable);
  const Row *coord = find("coedges", "uv.UVMap.coord");
  UT_CHECK(coord && coord->type == "f32x2" && !coord->writable && coord->layout == "UVMap" && coord->role == "coord");
  const Row *coord1 = find("coedges", "uv.UVMap%2E001.coord");
  UT_CHECK(coord1 && coord1->layout == "UVMap.001" && coord1->role == "coord");
  const Row *seam = find("edges", "uv.UVMap.seam");
  UT_CHECK(seam && seam->type == "bool" && !seam->writable && seam->layout == "UVMap" && seam->role == "seam");
  UT_CHECK(find("edges", ".e.curve") && !find("edges", ".e.curve")->writable);

  /* a UV layout's columns are read only */
  const std::vector<PersistentId> ids = c.face_ids();
  PersistentId e = ident::kNoId;
  c.k().edges.for_each_live([&](uint32_t i) { e = c.k().edge_id(EdgeRef(i)); });
  c.refused(c.set, In().str("domain", "edges").str("name", "uv.UVMap.seam").set("ids", ids_of({e})).set(
                       "values", bytes_of({1})),
            SC::InvalidArgument, "can't be written: it is a UV layout's, read only");

  /* a coedge column, whole, as the complex holds it */
  cd::Result<cd::PropertyBag> uvs = c.run(c.read, In().str("domain", "coedges").str("name", "uv.UVMap.coord"));
  UT_CHECK(uvs.ok());
  if (uvs.ok()) {
    const litestl::attr::ColumnBase &col = *c.k().coedges.group().find_any("uv.UVMap.coord");
    const std::span<const uint8_t> v = uvs->get("values")->asBytes();
    UT_CHECK(v.size() == size_t(col.size()) * 8);
    bool same = v.size() == size_t(col.size()) * 8, any_set = false;
    for (uint32_t i = 0; same && i < col.size(); i++) {
      uint8_t b[8];
      col.get_bytes(i, b);
      same = std::memcmp(b, v.data() + 8 * i, 8) == 0;
    }
    c.k().coedges.for_each_live([&](uint32_t i) {
      float uv[2];
      std::memcpy(uv, v.data() + 8 * size_t(i), 8);
      any_set = any_set || uv[0] == uv[0];
    });
    UT_CHECK(same && any_set);
    UT_CHECK(std::string(uvs->get("type")->asString().c_str()) == "f32x2");
  }
  c.r.check();
}

/* ---- no input is kept for the next run ---- */
void test_not_remembered()
{
  Cols c;
  const std::vector<PersistentId> ids = c.face_ids();
  UT_CHECK(c.run(c.add, In().str("domain", "faces").str("name", "heat").str("type", "f32").set(
                            "default", bytes_of({0, 0, 0, 0})))
               .ok());
  UT_CHECK(c.run(c.set, In().str("domain", "faces")
                            .str("name", "heat")
                            .set("keys", keys_of({ids[0]}))
                            .set("values", bytes_of({0, 0, 128, 63}))
                            .set("expectVersion", cd::PropValue::ofInt(int64_t(c.k().version()))))
               .ok());
  UT_CHECK(c.run(c.read, In().str("domain", "faces").str("name", "heat").set("ids", ids_of({ids[0]}))).ok());
  UT_CHECK(c.run(c.list, In()).ok());
  const cd::LastUsedStore &lu = c.r.rt.ext<cd::LastUsedStore>();
  for (const cd::CommandDef *def : {c.list, c.add, c.set, c.read}) {
    for (int i = 0; i < def->inputCount(); i++) {
      UT_CHECK(lu.get(*def, std::string_view(def->inputDef(i).apiName().c_str())) == nullptr);
    }
  }
}

/* ---- values that are there already are no step; one bit that differs is ---- */
void test_nothing_to_do()
{
  Cols c;
  UT_CHECK(c.run(c.add, In().str("domain", "faces").str("name", "heat").str("type", "f32")).ok());
  const std::vector<PersistentId> ids = c.face_ids();
  const std::vector<uint32_t> rows = c.face_rows();
  const auto set = [&](const std::vector<PersistentId> &on, const std::vector<uint8_t> &values) {
    return c.run(c.set, In().str("domain", "faces")
                            .str("name", "heat")
                            .set("ids", ids_of(on))
                            .set("values", bytes_of(values)));
  };
  const auto again = [&](const std::vector<PersistentId> &on, const std::vector<uint8_t> &values) {
    const uint64_t version = c.k().version();
    const cd::Result<cd::PropertyBag> out = set(on, values);
    UT_CHECK(out.ok() && uint64_t(out->get("version")->asInt()) == version && c.k().version() == version);
  };
  /* 1.0 and a NaN, which is the same as itself here; the third face keeps its 0 */
  const std::vector<uint8_t> one{0, 0, 128, 63}, nan{1, 0, 192, 127}, zero{0, 0, 0, 0}, minus_zero{0, 0, 0, 128};
  const auto joined = [](std::vector<uint8_t> a, const std::vector<uint8_t> &b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
  };
  check_nothing_to_do(
      c.r, [&] { UT_CHECK(set({ids[0], ids[1]}, joined(one, nan)).ok()); },
      [&] {
        again({ids[0], ids[1]}, joined(one, nan));
        again({ids[2]}, zero);
        again({ids[1], ids[2]}, joined(nan, zero)); /* in another order, and not all */
      });

  /* only the last of two differs, by the sign of 0 or by a bit of the NaN */
  std::vector<uint8_t> nan2 = nan;
  nan2[0] = 2;
  struct Change {
    uint32_t last;
    std::vector<uint8_t> from, to;
  };
  for (const Change &x : {Change{2, zero, minus_zero}, Change{1, nan, nan2}}) {
    const int size = c.r.history.size();
    const uint64_t version = c.k().version();
    UT_CHECK(c.face_value("heat", rows[x.last]) == x.from);
    UT_CHECK(set({ids[0], ids[x.last]}, joined(one, x.to)).ok());
    UT_CHECK(c.r.history.size() == size + 1 && c.k().version() != version);
    UT_CHECK(c.face_value("heat", rows[x.last]) == x.to);
    UT_CHECK(c.r.undo().ok() && c.face_value("heat", rows[x.last]) == x.from);
    UT_CHECK(c.r.redo().ok() && c.face_value("heat", rows[x.last]) == x.to);
  }
}

} // namespace

int main()
{
  test_each_type();
  test_verts_and_edges();
  test_already_exists();
  test_refusals();
  test_list_and_uvs();
  test_not_remembered();
  test_nothing_to_do();
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
