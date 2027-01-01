#pragma once

/* What has to be true wherever something stands on the site (docs/plans/2026-12-28-small-site/proof.md, F1 and F9 to
 * F12). Each check returns a line for each fault, so that a test can also move a part and see that it is found. */

#include "road_join.h"
#include "site_scene.h"

namespace ubertopo::test {

using Faults = std::vector<std::string>;

inline std::string with_number(const std::string &text, double number)
{
  char out[60];
  snprintf(out, sizeof(out), " %.3f m", number);
  return text + out;
}

/* ---- F1 ---- */

inline Faults same_ids(const SiteScene &s)
{
  Faults out;
  std::map<PersistentId, std::string> seen;
  for (const std::vector<Piece> *all : {&s.parts, &s.trees, &s.shrubs}) {
    for (const Piece &p : *all) {
      const auto [at, is_new] = seen.emplace(p.id, p.name());
      if (!is_new) {
        out.push_back(at->second + " and " + p.name() + " have one id");
      }
    }
  }
  return out;
}

/** Joints, connectors and parents of all tables, as a host reads them. */
inline Faults reports(const SiteBench &b)
{
  Faults out;
  for (const int output : {small_site::kParts, small_site::kLampCopies, small_site::kMastCopies}) {
    const auto views = b.assembly(output).views();
    AssemblyList list;
    string why;
    if (!read_assembly(std::span(views.data(), size_t(views.size())), list, why)) {
      out.push_back(why.c_str());
    }
    for (const AssemblyReport &r : list.reports) {
      out.push_back(r.text.c_str());
    }
  }
  return out;
}

/* ---- F9 ---- */

inline Faults uneven_places(const SiteBench &b, const SitePlan &plan)
{
  Faults out;
  const Terrain &t = b.ground();
  const curves::HeightfieldView surface(&t.field());
  for (const SitePlan::Place &p : plan.places) {
    if (p.storeys == 0) {
      continue; /* the drive's bed may cut a corner of the entrance */
    }
    LevelPlace place{p.key, p.x, p.y, p.width, p.depth, 0, p.direction};
    place.height = surface.height(p.x * 8192, p.y * 8192) / 8192;
    const double off = unevenness(t, place, 60);
    if (off > 1e-11) {
      out.push_back(with_number("the ground at \"" + p.key + "\" isn't level:", off));
    }
  }
  return out;
}

/* ---- F10 ---- */

/** Whether two parts may share space or touch: those of one lamp or mast that are attached to each other, and the drive
 * and the piece that joins it to the road. */
inline bool may_touch(const Piece &a, const Piece &b)
{
  static const std::set<std::pair<std::string, std::string>> allowed = {
      {"masts", "pan units"}, {"cameras", "pan units"}, {"arms", "poles"}, {"drive", "drive end"}};
  if (a.table != b.table && a.table.compare(0, 5, "fence") == 0 && b.table.compare(0, 5, "fence") == 0) {
    return true; /* a post in the sheet */
  }
  return a.key == b.key && allowed.count({std::min(a.table, b.table), std::max(a.table, b.table)}) > 0;
}

inline Faults overlaps(const SiteScene &s)
{
  Faults out;
  for (size_t i = 0; i < s.parts.size(); i++) {
    for (size_t j = i + 1; j < s.parts.size(); j++) {
      const Piece &a = s.parts[i], &b = s.parts[j];
      if (!may_touch(a, b) && overlap(a, b)) {
        out.push_back(a.name() + " and " + b.name() + " stand in each other");
      }
    }
  }
  return out;
}

/* ---- F10b ---- */

inline bool is_leaf(const std::string &material)
{
  return material == "leaves";
}
/** The largest distance of the leaves from the axis of the trunk, or that of the trunk. */
inline double reach_of(const Piece &plant, bool leaves)
{
  double most = 0;
  for (const Triangle &t : plant.triangles) {
    if (is_leaf(plant.materials[size_t(t.material)]) == leaves) {
      for (const Vec &p : t.v) {
        most = std::max(most, std::hypot(p[0] - plant.at[0], p[1] - plant.at[1]));
      }
    }
  }
  return most;
}
/** The least room that a crown has beside a part, and a trunk beside the fence and the road. */
struct PlantRoom {
  double crown = 10, trunk = 10;
};
inline Faults plants_too_close(const SiteScene &s, PlantRoom *room = nullptr)
{
  Faults out;
  constexpr double kFarthest = 10;
  /* the triangles of the ground that are the road */
  Piece road;
  for (const Triangle &t : s.ground.piece().triangles) {
    const std::string &m = s.ground.piece().materials[size_t(t.material)];
    if (m == "asphalt" || m == "gravel") {
      road.triangles.push_back(t);
      for (const Vec &p : t.v) {
        road.box.add(p);
      }
    }
  }
  for (const std::vector<Piece> *all : {&s.trees, &s.shrubs}) {
    for (const Piece &plant : *all) {
      const double crown = reach_of(plant, true), trunk = reach_of(plant, false);
      for (const Piece &p : s.parts) {
        const bool fence = p.table == "fence" || p.table == "fence posts";
        const double free = plan_distance(plant.at[0], plant.at[1], p, kFarthest) - (fence ? trunk : crown);
        if (room) {
          double &least = fence ? room->trunk : room->crown;
          least = std::min(least, free);
        }
        if (free <= 0) {
          out.push_back(plant.name() + (fence ? " has its trunk in " : " reaches over ") + with_number(p.name() + " by", -free));
        }
      }
      const double free = plan_distance(plant.at[0], plant.at[1], road, kFarthest) - trunk;
      if (room) {
        room->trunk = std::min(room->trunk, free);
      }
      if (free <= 0) {
        out.push_back(plant.name() + " stands on the road");
      }
    }
  }
  return out;
}

/* ---- F11 ---- */

/** How deep the lowest corners of a part are in the drawn ground: the least and the most. */
struct Depths {
  double least = 1e30, most = -1e30;
};
inline Depths depths_of(const Piece &p, const DrawnGround &ground)
{
  Depths out;
  for (const Triangle &t : p.triangles) {
    for (const Vec &v : t.v) {
      if (v[2] < p.box.lo[2] + 0.001) {
        const double depth = ground.at(v[0], v[1]).z - v[2];
        out.least = std::min(out.least, depth);
        out.most = std::max(out.most, depth);
      }
    }
  }
  return out;
}
/** Tables of parts that stand on the ground, how deep they begin by design, and how much deeper one may be. */
struct Standing {
  const char *table;
  double design, more;
};
constexpr Standing kStanding[] = {{"fence posts", 0.4, 0.3}, {"gate posts", 0.4, 0.3}, {"poles", 0.4, 0.3},
                                  {"masts", 0.4, 0.3},       {"buildings", 0, 0.001}};

inline Faults badly_founded(const SiteScene &s, std::map<std::string, Depths> *found = nullptr)
{
  Faults out;
  const auto look = [&](const Piece &p, double design, double more) {
    const Depths d = depths_of(p, s.ground);
    if (found) {
      Depths &all = (*found)[p.table];
      all.least = std::min(all.least, d.least);
      all.most = std::max(all.most, d.most);
    }
    /* a body has steps of 0.12 mm, and the triangles are floats */
    if (d.least < (design > 0 ? 0 : -0.001)) {
      out.push_back(with_number(p.name() + " hangs above the ground by", 0 - d.least));
    }
    if (d.most > design + more) {
      out.push_back(with_number(p.name() + " is too deep in the ground:", d.most));
    }
  };
  for (const Piece &p : s.parts) {
    for (const Standing &k : kStanding) {
      if (p.table == k.table) {
        look(p, k.design, k.more);
      }
    }
  }
  /* an oak is up to 1.2 times as large as its prototype */
  for (const Piece &p : s.trees) {
    look(p, 0.36, 0.3);
  }
  for (const Piece &p : s.shrubs) {
    look(p, 0.1, 0.3);
  }
  return out;
}

/** The drive is seen everywhere, and its lower side nowhere. The fence begins close above the ground, and the leaves of
 * the gate swing over ground and drive. */
struct Gaps {
  double drive_least = 1e30, drive_most = -1e30, drive_at[2] = {0, 0}, fence_least = 1e30, fence_most = -1e30, gate_least = 1e30;
};
/** Along the drive's last straight piece: the drive, the piece "drive end" and the lane of the road follow each other. */
struct DriveEnd {
  /** The longest stretch where other ground is seen between them, and the longest where the drive lies on its end. */
  double open = 0, twice = 0;
  /** How far the end lies on the road, about 1.5 cm where it goes under the lane, and the shortest stretch that it covers. */
  double on_road = 0, shortest = HUGE_VAL;
  /** The largest difference in height within 1 cm. */
  double step = 0;
  /** The least and the most height of the drive's end above the ground. */
  double least = HUGE_VAL, most = -HUGE_VAL;
};
/** It looks at 17 lines, up to @p beside metres beside the middle of the drive. */
inline Faults bad_drive_end(const SiteScene &s, const SitePlan &plan, DriveEnd *found = nullptr, double beside = 2.48)
{
  const Piece *parts[2] = {nullptr, nullptr};
  for (const Piece &p : s.parts) {
    if (p.table == "drive" || p.table == "drive end") {
      parts[p.table == "drive end"] = &p;
    }
  }
  if (!parts[0] || !parts[1]) {
    return {"the drive or its end is missing"};
  }
  constexpr double kStep = 0.01, kFarthest = 150, kMostThrough = 0.001;
  Faults out;
  DriveEnd e;
  const DrawnGround drive(*parts[0]), piece(*parts[1]);
  const auto &to = plan.drive.back(), &from = plan.drive[plan.drive.size() - 2];
  const double length = std::hypot(to.x - from.x, to.y - from.y);
  const double x = (to.x - from.x) / length, y = (to.y - from.y) / length;
  for (int i = -8; i <= 8; i++) {
    const double side = beside * i / 8;
    double open = 0, twice = 0, on_road = 0, covered = 0, last = NAN;
    bool is_road = false;
    /* The start lies behind the bend. Only after 0.5 m with no other surface does the road appear. */
    double on = 4, road = 0;
    for (; on < kFarthest && road < 0.5; on += kStep) {
      const double px = from.x + x * on - y * side, py = from.y + y * on + x * side;
      const OnTop d = drive.at(px, py), p = piece.at(px, py), g = s.ground.at(px, py);
      const bool has_drive = !d.material.empty(), has_piece = !p.material.empty();
      const double top = std::max({d.z, p.z, g.z});
      is_road = g.material == "asphalt" && g.z == top;
      road = is_road ? road + kStep : 0;
      open += !is_road && g.z > std::max(d.z, p.z) + kMostThrough ? kStep : 0;
      twice += has_drive && has_piece ? kStep : 0;
      covered += has_piece && p.z == top ? kStep : 0;
      on_road += g.material == "asphalt" && !is_road ? kStep : 0;
      if (has_piece && g.material != "asphalt") {
        e.least = std::min(e.least, p.z - g.z);
        e.most = std::max(e.most, p.z - g.z);
      }
      e.step = std::isnan(last) ? e.step : std::max(e.step, std::fabs(top - last));
      last = top;
    }
    if (road < 0.5) {
      out.push_back(with_number("the drive doesn't lead to the road beside its middle by", side));
    }
    e.open = std::max(e.open, open);
    e.twice = std::max(e.twice, twice);
    e.on_road = std::max(e.on_road, on_road);
    e.shortest = std::min(e.shortest, covered);
  }
  if (e.open > 0.015) {
    out.push_back(with_number("there is ground between the drive and the road:", e.open));
  }
  if (e.twice > 0.015) {
    out.push_back(with_number("the drive reaches over its end by", e.twice));
  }
  if (e.on_road > 0.05) {
    out.push_back(with_number("the drive's end lies on the road for", e.on_road));
  }
  if (e.shortest < 1) {
    out.push_back(with_number("the drive's end is too short:", e.shortest));
  }
  if (e.step > 0.015) {
    out.push_back(with_number("there is a step between the drive and the road:", e.step));
  }
  if (e.least < -kMostThrough) {
    out.push_back(with_number("ground comes through the drive's end:", -e.least));
  }
  if (e.most > 0.39) {
    out.push_back(with_number("the drive's end hangs above the ground:", e.most));
  }
  if (found) {
    *found = e;
  }
  return out;
}

/** What is seen where the drive's end meets the lane. */
inline Faults bad_join(const SiteBench &b, const SiteScene &s)
{
  const auto &mouth = static_cast<const road::Mouth &>(*b.r.outputs[small_site::kMouth].object());
  const auto &line = static_cast<const shape::Path &>(*b.r.outputs[small_site::kDriveLine].object());
  for (const Piece &p : s.parts) {
    if (p.table == "drive end") {
      const std::string wrong = wrong_join(join_of(mouth, line, DrawnGround(p), s.ground));
      return wrong.empty() ? Faults() : Faults{wrong};
    }
  }
  return {"the drive's end is missing"};
}

inline Faults bad_gaps(const SiteScene &s, const SitePlan &plan, Gaps *found = nullptr)
{
  Faults out;
  Gaps g;
  for (const Piece &p : s.parts) {
    if (p.table == "drive") {
      const DrawnGround drive(p);
      for (size_t i = 0; i + 1 < plan.drive.size(); i++) {
        const auto &a = plan.drive[i], &b = plan.drive[i + 1];
        const double length = std::hypot(b.x - a.x, b.y - a.y), x = (b.x - a.x) / length, y = (b.y - a.y) / length;
        for (double s1 = 0.01; s1 < length; s1 += 0.23) {
          for (double t = -2.49; t < 2.5; t += 0.415) {
            const double px = a.x + x * s1 - y * t, py = a.y + y * s1 + x * t;
            const OnTop top = drive.at(px, py);
            if (top.material.empty()) {
              continue; /* on the inner side of a bend */
            }
            const double above = top.z - s.ground.at(px, py).z;
            if (above < g.drive_least) {
              g.drive_least = above;
              g.drive_at[0] = px;
              g.drive_at[1] = py;
            }
            g.drive_most = std::max(g.drive_most, above);
          }
        }
      }
    }
    if (p.table == "fence") {
      for (const Triangle &t : p.triangles) {
        /* the lower side */
        if (cross(minus(t.v[1], t.v[0]), minus(t.v[2], t.v[0]))[2] < 0) {
          for (int i = 0; i < 3; i++) {
            for (double at = 0; at < 1; at += 0.1) {
              const Vec v = along(t.v[i], minus(t.v[(i + 1) % 3], t.v[i]), at);
              const double above = v[2] - s.ground.at(v[0], v[1]).z;
              if (above < 1) { /* not the steep sides of a slope */
                g.fence_least = std::min(g.fence_least, above);
                g.fence_most = std::max(g.fence_most, above);
              }
            }
          }
        }
      }
    }
    if (p.table == "gate leaves") {
      for (const Triangle &t : p.triangles) {
        for (int i = 0; i < 3; i++) {
          for (double at = 0; at < 1; at += 0.05) {
            const Vec v = along(t.v[i], minus(t.v[(i + 1) % 3], t.v[i]), at);
            g.gate_least = std::min(g.gate_least, v[2] - s.ground.at(v[0], v[1]).z);
          }
        }
      }
    }
  }
  if (g.drive_least < 0.01) {
    out.push_back(with_number("ground comes through the drive at " + std::to_string(g.drive_at[0]) + ", " +
                                  std::to_string(g.drive_at[1]) + ":", -g.drive_least));
  }
  if (g.drive_most > 0.39) {
    out.push_back(with_number("the drive hangs above the ground:", g.drive_most));
  }
  if (g.fence_least < -0.25) {
    out.push_back(with_number("the fence's lower edge is in the ground by", -g.fence_least));
  }
  if (g.fence_most > 0.3) {
    out.push_back(with_number("there is room under the fence:", g.fence_most));
  }
  if (g.gate_least < 0.01) {
    out.push_back(with_number("a leaf of the gate touches the ground:", g.gate_least));
  }
  if (found) {
    *found = g;
  }
  return out;
}

/* ---- F12 ---- */

/** The gaps between the fence's last posts and the gate's posts, and between the closed leaves. */
inline Faults gate_gaps(SiteScene &s, bool closed, std::vector<double> *found = nullptr)
{
  Faults out;
  constexpr double kMostGap = 0.05;
  std::vector<double> gaps;
  for (Piece *post : s.table("gate posts")) {
    double least = 1e30;
    for (const Piece *p : s.table("fence posts")) {
      if (std::hypot(p->at[0] - post->at[0], p->at[1] - post->at[1]) < 1) {
        least = std::min(least, distance(*p, *post));
      }
    }
    gaps.push_back(least);
    if (least > kMostGap) {
      out.push_back(with_number("between the fence and " + post->name() + " are", least));
    }
  }
  if (closed) {
    gaps.push_back(distance(s.part("gate leaves", 0), s.part("gate leaves", 1)));
    if (gaps.back() > kMostGap) {
      out.push_back(with_number("between the closed leaves are", gaps.back()));
    }
  }
  if (found) {
    *found = gaps;
  }
  return out;
}

} // namespace ubertopo::test
