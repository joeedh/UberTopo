/* The case registry (registry.h): the group tables in catalogue order,
 * enumeration, labels and the mesh hash. */

#include "registry.h"

#include <cstdio>
#include <cstring>

namespace ubertopo::test::uvcases {

namespace util = litestl::util;

const char *group_name(Group g)
{
  switch (g) {
    case Group::G: return "G";
    case Group::N: return "N";
    case Group::T: return "T";
    case Group::F: return "F";
    case Group::S: return "S";
    case Group::D: return "D";
    case Group::P: return "P";
    case Group::C: return "C";
    case Group::K: return "K";
    case Group::Z: return "Z";
  }
  return "?";
}

const char *coord_name(Coord c)
{
  switch (c) {
    case Coord::Double: return "double";
    case Coord::Float: return "float";
    case Coord::Lattice: return "Lattice";
  }
  return "?";
}

const char *status_name(Status s)
{
  switch (s) {
    case Status::Built: return "Built";
    case Status::Partial: return "Partial";
    case Status::Deferred: return "Deferred";
  }
  return "?";
}

namespace {

struct Table {
  util::Vector<CaseDef, 1> all;
  Table()
  {
    for (auto group : {cases_g, cases_n, cases_t, cases_f, cases_s, cases_d, cases_p, cases_c, cases_k, cases_z}) {
      for (const CaseDef &d : group()) {
        all.append(d);
      }
    }
  }
};

const Table &table()
{
  static const Table t;
  return t;
}

} // namespace

std::span<const CaseDef> all_cases()
{
  const Table &t = table();
  return {t.all.data(), t.all.size()};
}

const CaseDef *find_case(std::string_view id)
{
  for (const CaseDef &d : all_cases()) {
    if (id == std::string_view(d.id)) {
      return &d;
    }
  }
  return nullptr;
}

util::Vector<CaseRun> enumerate(Sweep sweep)
{
  util::Vector<CaseRun> out;
  for (const CaseDef &d : all_cases()) {
    if (d.status == Status::Deferred || !d.gen) {
      continue;
    }
    for (uint32_t p = 0; p < uint32_t(d.sweep.size()); p++) {
      const bool heavy = d.sweep[p].heavy;
      if ((sweep == Sweep::Default && heavy) || (sweep == Sweep::Heavy && !heavy)) {
        continue;
      }
      if (d.seeded) {
        for (const uint64_t s : kSeeds) {
          out.append({&d, p, s});
        }
      }
      else {
        out.append({&d, p, 0});
      }
    }
  }
  return out;
}

bool generate(const CaseRun &run, CaseOut &out)
{
  out = CaseOut();
  const CaseDef &d = *run.def;
  if (d.status == Status::Deferred || !d.gen || run.point >= d.sweep.size()) {
    return false;
  }
  out.coords = d.coords;
  out.blender = d.blender;
  out.blender_note = d.blender_note;
  d.gen(d.sweep[run.point], run.seed, out);
  return true;
}

util::string label(const CaseRun &run)
{
  const CaseDef &d = *run.def;
  util::string s;
  s += d.id;
  char buf[64];
  const Point &p = d.sweep[run.point];
  for (uint32_t i = 0; i < d.param_count(); i++) {
    snprintf(buf, sizeof(buf), " %s=%g", d.params[i], p.v[i]);
    s += buf;
  }
  if (d.seeded) {
    snprintf(buf, sizeof(buf), " seed=%llu", (unsigned long long)run.seed);
    s += buf;
  }
  return s;
}

namespace {

void put32(util::Vector<uint8_t> &o, uint32_t v)
{
  for (int i = 0; i < 4; i++) {
    o.append(uint8_t(v >> (8 * i)));
  }
}
void put64(util::Vector<uint8_t> &o, uint64_t v)
{
  for (int i = 0; i < 8; i++) {
    o.append(uint8_t(v >> (8 * i)));
  }
}
void putd(util::Vector<uint8_t> &o, double v)
{
  uint64_t b;
  memcpy(&b, &v, 8);
  put64(o, b);
}
void putf(util::Vector<uint8_t> &o, float v)
{
  uint32_t b;
  memcpy(&b, &v, 4);
  put32(o, b);
}

} // namespace

void mesh_bytes(const UvTestMesh &m, util::Vector<uint8_t> &o)
{
  o.clear();
  put32(o, uint32_t(m.positions.size()));
  for (const auto &p : m.positions) {
    putd(o, p[0]);
    putd(o, p[1]);
    putd(o, p[2]);
  }
  put32(o, uint32_t(m.corner_vert.size()));
  for (const uint32_t v : m.corner_vert) {
    put32(o, v);
  }
  put32(o, uint32_t(m.loop_start.size()));
  for (const uint32_t v : m.loop_start) {
    put32(o, v);
  }
  put32(o, uint32_t(m.polygons.size()));
  for (const UvTestPolygon &p : m.polygons) {
    put32(o, p.first_loop);
    put32(o, p.loop_count);
    put32(o, p.material[0]);
    put32(o, p.material[1]);
    o.append(p.flags);
  }
  put32(o, uint32_t(m.layouts.size()));
  for (const UvTestLayout &l : m.layouts) {
    put32(o, uint32_t(l.name.size()));
    for (int i = 0; i < int(l.name.size()); i++) {
      o.append(uint8_t(l.name[i]));
    }
    put32(o, uint32_t(l.uv.size()));
    for (const auto &uv : l.uv) {
      putf(o, uv[0]);
      putf(o, uv[1]);
    }
    put32(o, uint32_t(l.pin.size()));
    for (const uint8_t b : l.pin) {
      o.append(b);
    }
    put32(o, uint32_t(l.seams.size()));
    for (const auto &s : l.seams) {
      put32(o, s[0]);
      put32(o, s[1]);
    }
  }
}

uint64_t mesh_hash(const UvTestMesh &m)
{
  util::Vector<uint8_t> bytes;
  mesh_bytes(m, bytes);
  uint64_t h = 0xcbf29ce484222325ull;
  for (const uint8_t b : bytes) {
    h = (h ^ b) * 0x100000001b3ull;
  }
  return h;
}

} // namespace ubertopo::test::uvcases
