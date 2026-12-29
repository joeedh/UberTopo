#pragma once

/* A line of poles with cross-arms, insulators and the ends of their wires: the proof graph of plan 4
 * (docs/plans/2026-12-24-placement-record/proof.md), whose texts are data/proc/placement.*. The table of ops and what
 * the graph has to give, for the test that makes it in coredcc and for the one that runs its texts without. */

#include "proc/placement_ops.h"
#include "proc_data.h"
#include "proc_placements.h"

#include "ubertopo/proc/nodes/columns/number_ops.h"

#include <array>

namespace ubertopo::test {

/** The ops of proof.md: those of proc/ and the tests' bodies and stations. All are exact. */
inline OpTable make_proof_table()
{
  OpTable t;
  string why;
  proc_spike::SpikeTypes types;
  const bool good = add_number_ops(t, why) && add_compare_op(t, why) && add_collection_ops(t, why) &&
                    proc_spike::add_spike_ops(t, types, why) && proc_spike::add_body_placements(t, types.body, why) &&
                    proc_spike::add_test_stations(t, why);
  if (!good) {
    fprintf(stderr, "%s\n", why.c_str());
    UT_CHECK(false);
  }
  return t;
}
inline const OpTable &proof_table()
{
  static const OpTable table = make_proof_table();
  return table;
}

/** The outputs of the root: the four tables of each line, and one body of the first line. */
enum ProofTable { kPoles, kArms, kInsulators, kPairs, kProofTables };
constexpr int kProofLines = 2, kProofBody = kProofLines * kProofTables, kProofOutputs = kProofBody + 1;
constexpr const char *kProofNames[kProofOutputs] = {"line_poles", "line_arms",       "line_insulators",
                                                    "line_pairs", "site_poles",      "site_arms",
                                                    "site_insulators", "site_pairs", "body"};
/** The nodes that the tests change: the number of the row in proof.md, and 100. */
constexpr int kStationsNode = 101, kSeatNode = 104, kSeatsNode = 109, kTimberNode = 101;

inline const Collection &proof_items(const RunResult &r, int line, int table)
{
  return static_cast<const Collection &>(*r.outputs[line * kProofTables + table].object());
}
inline const topo::Complex<double> &proof_body(const RunResult &r)
{
  return static_cast<const proc_spike::Body &>(*r.outputs[kProofBody].object()).k;
}

/** The text of placement.expected.txt. */
inline std::string placement_hashes(const RunResult &r)
{
  std::string out;
  for (int i = 0; i < int(r.outputs.size()); i++) {
    string hash;
    append_hash(hash, r.outputs[i].content_hash());
    out += std::string(kProofNames[i]) + " " + hash.c_str() + "\n";
  }
  return out;
}

/* ---- What it has to give ---- */

/** The tables of proof.md, "What it has to give", and the directions that follow from its drawing: where the x
 * directions of the pole and of its arm go. All z directions go up. The heights are relative to the pole's. */
struct ProofPole {
  bool mirrored;
  double at[2], x[2], arm[2], arm_x[2], inner[2], outer[2];
};
constexpr int kProofPoles = 4;
constexpr ProofPole kProof[kProofLines][kProofPoles] = {
    {{false, {0, 0}, {1, 0}, {0.0625, 1.5}, {0, 1}, {0.0625, 1}, {0.0625, 2.5}},
     {true, {10, 0}, {1, 0}, {10.0625, -1.5}, {0, -1}, {10.0625, -1}, {10.0625, -2.5}},
     {false, {20, 0}, {0, 1}, {18.5, 0.0625}, {-1, 0}, {19, 0.0625}, {17.5, 0.0625}},
     {false, {20, 10}, {0, 1}, {18.5, 10.0625}, {-1, 0}, {19, 10.0625}, {17.5, 10.0625}}},
    {{true, {0, 50}, {1, 0}, {0.0625, 48.5}, {0, -1}, {0.0625, 49}, {0.0625, 47.5}},
     {false, {10, 50}, {1, 0}, {10.0625, 51.5}, {0, 1}, {10.0625, 51}, {10.0625, 52.5}},
     {true, {20, 50}, {0, -1}, {18.5, 49.9375}, {-1, 0}, {19, 49.9375}, {17.5, 49.9375}},
     {true, {20, 40}, {0, -1}, {18.5, 39.9375}, {-1, 0}, {19, 39.9375}, {17.5, 39.9375}}}};
constexpr double kArmHeight = -0.375, kFootHeight = -0.0625, kWireHeight = 0.4375;

struct ProofHeights {
  double timber = 8, steel = 10;
};

/** Whether a frame stands exactly at this place, with x in this direction and z upwards. */
inline bool stands_at(const Frame &f, const double at[2], double height, const double x[2])
{
  const FrameMatrix m = matrix_of(f);
  const bool good = f.at[0] == at[0] && f.at[1] == at[1] && f.at[2] == height && m.m[0][0] == x[0] &&
                    m.m[1][0] == x[1] && m.m[2][0] == 0 && m.m[0][2] == 0 && m.m[1][2] == 0 && m.m[2][2] == 1;
  if (!good) {
    fprintf(stderr, "  %s\n  wanted: %.17g,%.17g,%.17g x %g,%g,0\n", frame_text(f).c_str(), at[0], at[1], height, x[0],
            x[1]);
  }
  return good;
}

/** The height of a pole, which is the top of its prototype's body. */
inline double pole_height(const Prototype &pole)
{
  proc_spike::BodyArrays body;
  string why;
  UT_CHECK(proc_spike::read_body(static_cast<const proc_spike::Body &>(*pole.content().object()).k, body, why));
  double top = 0;
  for (size_t i = 2; i < body.mesh.positions.size(); i += 3) {
    top = std::max(top, body.mesh.positions[i]);
  }
  return top;
}
/** Those of a line. The graph picks one of two poles for each station. */
inline std::vector<double> pole_heights(const RunResult &r, int line, const ProofHeights &heights)
{
  const Placements poles = placements_of(proof_items(r, line, kPoles), PlacementRows::Instances);
  std::vector<double> out;
  for (int i = 0; i < poles.size(); i++) {
    out.push_back(pole_height(poles.prototype(i)));
    UT_CHECK(out.back() == heights.timber || out.back() == heights.steel);
  }
  return out;
}

/** The places of all instances and wires of one line, and what they are attached to. */
inline void check_proof_line(const RunResult &r, int line, const ProofHeights &heights)
{
  const Collection *items[kProofTables];
  constexpr int kRows[kProofTables] = {4, 4, 8, 6};
  for (int t = 0; t < kProofTables; t++) {
    items[t] = &proof_items(r, line, t);
    UT_CHECK(items[t]->size() == kRows[t]);
    if (items[t]->size() != kRows[t]) {
      return;
    }
  }
  const std::vector<double> h = pole_heights(r, line, heights);
  const Placements poles = placements_of(*items[kPoles], PlacementRows::Instances);
  const Placements arms = placements_of(*items[kArms], PlacementRows::Instances);
  const Placements insulators = placements_of(*items[kInsulators], PlacementRows::Instances);
  const Placements wires = placements_of(*items[kPairs]);
  const Cells *to = items[kPairs]->find("to_frame");
  UT_CHECK(to != nullptr);
  for (int i = 0; i < kProofPoles; i++) {
    const ProofPole &p = kProof[line][i];
    UT_CHECK(stands_at(poles.frame(i), p.at, 0, p.x) && poles.is_mirrored(i) == p.mirrored);
    UT_CHECK(stands_at(arms.frame(i), p.arm, h[i] + kArmHeight, p.arm_x) && arms.is_mirrored(i) == p.mirrored);
    for (int side = 0; side < 2; side++) {
      const double *const at = side == 0 ? p.inner : p.outer;
      const int row = 2 * i + side;
      UT_CHECK(stands_at(insulators.frame(row), at, h[i] + kFootHeight, p.arm_x));
      UT_CHECK(insulators.is_mirrored(row) == p.mirrored);
      /* a wire goes from each pole but the last to the next one */
      UT_CHECK(row >= 6 || stands_at(wires.frame(row), at, h[i] + kWireHeight, p.arm_x));
      UT_CHECK(row < 2 || (to && stands_at(frame_in(*to, row - 2), at, h[i] + kWireHeight, p.arm_x)));
    }
  }

  UT_CHECK(is_text(refs_text(*items[kArms], kAttachedToColumn, *items[kPoles]), "ref 0 1 2 3"));
  UT_CHECK(is_text(refs_text(*items[kInsulators], kAttachedToColumn, *items[kArms]), "ref 0 0 1 1 2 2 3 3"));
  UT_CHECK(is_text(cells_text(*items[kInsulators]->find(kAttachedConnectorColumn)),
                   "string inner outer inner outer inner outer inner outer"));
  /* what a host gets */
  AssemblyList list;
  string why;
  UT_CHECK(read_assembly(tables_of({items[kPoles], items[kArms], items[kInsulators]}), list, why));
  UT_CHECK(list.instances.size() == 16 && list.reports.size() == 0);
  for (int i = 0; i < int(list.instances.size()); i++) {
    UT_CHECK(list.instances[i].parent_at == (i < 4 ? -1 : i < 8 ? i - 4 : 4 + (i - 8) / 2));
  }
}

/** The body has the 16 boxes of the first line, and nothing else. */
inline void check_proof_body(const RunResult &r, const ProofHeights &heights)
{
  std::set<std::array<double, 3>> want, got;
  double volume = 0;
  const auto box = [&](double x, double y, double size_x, double size_y, double from, double to) {
    for (const double dx : {-0.5, 0.5}) {
      for (const double dy : {-0.5, 0.5}) {
        want.insert({x + dx * size_x, y + dy * size_y, from});
        want.insert({x + dx * size_x, y + dy * size_y, to});
      }
    }
    volume += size_x * size_y * (to - from);
  };
  const std::vector<double> h = pole_heights(r, 0, heights);
  for (int i = 0; i < kProofPoles; i++) {
    const ProofPole &p = kProof[0][i];
    const bool along_x = p.arm_x[0] != 0;
    box(p.at[0], p.at[1], 0.25, 0.25, 0, h[i]);
    box(p.arm[0], p.arm[1], along_x ? 2.5 : 0.25, along_x ? 0.25 : 2.5, h[i] - 0.375, h[i] - 0.125);
    for (const double *at : {p.inner, p.outer}) {
      box(at[0], at[1], 0.125, 0.125, h[i] - 0.0625, h[i] + 0.4375);
    }
  }
  proc_spike::BodyArrays body;
  string why;
  UT_CHECK(proc_spike::read_body(proof_body(r), body, why));
  const auto &mesh = body.mesh;
  for (size_t i = 0; i < body.vert_ids.size(); i++) {
    got.insert({mesh.positions[3 * i], mesh.positions[3 * i + 1], mesh.positions[3 * i + 2]});
  }
  UT_CHECK(want.size() == 128 && got == want && body.vert_ids.size() == 128);
  const std::set<PersistentId> faces(body.face_ids.begin(), body.face_ids.end());
  UT_CHECK(faces.size() == 96 && body.face_ids.size() == 96 && mesh.loops.size() == 4 * 96);
  /* six times the volume inside the faces, which have four corners each and point outwards */
  double six = 0;
  for (size_t f = 0; f + 3 < mesh.loops.size(); f += 4) {
    for (const size_t k : {f + 1, f + 2}) {
      const double *a = &mesh.positions[3 * mesh.loops[f]], *b = &mesh.positions[3 * mesh.loops[k]],
                   *c = &mesh.positions[3 * mesh.loops[k + 1]];
      six += a[0] * (b[1] * c[2] - b[2] * c[1]) + a[1] * (b[2] * c[0] - b[0] * c[2]) +
             a[2] * (b[0] * c[1] - b[1] * c[0]);
    }
  }
  UT_CHECK(six == 6 * volume);
}

/** The prototypes that the instances of both lines have. */
inline std::set<const Object *> proof_prototypes(const RunResult &r, std::initializer_list<int> tables)
{
  std::set<const Object *> out;
  for (int line = 0; line < kProofLines; line++) {
    for (const int table : tables) {
      const Cells *cells = proof_items(r, line, table).find(kPrototypeColumn);
      for (const ObjectPtr &p : cells->prototypes()) {
        out.insert(p.get());
      }
    }
  }
  return out;
}

/** How many different poles the first line has, by height. */
inline size_t pole_kinds(const RunResult &r)
{
  std::set<double> heights;
  const Placements poles = placements_of(proof_items(r, 0, kPoles), PlacementRows::Instances);
  for (int i = 0; i < poles.size(); i++) {
    heights.insert(pole_height(poles.prototype(i)));
  }
  return heights.size();
}

/** Everything that proof.md says about the result. */
inline void check_proof(const RunResult &r, const ProofHeights &heights = {})
{
  UT_CHECK(r.outputs.size() == kProofOutputs);
  if (r.outputs.size() != kProofOutputs) {
    return;
  }
  std::set<PersistentId> ids;
  for (int line = 0; line < kProofLines; line++) {
    check_proof_line(r, line, heights);
    for (int t = 0; t < kProofTables; t++) {
      const IdArrayPtr rows = proof_items(r, line, t).ids();
      ids.insert(rows->all().begin(), rows->all().end());
    }
  }
  UT_CHECK(ids.size() == 44);
  check_proof_body(r, heights);
  UT_CHECK(pole_heights(r, 0, heights) == pole_heights(r, 1, heights));
  /* the poles are the same in both lines, and an arm and an insulator are made at each depth */
  UT_CHECK(proof_prototypes(r, {kPoles}).size() == pole_kinds(r));
  UT_CHECK(proof_prototypes(r, {kArms}).size() == 2 && proof_prototypes(r, {kInsulators}).size() == 2);
}
/** That a run which started with an empty cache made the 6 prototypes of proof.md. */
inline void check_made_prototypes(const RunResult &r)
{
  const OpTable &t = proof_table();
  UT_CHECK(r.stats.runs_of[t.find_op("proto.make.body")] == 6 && r.stats.runs_of[t.find_op("body.box")] == 6);
  UT_CHECK(pole_kinds(r) == 2 && proof_prototypes(r, {kPoles, kArms, kInsulators}).size() == 6);
}

/** Whether two lists have the same ids in the same order. */
template <class List> bool same_ids(const List &a, const List &b)
{
  return std::equal(a.begin(), a.end(), b.begin(), b.end());
}

/** After an edit of the timber poles' height: no id changed, and the other prototypes are the same objects. */
inline void check_only_timber_changed(const Vector<Datum> &before, const RunResult &r)
{
  RunResult old;
  old.outputs = before;
  for (int line = 0; line < kProofLines; line++) {
    for (int t = 0; t < kProofTables; t++) {
      const Collection &a = proof_items(old, line, t), &b = proof_items(r, line, t);
      UT_CHECK(same_ids(a.ids()->all(), b.ids()->all()) && same_ids(a.draw_keys()->all(), b.draw_keys()->all()));
    }
    const Placements a = placements_of(proof_items(old, line, kPoles)), b = placements_of(proof_items(r, line, kPoles));
    for (int i = 0; i < a.size(); i++) {
      UT_CHECK((&a.prototype(i) == &b.prototype(i)) == (pole_height(a.prototype(i)) == ProofHeights().steel));
    }
  }
  UT_CHECK(proof_prototypes(old, {kArms, kInsulators}) == proof_prototypes(r, {kArms, kInsulators}));
  proc_spike::BodyArrays a, b;
  string why;
  UT_CHECK(proc_spike::read_body(proof_body(old), a, why) && proc_spike::read_body(proof_body(r), b, why));
  UT_CHECK(same_ids(a.vert_ids, b.vert_ids) && same_ids(a.face_ids, b.face_ids));
}

} // namespace ubertopo::test
