#pragma once

/* Models and timing shared by the benchmarks (bench_regions, bench_bvh). */

#include <algorithm>
#include <chrono>
#include <string_view>
#include <vector>

#include "../support/splitmix64.h"
#include "buildings.h"
#include "ubertopo/topo/regions.h"

namespace ubertopo::test::bench {

using namespace ubertopo::topo;
using test::gen::GridOpts;
using test::gen::Model;

using Clock = std::chrono::steady_clock;

inline double ms_since(Clock::time_point t0)
{
  return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

inline double median(std::vector<double> v)
{
  if (v.empty()) {
    return 0;
  }
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}

inline bool finish(Model<double> &m, Complex<double> &k)
{
  BuildReport br;
  RegionReport rr;
  return m.b.build(k, br, m.policy) && build_regions(k, rr);
}

/* where the sensors are: in the city's rooms, above its roof, or in the hall */
enum class Sensors { InRooms, Outdoors, InHall };

/* n x n rooms on two floors: about 7 n^2 faces */
inline bool build_city(Complex<double> &k, int n, int sensors = 0, Sensors where = Sensors::InRooms)
{
  Model<double> m(ident::derive(ident::tag::TestOnly, std::string_view("bench-city")));
  GridOpts g;
  g.nx = n;
  g.ny = n;
  g.floors = 2;
  g.cell = 400;
  g.height = 300;
  test::gen::room_grid(m, {0, 0, 0}, g, 1);
  /* room labels repeat every 100 columns: rooms 26..99 have their own */
  int made = 0;
  for (int f = 0; f < g.floors; f++) {
    for (int j = 0; j < n; j++) {
      for (int i = 26; i < 100 && i < n && made < sensors; i++, made++) {
        const bool in = where == Sensors::InRooms;
        const int64_t z = in ? f * g.height + 101 : 1000 + 10 * f;
        m.b.vertex(ident::derive_generator(m.root, "bench-sensor", i, j, f),
                   test::gen::gpt<double>({i * g.cell + 123, j * g.cell + 77, z}),
                   ContainerHint::in_region(in ? m.label("room", 1, i + 100 * j, f) : m.outside()));
      }
    }
  }
  if (where == Sensors::Outdoors) {
    /* a tower, so that the sensors are within the city's bounds */
    m.box({-900, 0, 0}, {-500, 400, 4000}, m.label("tower"), m.outside());
  }
  return finish(m, k);
}

/* a sheet of n x n projected quads */
inline bool build_terrain(Complex<double> &k, int n)
{
  Model<double> m(ident::derive(ident::tag::TestOnly, std::string_view("bench-terrain")));
  m.policy.allow_projectable_faces = true;
  litestl::test::SplitMix64 r(3);
  std::vector<int64_t> h(size_t(n + 1) * (n + 1));
  for (int64_t &z : h) {
    z = int64_t(r.below(64));
  }
  const auto p = [&](int i, int j) { return test::gen::I3{i * 256, j * 256, h[size_t(j) * (n + 1) + i]}; };
  for (int j = 0; j < n; j++) {
    for (int i = 0; i < n; i++) {
      m.face({{p(i, j), p(i + 1, j), p(i + 1, j + 1), p(i, j + 1)}}, m.outside(), m.outside());
    }
  }
  return finish(m, k);
}

/* a cube of 6 n^2 quads with 2000 boxes in it, and at most n^2 sensors */
inline bool build_hall(Complex<double> &k, int n, int sensors = 0)
{
  Model<double> m(ident::derive(ident::tag::TestOnly, std::string_view("bench-hall")));
  const auto hall = m.label("hall"), out = m.outside();
  const int64_t w = 400, e = n * w;
  for (int axis = 0; axis < 3; axis++) {
    for (const bool high : {false, true}) {
      for (int a = 0; a < n; a++) {
        for (int b = 0; b < n; b++) {
          const auto p = [&](int i, int j) {
            test::gen::I3 q;
            q[axis] = high ? e : 0;
            q[(axis + 1) % 3] = i * w;
            q[(axis + 2) % 3] = j * w;
            return q;
          };
          /* counter-clockwise in (axis + 1, axis + 2): the front faces +axis */
          m.face({{p(a, b), p(a + 1, b), p(a + 1, b + 1), p(a, b + 1)}}, high ? out : hall, high ? hall : out);
        }
      }
    }
  }
  int made = 0;
  const int64_t step = e / 13;
  for (int x = 0; x < 13; x++) {
    for (int y = 0; y < 13; y++) {
      for (int z = 0; z < 13 && made < 2000; z++, made++) {
        const test::gen::I3 lo = {x * step + 31, y * step + 37, z * step + 41};
        m.box(lo, {lo[0] + step / 3, lo[1] + step / 3, lo[2] + step / 3}, m.label("object", x, y, z), hall);
      }
    }
  }
  for (int i = 0; i < sensors; i++) { /* below the objects */
    m.b.vertex(ident::derive_generator(m.root, "bench-sensor", i),
               test::gen::gpt<double>({(i % n) * w + 123, (i / n) * w + 77, 23}), ContainerHint::in_region(hall));
  }
  return finish(m, k);
}

} // namespace ubertopo::test::bench
