/* The type `mouth`: its checks and its functions. */

#include "ubertopo/gen/road/mouth/mouth.h"

#include "ubertopo/gen/road/saved_form.h"
#include "ubertopo/proc/value/bytes.h"
#include "ubertopo/shape/profile/corner_checks.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

using namespace proc;

int mouth_columns(double width)
{
  /* 5 m have 20 columns, also if a width of 5 was calculated and is a little more */
  return 2 * std::max(int(std::ceil(width / kMostEdgeGap - 1e-6)), 1);
}

/* ---- The checks ---- */

/* Every number of a mouth. */
template <typename F> static void each_number(const Mouth &m, F &&f)
{
  for (const double v : {m.width, m.apron_length, m.toward_x, m.toward_y}) {
    f(v);
  }
  for (const MouthPoint &p : m.edge) {
    for (const double v : {p.x, p.y, p.z, p.rise_x, p.rise_y}) {
      f(v);
    }
  }
}

bool check_mouth(const Mouth &m, string &why)
{
  constexpr double kClose = 1e-6;
  const auto refuse = [&](const char *text) {
    why = text;
    return false;
  };
  if (m.side != kLeft && m.side != kRight) {
    return refuse("a mouth is on neither side of its road");
  }
  if (m.lane.size() == 0) {
    return refuse("a mouth doesn't say at which lane it is");
  }
  bool plain = true;
  each_number(m, [&](double v) { plain = plain && is_plain(v) && std::fabs(v) <= shape::kMaxCoordinate; });
  if (!plain) {
    return refuse("a number of a mouth isn't in its one form, or is too large");
  }
  if (!(m.width >= kLeastDrive && m.width <= kMostDrive && m.apron_length >= kLeastApron &&
        m.apron_length <= kMostApron))
  {
    return refuse("the width of a mouth or the length of its apron isn't possible");
  }
  if (!(std::fabs(m.toward_x * m.toward_x + m.toward_y * m.toward_y - 1) <= kClose)) {
    return refuse("the direction of a mouth doesn't have the length 1");
  }
  const int columns = mouth_columns(m.width);
  if (int(m.edge.size()) != columns + 1) {
    return refuse("the edge of a mouth has a wrong number of points");
  }
  const MouthPoint &middle = m.middle();
  for (int i = 0; i <= columns; i++) {
    const double x = m.edge[i].x - middle.x, y = m.edge[i].y - middle.y;
    if (!(std::fabs(y * m.toward_x - x * m.toward_y - m.width * (i - columns / 2) / columns) <= kClose)) {
      return refuse("the points on the edge of a mouth aren't at equal distances across the drive");
    }
    if (i > 0) {
      const double dx = m.edge[i].x - m.edge[i - 1].x, dy = m.edge[i].y - m.edge[i - 1].y;
      if (!(std::sqrt(dx * dx + dy * dy) <= kMostEdgeGap + kClose)) {
        return refuse("two points on the edge of a mouth are more than 0.5 m apart");
      }
    }
  }
  return true;
}

/* ---- The functions of the type ---- */

static const Mouth &as_mouth(const Object &v)
{
  return static_cast<const Mouth &>(v);
}

static void write_mouth(const Mouth &m, ByteWriter &w)
{
  w.u32(uint32_t(m.side));
  w.str(view(m.lane));
  w.u32(uint32_t(m.edge.size()));
  each_number(m, [&](double v) { put_number(w, v); });
}

static ObjectPtr read_mouth(const ReadContext &, std::string_view bytes, string &why)
{
  ByteReader r(bytes.data(), bytes.size());
  Mouth m;
  const uint32_t side = r.u32();
  m.side = side < uint32_t(kSides) ? int(side) : -1;
  m.lane = make_string(r.str());
  const int count = read_count(r, 5 * sizeof(double));
  for (double *v : {&m.width, &m.apron_length, &m.toward_x, &m.toward_y}) {
    *v = read_number(r);
  }
  for (int i = 0; i < count; i++) {
    MouthPoint p;
    for (double *v : {&p.x, &p.y, &p.z, &p.rise_x, &p.rise_y}) {
      *v = read_number(r);
    }
    m.edge.append(p);
  }
  if (r.failed() || r.remaining() > 0) {
    why = "a mouth is cut off, or there is something behind it";
    return ObjectPtr();
  }
  return check_mouth(m, why) ? make_object(std::move(m)) : ObjectPtr();
}

TypeFns mouth_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) { hash_written(as_mouth(v), write_mouth, h); };
  f.ids = [](const Object &, IdList &) {};
  f.rename = [](const Object &v, const IdMap &, string &) { return make_object(Mouth(as_mouth(v))); };
  f.write = [](const Object &v, string &out) { append_written(as_mouth(v), write_mouth, out); };
  f.read = read_mouth;
  f.bytes = [](const Object &v) {
    return kBlockBytes + int64_t(sizeof(Mouth)) + heap_bytes(as_mouth(v).lane) + heap_bytes(as_mouth(v).edge);
  };
  return f;
}

} // namespace ubertopo::road
