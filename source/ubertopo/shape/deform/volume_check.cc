#include "ubertopo/shape/deform/volume_check.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/units.h"

#include "litestl/util/map.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

namespace {

/* The volumes by space, in cubic metres. */
struct Volumes {
  Vector<double, 1> volume;
  /* 0 if the space is closed: every edge gives a number, with the other sign in the other direction */
  Vector<uint64_t, 1> open;
};

} // namespace

/* A number for the edge between two points, from splitmix64. Its sign is the direction. */
static uint64_t edge_number(int from, int to)
{
  uint64_t v = uint64_t(uint32_t(std::min(from, to))) << 32 | uint32_t(std::max(from, to));
  v += 0x9e3779b97f4a7c15;
  v = (v ^ (v >> 30)) * 0xbf58476d1ce4e5b9;
  v = (v ^ (v >> 27)) * 0x94d049bb133111eb;
  v ^= v >> 31;
  return from < to ? v : 0 - v;
}

/* The order of the operations is written down, so a volume has the same bits everywhere. Places count from the first
 * point of the shape, or a small shape far away would lose digits. */
static Volumes volumes_of(const Shape &s)
{
  const int spaces = s.spaces().size();
  Volumes out;
  litestl::util::Map<PersistentId, int> row_of;
  for (int i = 0; i < spaces; i++) {
    row_of.add((*s.spaces().ids())[i], i);
    out.volume.append(0);
    out.open.append(0);
  }
  const Loops &loops = *s.loops();
  const auto place = [&](int point, double (&at)[3]) {
    const StepPoint &p = (*s.places())[point], &o = (*s.places())[0];
    at[0] = (double(p.x) - o.x) * kStep;
    at[1] = (double(p.y) - o.y) * kStep;
    at[2] = (double(p.z) - o.z) * kStep;
  };
  for (int face = 0; face < loops.faces(); face++) {
    double area[3] = {0, 0, 0}; /* twice the area of the face, along its normal */
    uint64_t edges = 0;
    for (int loop = loops.first_loop(face); loop < loops.first_loop(face + 1); loop++) {
      const int count = loops.size(loop);
      double a[3], b[3];
      place(loops.points(loop)[count - 1], a);
      for (int i = 0; i < count; i++) {
        place(loops.points(loop)[i], b);
        area[0] += a[1] * b[2] - a[2] * b[1];
        area[1] += a[2] * b[0] - a[0] * b[2];
        area[2] += a[0] * b[1] - a[1] * b[0];
        edges += edge_number(loops.points(loop)[i > 0 ? i - 1 : count - 1], loops.points(loop)[i]);
        for (int c = 0; c < 3; c++) {
          a[c] = b[c];
        }
      }
    }
    double at[3];
    place(loops.points(loops.first_loop(face))[0], at);
    const double volume = (at[0] * area[0] + at[1] * area[1] + at[2] * area[2]) / 6;
    for (const int side : {0, 1}) {
      if (const int *row = row_of.lookup_ptr(s.side(face, side))) {
        out.volume[*row] += side == 1 ? volume : -volume;
        out.open[*row] += side == 1 ? edges : 0 - edges;
      }
    }
  }
  return out;
}

static void append_volume(string &out, double volume)
{
  append_float(out, std::floor(volume * 1e6 + 0.5) / 1e6);
  append(out, " m3");
}

bool check_volumes(OpCall &call, const Shape &before, const Shape &after, int bands)
{
  const Volumes old = volumes_of(before), made = volumes_of(after);
  for (int i = 0; i < int(old.volume.size()); i++) {
    const double was = old.volume[i], is = made.volume[i];
    if (old.open[i] != 0 || !(was > 0) || std::fabs(is - was) <= kMostVolumeChange * was) {
      continue;
    }
    string message = op_says(call);
    append_space(message, before, i);
    append(message, " would change its volume from ");
    append_volume(message, was);
    append(message, " to ");
    append_volume(message, is);
    append(message, ", but a twist keeps it. ");
    append_int(message, bands);
    append(message, bands == 1 ? " band is" : " bands are");
    append(message, " too few for a part that is so wide and thin; use more");
    call.fail(std::move(message));
    return false;
  }
  return true;
}

} // namespace ubertopo::shape
