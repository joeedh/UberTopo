#pragma once

/* What the tests of the spike's geometry share: the op table, and looking at a body. */

#include "spike_ops.h"

#include "../proc_bench.h"

#include "ubertopo/topo/io.h"
#include "ubertopo/topo/validate.h"

namespace ubertopo::test {

using proc_spike::Body;
using proc_spike::Points;
using Complex = topo::Complex<double>;

struct SpikeTable {
  OpTable table;
  proc_spike::SpikeTypes types;
};
inline const SpikeTable &spike_table()
{
  static const SpikeTable table = [] {
    SpikeTable t;
    string why;
    if (!add_number_ops(t.table, why) || !proc_spike::add_spike_ops(t.table, t.types, why)) {
      fprintf(stderr, "%s\n", why.c_str());
      UT_CHECK(false);
    }
    return t;
  }();
  return table;
}

struct SpikeBench : Bench {
  SpikeBench()
  {
    table = &spike_table().table;
  }
  explicit SpikeBench(const std::string &text) : SpikeBench()
  {
    use(text);
  }
  const Complex &body(int i) const
  {
    return static_cast<const Body &>(*r.outputs[i].object()).k;
  }
  const Vector<proc_spike::PathPoint> &points(int i) const
  {
    return static_cast<const Points &>(*r.outputs[i].object()).items;
  }
};

/** Whether @p k has these numbers of elements, regions that are built, no id twice (vertices, edges,
 * loops, faces and regions together), and passes Global validation. */
inline bool good_body(const Complex &k, uint32_t verts, uint32_t edges, uint32_t faces, uint32_t regions)
{
  const uint32_t counts[] = {k.verts.live_count(), k.edges.live_count(), k.faces.live_count(), k.regions.live_count()};
  if (counts[0] != verts || counts[1] != edges || counts[2] != faces || counts[3] != regions || k.regions_dirty) {
    fprintf(stderr, "%u vertices, %u edges, %u faces, %u regions%s\n", counts[0], counts[1], counts[2], counts[3],
            k.regions_dirty ? ", which are old" : "");
    return false;
  }
  std::set<PersistentId> ids = {PersistentId()};
  size_t expected = 1;
  auto add = [&](const auto &domain, const auto &column) {
    domain.for_each_live([&](uint32_t i) { ids.insert(column[i]), expected++; });
  };
  add(k.verts, k.verts.get<".id">());
  add(k.edges, k.edges.get<".id">());
  add(k.loops, k.loops.get<".id">());
  add(k.faces, k.faces.get<".id">());
  add(k.regions, k.regions.get<".id">());
  if (ids.size() != expected) {
    fprintf(stderr, "%d ids for %d elements\n", int(ids.size()), int(expected));
    return false;
  }
  const topo::ValidationReport report = topo::validate(k, topo::ValidateLevel::Global);
  if (!report.ok()) {
    fprintf(stderr, "not valid: %s\n", report.issues.size() ? topo::validate_code_name(report.issues[0].code) : "?");
  }
  return report.ok();
}

/** By id, the position of each vertex. */
inline std::map<PersistentId, litestl::math::double3> positions(const Complex &k)
{
  std::map<PersistentId, litestl::math::double3> out;
  k.verts.for_each_live([&](uint32_t i) { out[k.vert_id(topo::VertRef(i))] = k.pos(topo::VertRef(i)); });
  return out;
}

inline std::string hex(Hash128 h)
{
  string s;
  append_hash(s, h);
  return s.c_str();
}

} // namespace ubertopo::test
