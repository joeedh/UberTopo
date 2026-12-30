#include "ubertopo/gen/road/mouth/apron_surface.h"

#include "ubertopo/gen/terrain/follow.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

using namespace proc;
using shape::Path;
using terrain::append_metres;

/* How far the drive's line can be from the place and the direction that the mouth has, in metres and as a sine. */
constexpr double kNear = 1e-3;
/* How much the piece may climb or fall from end to end, for each metre. The slope of a fill beside the road has as much
 * by default, so it would come through a steeper piece. */
constexpr double kMostGrade = 0.5;

/* Whether the line ends where road.mouth said, as its output `drive` does. */
static bool check_line(const Mouth &mouth, const Path &drive, string &why)
{
  constexpr const char *kTake = "; take the output drive of road.mouth, laid on the ground with ground.drape";
  if (drive.closed() || drive.has_bends() || !drive.heights().empty()) {
    why = drive.closed()     ? "the drive's line is closed" :
          drive.has_bends() ? "the drive's line has bends" :
                              "the drive's line has a profile";
    append(why, kTake);
    return false;
  }
  const int end = drive.size() - 1;
  const MouthPoint &middle = mouth.middle();
  const double x = middle.x - drive.x(end), y = middle.y - drive.y(end);
  const double away = x * mouth.toward_x + y * mouth.toward_y, beside = y * mouth.toward_x - x * mouth.toward_y;
  if (!(std::fabs(beside) <= kNear)) {
    why = "the drive's line ends ";
    append_metres(why, std::fabs(beside));
    append(why, " beside the middle of the mouth");
    append(why, kTake);
    return false;
  }
  if (!(std::fabs(away - mouth.apron_length) <= kNear)) {
    why = "the drive's line ends ";
    if (std::fabs(away) < 0.005) {
      append(why, "at the edge of the road");
    }
    else {
      append_metres(why, std::fabs(away));
      append(why, away < 0 ? " behind the edge of the road" : " before the edge of the road");
    }
    append(why, ", and it has to end ");
    append_metres(why, mouth.apron_length);
    append(why, " before it");
    append(why, kTake);
    return false;
  }
  return true;
}

bool ApronSurface::make(const Mouth &mouth, const Path &drive, ApronSurface &out, string &why)
{
  if (!check_line(mouth, drive, why)) {
    return false;
  }
  const int end = drive.size() - 1;
  const double x = drive.x(end) - drive.x(end - 1), y = drive.y(end) - drive.y(end - 1);
  const double length = std::sqrt(x * x + y * y);
  if (!(std::fabs(y * mouth.toward_x - x * mouth.toward_y) <= kNear * length &&
        x * mouth.toward_x + y * mouth.toward_y > 0))
  {
    why = "the last piece of the drive's line has another direction than the mouth; take the output drive of "
          "road.mouth, laid on the ground with ground.drape";
    return false;
  }
  ApronSurface made;
  made.end_ = {drive.x(end), drive.y(end)};
  made.toward_ = {mouth.toward_x, mouth.toward_y};
  made.half_width_ = mouth.width / 2;
  made.height_ = drive.z(end);
  made.grade_ = (drive.z(end) - drive.z(end - 1)) / length;
  for (const MouthPoint &p : mouth.edge) {
    double off = 0, u = 0;
    made.locate(p.x, p.y, off, u);
    if (!(u >= kLeastApron - kNear)) {
      why = "the drive's line ends less than 0.5 m before the edge of the road at one side of the drive";
      return false;
    }
    made.edge_.append({u, p.z, p.rise_x * mouth.toward_x + p.rise_y * mouth.toward_y});
  }
  for (const int side : {0, 1}) {
    const MouthPoint &p = mouth.edge[side == 0 ? 0 : int(mouth.edge.size()) - 1];
    made.across_[side] = p.rise_y * mouth.toward_x - p.rise_x * mouth.toward_y;
  }
  if (!made.check_steepness(why)) {
    return false;
  }
  out = std::move(made);
  return true;
}

bool ApronSurface::check_steepness(string &why) const
{
  int worst = 0;
  const auto rise = [&](int i) { return edge_[i].z - height_; };
  for (int i = 0; i <= columns(); i++) {
    if (std::fabs(rise(i)) * edge_[worst].u > std::fabs(rise(worst)) * edge_[i].u) {
      worst = i;
    }
  }
  if (!(std::fabs(grade_) <= 1)) {
    why = "the last piece of the drive's line is steeper than 45 degrees";
    return false;
  }
  if (std::fabs(rise(worst)) <= kMostGrade * edge_[worst].u) {
    return true;
  }
  why = "the piece between the drive and the road would have to ";
  append(why, rise(worst) > 0 ? "climb " : "go down ");
  append_metres(why, std::fabs(rise(worst)));
  append(why, " within ");
  append_metres(why, edge_[worst].u);
  append(why, worst == 0 || worst == columns() ? " at one side" : "");
  append(why, ", and at most 0.5 m for each metre are possible; a larger apron_length of road.mouth helps, and the "
              "drive's line has to be on the ground (ground.drape)");
  return false;
}

ApronSurface::Edge ApronSurface::at(double off) const
{
  const double column = std::clamp((off + half_width_) / (2 * half_width_) * columns(), 0.0, double(columns()));
  const int i = std::min(int(column), columns() - 1);
  const double part = column - i;
  const Edge &a = edge_[i], &b = edge_[i + 1];
  /* both ends exactly */
  if (part == 0 || part == 1) {
    return part == 0 ? a : b;
  }
  return {a.u + (b.u - a.u) * part, a.z + (b.z - a.z) * part, a.grade + (b.grade - a.grade) * part};
}

double ApronSurface::height(double off, double u) const
{
  const Edge to = at(off);
  if (u >= to.u) {
    return to.z + to.grade * (u - to.u);
  }
  const double straight = height_ + grade_ * u;
  if (u <= 0) {
    return straight;
  }
  /* The cubic with the height and the grade of the drive at 0, and those of the lane at the edge, as what it is above
   * the drive's grade. */
  const double part = u / to.u, up = to.z - height_ - grade_ * to.u, turn = (to.grade - grade_) * to.u;
  return straight + part * part * (up * (3 - 2 * part) - turn * (1 - part));
}

double ApronSurface::ground_height(double off, double u) const
{
  const double beside = off - std::clamp(off, -half_width_, half_width_);
  const double part = std::clamp(u / edge_at(off), 0.0, 1.0);
  return height(off, u) + beside * across_[off > 0 ? 1 : 0] * (part * part * (3 - 2 * part));
}

} // namespace ubertopo::road
