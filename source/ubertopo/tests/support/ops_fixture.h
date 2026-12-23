#pragma once

/* A complex built from ops' arrays, with a journal and an editor, for the
 * operator tests (forgedcc's script geometry plan, stage 6). No coredcc. */

#include <string_view>

#include "ubertopo/ops/mesh_arrays.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/topo/validate.h"

#include "../ut_test.h"

namespace ops_test {

using namespace ubertopo;

struct Made {
  topo::Complex<double> k;
  topo::Journal<double> j;
  bool ok = false;
  topo::BuildReport report;

  /* @p a built with ids derived from @p seed, then its regions */
  Made(const ops::MeshArrays &a, std::string_view seed, bool projectable = false)
  {
    const ident::PersistentId root = ident::derive(ident::tag::TestOnly, seed);
    litestl::util::Vector<ident::PersistentId> vs, fs;
    ops::derive_ids(root, "v", a.vertex_count(), vs);
    ops::derive_ids(root, "f", a.face_count(), fs);
    topo::BuildPolicy policy;
    policy.allow_projectable_faces = projectable;
    topo::RegionReport rr;
    ok = ops::build_from_arrays<double>(a, {vs.data(), vs.size()}, {fs.data(), fs.size()}, policy, k, report) &&
         topo::build_regions(k, rr);
  }
  /* valid at the Global level, with its regions built again if an edit left them dirty */
  bool valid(topo::Editor<double> &ed)
  {
    if (k.regions_dirty && ed.rebuild_regions() != topo::EditCode::Ok) {
      fprintf(stderr, "  -> rebuild_regions: %s\n", topo::edit_code_name(ed.report().code));
      return false;
    }
    const topo::ValidationReport r = topo::validate(k, topo::ValidateLevel::Global);
    if (!r.ok()) {
      fprintf(stderr, "  -> invalid: %s\n", r.issues.size() ? topo::validate_code_name(r.issues[0].code) : "?");
    }
    return r.ok();
  }
  topo::FaceRef face(ident::PersistentId id)
  {
    topo::FaceRef out;
    k.faces.for_each_live([&](uint32_t f) {
      if (k.face_id(topo::FaceRef(f)) == id) {
        out = topo::FaceRef(f);
      }
    });
    return out;
  }
  /* the live face whose corners all have coordinate @p axis equal to @p at */
  topo::FaceRef face_on(int axis, double at)
  {
    topo::FaceRef out;
    k.faces.for_each_live([&](uint32_t f) {
      bool all = true;
      k.for_each_loop(topo::FaceRef(f), [&](topo::LoopRef l) {
        k.for_each_coedge(l, [&](topo::CoedgeRef c) { all = all && k.pos(k.start_vert(c))[axis] == at; });
      });
      if (all) {
        out = topo::FaceRef(f);
      }
    });
    return out;
  }
  uint32_t live(topo::Grp g)
  {
    uint32_t n = 0;
    const auto count = [&](uint32_t) { n++; };
    switch (g) {
      case topo::Grp::Verts:
        k.verts.for_each_live(count);
        break;
      case topo::Grp::Edges:
        k.edges.for_each_live(count);
        break;
      default:
        k.faces.for_each_live(count);
        break;
    }
    return n;
  }
};

} // namespace ops_test
