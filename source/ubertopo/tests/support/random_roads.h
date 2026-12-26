#pragma once

/* Random roads over random hills on a square tile, as in the experiments of docs/plans/2026-12-25-terrain-and-road
 * (P5). The ground uses the sines of libm, so what is counted has some room. */

#include "road_corridor.h"

namespace ubertopo::test {

enum class RoadKind {
  /** From one side of the tile to another. */
  Smooth,
  /** It cuts a corner of the tile off. */
  CutsCorner,
  /** A corner of the tile is close to where it begins, or in it. */
  OverCorner,
  /** Straight, 15 to 75 m from an edge. */
  AlongEdge,
  /** Both ends are on one side. */
  BothEnds,
  /** There is no straight piece between its bends. */
  Touching,
  /** With bends of up to 150 degrees. */
  Hairpins
};
enum class GroundKind { Smooth, Terraces, Banks, Noise };

struct RandomRoads {
  RoadKind kind = RoadKind::Smooth;
  GroundKind ground = GroundKind::Smooth;
  /** The mean slope of the hills. */
  double grade = 0.1;
  double least_radius = 100, most_radius = 1000;
  /** The side of the tile. */
  double tile = 600;
};

constexpr double kRandomSpacing = 5;
constexpr int kRandomMargin = 10;
constexpr double kPi = 3.141592653589793;

inline Heights random_ground(const RandomRoads &of, litestl::test::SplitMix64 &random)
{
  constexpr int kWaves = 8;
  double kx[kWaves], ky[kWaves], phase[kWaves], size[kWaves], sum = 0;
  for (int i = 0; i < kWaves; i++) {
    const double length = 120 * std::pow(1000.0 / 120, random.unit());
    const double angle = 2 * kPi * random.unit(), k = 2 * kPi / length;
    kx[i] = k * std::cos(angle);
    ky[i] = k * std::sin(angle);
    phase[i] = 2 * kPi * random.unit();
    const double weight = 0.3 + random.unit();
    size[i] = weight / k;
    sum += weight * weight;
  }
  const double scale = of.grade / std::sqrt(sum);
  const int count = int(of.tile / kRandomSpacing) + 1 + 2 * kRandomMargin;
  return Heights(count, count, [&](int row, int column) {
    const double x = (column - kRandomMargin) * kRandomSpacing, y = (row - kRandomMargin) * kRandomSpacing;
    double z = 200;
    for (int i = 0; i < kWaves; i++) {
      z += scale * size[i] * std::sin(kx[i] * x + ky[i] * y + phase[i]);
    }
    switch (of.ground) {
    case GroundKind::Smooth:
      return z;
    case GroundKind::Terraces:
      return std::floor(z / 4) * 4;
    case GroundKind::Banks:
      return std::fmod(x + 0.3 * y + 1e5, 97.0) < 6 ? z + 3 : z;
    case GroundKind::Noise:
      return z + 2 * random.unit() - 1;
    }
    return z;
  });
}

/** The points of curve.alignment for a road that begins 30 m before the tile and ends 30 m behind it. False if this one
 * enters more than once, comes closer than 130 m to itself or is too short; then the next one can be tried. */
inline bool random_line(const RandomRoads &of, litestl::test::SplitMix64 &random, Turns &out)
{
  constexpr double kBefore = 30;
  const double T = of.tile;
  const RoadKind kind = of.kind;
  const auto coin = [&](double part) { return random.unit() < part; };
  const int side = int(random.below(4));
  double place = T * (0.15 + 0.7 * random.unit()), turn = 2 * random.unit() - 1;
  if (kind == RoadKind::CutsCorner) {
    place = 5 + 120 * random.unit();
    turn *= 1.2;
  }
  else if (kind == RoadKind::OverCorner) {
    place = 14 * random.unit();
    turn = 0.25 + 0.75 * random.unit();
  }
  else if (kind == RoadKind::AlongEdge) {
    place = 15 + 60 * random.unit();
    turn *= 0.05;
  }
  if (kind == RoadKind::CutsCorner || kind == RoadKind::OverCorner || kind == RoadKind::AlongEdge) {
    const bool high = coin(0.5);
    place = high ? T - place : place;
    if (kind == RoadKind::OverCorner) {
      turn *= (high ? -1 : 1) * (side == 0 || side == 3 ? 1 : -1) * (coin(0.3) ? -1 : 1);
    }
  }
  const double h = T / 2;
  Spot at = {side == 0 ? -h :
             side == 1 ? h :
                         place - h,
             side == 2 ? -h :
             side == 3 ? h :
                         place - h,
             turn + (side == 0 ? 0 :
                     side == 1 ? kPi :
                     side == 2 ? kPi / 2 :
                                 -kPi / 2)};
  /* straight pieces, each with the bend behind it */
  struct Bend {
    double before, radius, transition, turn;
  };
  std::vector<Bend> bends;
  if (kind == RoadKind::BothEnds) {
    const double radius = of.least_radius * std::pow(of.most_radius / of.least_radius, random.unit());
    const double sign = coin(0.5) ? 1 : -1, transition = std::round(std::max(6.0, 0.15 * radius));
    const double half = (kPi - 2 * turn * sign + random.unit() - 0.5) / 2;
    const double before = std::round(20 + 200 * random.unit());
    bends = {{before, radius, transition, sign * half}, {0, radius, transition, sign * half}};
  }
  else if (kind != RoadKind::AlongEdge) {
    double length = 0, sign = coin(0.5) ? 1 : -1;
    while (length < 7.5 * T) {
      Bend b;
      const double gap = std::round(80 + 250 * random.unit());
      b.before = kind == RoadKind::Touching && length > 0 ? 0.01 : gap;
      b.radius = of.least_radius * std::pow(of.most_radius / of.least_radius, random.unit());
      b.transition = std::round(std::max(10.0, 0.3 * b.radius));
      const double part = random.unit();
      b.turn = sign * (kind == RoadKind::Hairpins ? 1.8 + 0.8 * part : 0.3 + 1.3 * part);
      bends.push_back(b);
      length += b.before + std::fabs(b.turn) * b.radius + b.transition;
      sign = coin(0.8) ? -sign : sign;
    }
  }
  const auto inside = [&](const Spot &p) { return std::fabs(p.x) < h && std::fabs(p.y) < h; };
  /* follow it in steps of 5 m to where it leaves, and then to the end */
  std::vector<Spot> way = {at};
  const auto go = [&](double length, double k0, double k1) {
    const int steps = std::max(int(std::ceil(length / 5)), 1);
    for (int i = 0; i < steps; i++) {
      const double part = length / steps, k = k0 + (k1 - k0) * (i + 0.5) / steps, middle = at.angle + k * part / 2;
      at = {at.x + part * std::cos(middle), at.y + part * std::sin(middle), at.angle + k * part};
      way.push_back(at);
    }
  };
  const auto left = [&](size_t from) {
    for (size_t i = std::max(from, size_t(1)); i < way.size(); i++) {
      if (!inside(way[i])) {
        return true;
      }
    }
    return false;
  };
  Spot corner = {at.x - kBefore * std::cos(at.angle), at.y - kBefore * std::sin(at.angle), at.angle};
  out = {{"start", corner.x, corner.y}};
  double room = 0, straight = kBefore;
  bool done = false;
  for (size_t i = 0; i < bends.size() && !done; i++) {
    const Bend &b = bends[i];
    const size_t before = way.size();
    if (b.before > 0) {
      go(b.before, 0, 0);
    }
    if (left(before)) {
      break;
    }
    const double size = std::fabs(b.turn), arc = size * b.radius - b.transition, k = 1 / b.radius;
    if (size > 2.6 || arc < 1) {
      return false;
    }
    const Spot end =
        walk(walk(walk({}, b.transition, 0, k, b.transition), arc, k, k, arc), b.transition, k, 0, b.transition);
    const double next = std::hypot(end.x, end.y) / (2 * std::cos(size / 2));
    const double leg = room + straight + b.before + next;
    corner = {corner.x + leg * std::cos(corner.angle), corner.y + leg * std::sin(corner.angle), corner.angle + b.turn};
    out.push_back({"bend " + std::to_string(i + 1), corner.x, corner.y, b.radius, b.transition});
    room = next;
    straight = 0;
    const double sign = b.turn < 0 ? -1 : 1;
    go(b.transition, 0, sign * k);
    go(arc, sign * k, sign * k);
    go(b.transition, sign * k, 0);
    done = left(before);
  }
  double last = straight > 0 ? 0 : 1;
  for (double s = 5; s < 2.5 * T; s += 5) {
    const Spot p = {at.x + s * std::cos(at.angle), at.y + s * std::sin(at.angle), 0};
    way.push_back({p.x, p.y, at.angle});
    if (std::fabs(p.x) > h + 30 || std::fabs(p.y) > h + 30) {
      last = std::max(last, s);
      break;
    }
  }
  const Spot end = {at.x + last * std::cos(at.angle), at.y + last * std::sin(at.angle), at.angle};
  out.push_back({"end", end.x, end.y});
  /* one piece of it is in the tile */
  size_t leave = 1;
  while (leave < way.size() && inside(way[leave])) {
    leave++;
  }
  for (size_t i = leave; i < way.size(); i++) {
    if (inside(way[i])) {
      return false;
    }
  }
  if (inside(way.back()) || leave < 2 || (kind == RoadKind::Smooth && double(leave) * 5 < 0.2 * T)) {
    return false;
  }
  for (size_t i = 0; i < leave; i++) {
    for (size_t j = i + 60; j < leave; j++) {
      if (std::hypot(way[i].x - way[j].x, way[i].y - way[j].y) < 130) {
        return false;
      }
    }
  }
  return true;
}

/** The road with a number. */
inline RoadCase random_road(const RandomRoads &of, int seed)
{
  litestl::test::SplitMix64 random(uint64_t(9000 + seed) * 1000003u);
  RoadCase out;
  out.ground = random_ground(of, random);
  out.margin = kRandomMargin;
  out.spacing = kRandomSpacing;
  for (int i = 0; i < 2000; i++) {
    if (random_line(of, random, out.points)) {
      return out;
    }
  }
  fprintf(stderr, "no road found for the number %d\n", seed);
  UT_CHECK(false);
  return out;
}

} // namespace ubertopo::test
