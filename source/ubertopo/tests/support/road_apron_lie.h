#pragma once

/* How the piece that joins a drive to the road lies in its ground, measured on the triangles that a host draws, and the
 * groups of roads and drives that are measured (docs/design/procedural-drive-joins-road.md). */

#include "road_apron.h"
#include "site_scene.h"

namespace ubertopo::test {

/** One body as the triangles that a host draws. */
inline Piece drawn(ObjectPtr body)
{
  const shape::PlacedMesh mesh = mesh_of(std::move(body));
  Piece out;
  for (const string &m : mesh.materials) {
    out.materials.push_back(m.c_str());
  }
  for (size_t p = 0; p < mesh.parts.size(); p++) {
    for (uint32_t i = mesh.parts[int(p)].first_index; i < mesh.index_end(p); i += 3) {
      Triangle t;
      t.material = int(mesh.parts[int(p)].material);
      for (int c = 0; c < 3; c++) {
        const float *v = mesh.positions.data() + 3 * size_t(mesh.indices[int(i) + c]);
        t.v[c] = {v[0], v[1], v[2]};
        out.box.add(t.v[c]);
      }
      out.triangles.push_back(t);
    }
  }
  return out;
}

/** In metres. Without the strip of 5 cm that goes under the lane. */
struct ApronLie {
  /** How far the ground comes through the piece and through the last 5 m of the drive's body. */
  double through = -HUGE_VAL, through_drive = -HUGE_VAL;
  /** How far the top of either is above the ground at most. More than its thickness shows its lower side. */
  double deepest = -HUGE_VAL;
  /** Beside the piece: how far its upper edge is above the ground at most, and the ground above the edge. */
  double step = -HUGE_VAL, step_up = -HUGE_VAL;
  /** The widest place along the drive's direction, up to 1 cm behind the hidden strip, where neither the piece nor the
   * road reaches up to 3 cm below the surface. Further in, the drawn lane can be lower than its slope at the edge says,
   * because it consists of triangles. */
  double gap = 0;
  /** How far the upper of the piece and the lane is from the surface, in the first centimetre behind the edge. */
  double seam = 0;
  /** Whether there is a place without the piece. */
  bool hole = false;
};

inline ApronLie lie_of(const ApronBench &b, const DrawnGround &ground, int drive = 0)
{
  constexpr double kInside = 1e-3; /* so far from an outline */
  const SecondSurface s(b.mouth(drive), b.line(drive));
  const DrawnGround piece(drawn(b.piece_body(drive))), body(drawn(b.drive_body(drive)));
  const double half = s.half_width();
  ApronLie out;
  const auto above = [&](const OnTop &top, const std::array<double, 2> &p) { return top.z - ground.at(p[0], p[1]).z; };
  const int across = std::max(20, int(2 * half / 0.1));
  for (int i = 0; i <= across; i++) {
    const double off = std::clamp(2 * half * i / across - half, kInside - half, half - kInside), edge = s.edge(off);
    const int rows = int(edge / 0.1) + 2;
    for (int row = 0; row <= rows; row++) {
      const auto p = s.place(off, std::clamp(edge * row / rows, kInside, edge - kInside));
      const OnTop top = piece.at(p[0], p[1]);
      out.hole = out.hole || top.material.empty();
      out.through = std::max(out.through, -above(top, p));
      out.deepest = std::max(out.deepest, above(top, p));
    }
    for (double u = -kInside; u > -5; u -= 0.1) {
      const auto p = s.place(off, u);
      const OnTop top = body.at(p[0], p[1]);
      if (top.material.empty()) {
        break; /* beside a bend of the drive */
      }
      out.through_drive = std::max(out.through_drive, -above(top, p));
      out.deepest = std::max(out.deepest, above(top, p));
    }
    double open = 0;
    for (double u = edge - 0.05; u < edge + 0.06; u += 0.002) {
      const auto p = s.place(off, u);
      const double lower = s.height(off, u) - std::max(piece.at(p[0], p[1]).z, ground.at(p[0], p[1]).z);
      open = lower > 0.03 ? open + 0.002 : 0;
      out.gap = std::max(out.gap, open);
      if (u > edge && u < edge + 0.01) {
        out.seam = std::max(out.seam, std::fabs(lower));
      }
    }
  }
  for (const int side : {-1, 1}) {
    for (double u = 0.02; u < s.edge(side * half) - 0.15; u += 0.05) {
      const auto p = s.place(side * (half + 0.01), u);
      const double up = s.height(side * half, u) - ground.at(p[0], p[1]).z;
      out.step = std::max(out.step, up);
      out.step_up = std::max(out.step_up, -up);
    }
  }
  return out;
}

/* ---- What is measured ---- */

struct LieCase {
  std::string name;
  ApronCase c;
};
/** Roads and drives of one kind. */
struct LieGroup {
  const char *name;
  /** How much ground may come through, and how far the upper side may be above the ground, in metres. */
  double most_through, most_deep;
  std::vector<LieCase> cases;
};

/** Whether a piece lies in its ground as those of its group have to. */
inline bool lies_well(const LieGroup &group, const ApronLie &lie)
{
  return !lie.hole && lie.through <= group.most_through && lie.through_drive <= -0.05 &&
         lie.deepest <= group.most_deep && lie.gap == 0 && lie.seam <= 0.01;
}

inline std::string percent(double grade)
{
  return std::to_string(int(std::lround(grade * 100))) + "%";
}

inline std::vector<LieGroup> lie_groups()
{
  /* The thickness of the piece and of the drive's body is 0.4 m. */
  constexpr double kStraight = 0, kBent = 0.005, kDeep = 0.4;
  std::vector<LieGroup> out;
  LieGroup straight{"straight roads", kStraight, kDeep, {}};
  for (const double grade : {-0.25, -0.1, 0.0, 0.1, 0.25}) {
    for (const bool left : {true, false}) {
      straight.cases.push_back({percent(grade) + (left ? " left" : " right"), straight_apron(grade, 90, left)});
    }
  }
  out.push_back(straight);
  LieGroup slanted{"slanted drives", kStraight, kDeep, {}};
  for (const double grade : {-0.25, 0.1, 0.25}) {
    for (const double angle : {46.0, 65.0, 134.0}) {
      slanted.cases.push_back(
          {percent(grade) + " at " + std::to_string(int(angle)) + " degrees", straight_apron(grade, angle)});
    }
  }
  out.push_back(slanted);
  LieGroup bent{"bends", kBent, kDeep, {}};
  for (const double grade : {-0.1, 0.0, 0.1}) {
    for (const double radius : {10.0, 20.0, 60.0}) {
      for (const bool inside : {true, false}) {
        const std::string name = percent(grade) + ", radius " + std::to_string(int(radius));
        bent.cases.push_back({name + (inside ? " inside" : " outside"), bent_apron(radius, inside, grade)});
      }
    }
  }
  for (const auto &[grade, radius] : std::vector<std::array<double, 2>>{{0.15, 12}, {0.2, 13}, {0.25, 22}}) {
    const std::string name = percent(grade) + ", radius " + std::to_string(int(radius)) + " inside";
    bent.cases.push_back({name, bent_apron(radius, true, grade)});
  }
  out.push_back(bent);
  LieGroup hill{"hillsides", kStraight, kDeep, {}};
  for (const double across : {-0.1, 0.1}) {
    for (const double grade : {0.0, 0.1}) {
      ApronCase c = straight_apron(grade);
      c.ground = [=](double x, double y) { return 100 + grade * x + across * y; };
      hill.cases.push_back({percent(across) + " across, " + percent(grade), c});
    }
  }
  out.push_back(hill);
  LieGroup climbing{"drives that climb or fall", kStraight, kDeep, {}};
  for (const double rise : {-4.0, 4.0}) {
    ApronCase c = straight_apron(0.05);
    /* level ground as far as 6 m from the road, then a hill */
    c.ground = [=](double x, double y) { return 100 + 0.05 * x + rise * std::clamp((y - 6) / 36, 0.0, 1.0); };
    climbing.cases.push_back({std::to_string(int(rise)) + " m", c});
  }
  out.push_back(climbing);
  LieGroup sizes{"widths and lengths", kStraight, kDeep, {}};
  for (const auto &[width, length] : std::vector<std::array<double, 2>>{{2.5, 2}, {2.5, 8}, {8, 4}, {12, 8}}) {
    ApronCase c = straight_apron(0.15);
    c.mouth.drives[0].width = width;
    c.mouth.drives[0].apron_length = length;
    char name[40];
    snprintf(name, sizeof(name), "%g x %g m", width, length);
    sizes.cases.push_back({name, c});
  }
  out.push_back(sizes);
  /* The piece is nearly as steep as it may be here. A larger apron_length is the cure. */
  LieGroup steep{"steep pieces of 4 m", 0.025, kDeep, {}};
  for (const double angle : {46.0, 134.0}) {
    ApronCase c = straight_apron(angle < 90 ? 0.25 : -0.25, angle);
    c.mouth.drives[0].apron_length = 4;
    steep.cases.push_back({"at " + std::to_string(int(angle)) + " degrees", c});
  }
  ApronCase rising = straight_apron(0.1);
  rising.mouth.drives[0].apron_length = 4;
  rising.ground = [](double x, double y) { return 100 + 0.1 * x + 0.15 * y; };
  steep.cases.push_back({"15% across, 10%", rising});
  out.push_back(steep);
  /* what the guide says about samples that are far apart: the ground deeper, and the slabs thicker */
  LieGroup coarse{"samples 5 m apart", kStraight, 0.65, {}};
  for (const auto &[grade, below] : std::vector<std::array<double, 2>>{{0.05, 0.15}, {-0.1, 0.25}, {0.15, 0.3}}) {
    for (const auto &[name, made] : std::vector<LieCase>{{"straight", straight_apron(grade)},
                                                         {"slanted", straight_apron(grade, 60)},
                                                         {"bent", bent_apron(20, true, grade)}})
    {
      ApronCase c = made;
      c.spacing = 5;
      c.below = below;
      coarse.cases.push_back({percent(grade) + " " + name, c});
    }
  }
  out.push_back(coarse);
  return out;
}

/** The cases of lie_groups() for which the ground and the piece are worked out in the second way too, with the names of
 * their groups. */
inline const std::vector<std::string> &checked_both_ways()
{
  static const std::vector<std::string> names = {
      "straight roads, 0% left",         "straight roads, 10% left",      "straight roads, -25% right",
      "slanted drives, 10% at 46 degrees", "bends, 10%, radius 10 inside", "bends, -10%, radius 10 outside"};
  return names;
}
/** The cases that every run of the test makes: each kind of road, and among them the roads that come nearest to the
 * limits of their groups. */
inline std::vector<std::string> lie_sample()
{
  std::vector<std::string> names = checked_both_ways();
  for (const char *more :
       {"slanted drives, -25% at 134 degrees", "bends, 20%, radius 13 inside", "hillsides, -10% across, 10%",
        "drives that climb or fall, 4 m", "widths and lengths, 2.5 x 2 m",
        "widths and lengths, 12 x 8 m", "steep pieces of 4 m, at 46 degrees", "samples 5 m apart, -10% slanted",
        "samples 5 m apart, 15% bent"})
  {
    names.push_back(more);
  }
  return names;
}

} // namespace ubertopo::test
