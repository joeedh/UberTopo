/* The body of a road in its ground, and what a message says if there is none. */

#include "ubertopo/gen/road/place/place_corridor.h"
#include "ubertopo/shape/body/body_curves.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

using namespace proc;
using shape::BodyFault;
using shape::BodyParts;

namespace {

/* What a message calls a face. */
class FaceNames {
public:
  FaceNames(const BodyParts &parts, const PlacedRoad &road) : road_(road)
  {
    int corner = 0, loop = 0;
    for (int f = 0; f < int(parts.faces.size()); f++) {
      ids_.append(parts.faces[f].id);
      corners_.append(parts.vertices[int(parts.corners[corner])].at);
      for (const int end = loop + int(parts.faces[f].loops); loop < end; loop++) {
        corner += int(parts.loop_sizes[loop]);
      }
    }
  }
  void add(string &out, uint32_t face) const
  {
    const int made = int(face) - road_.first_face;
    if (made < 0 || made >= int(road_.faces.size())) {
      const int below = made - int(road_.faces.size());
      append(out, below == terrain::kSides ? "the bottom" : below >= 0 ? "a side" : "the block");
      append(out, " of the ground with a corner at x ");
      append_metres(out, corners_[int(face)][0].raw);
      append(out, " and y ");
      append_metres(out, corners_[int(face)][1].raw);
      append(out, " m");
      return;
    }
    const PlacedFace &f = road_.faces[made];
    switch (f.kind) {
    case PlacedFace::Kind::Ground:
      append(out, "the ground beside the road");
      if (view(f.key) != kBesideKey) {
        append(out, " on the ");
        append(out, view(f.key));
      }
      return;
    case PlacedFace::Kind::Wall:
      append(out, "the wall ");
      append_excerpt(out, view(f.key));
      append(out, " at the end of a gap, at ");
      append_float(out, std::round(f.distance * 100) / 100);
      append(out, " m");
      return;
    case PlacedFace::Kind::Slope:
      append(out, "the slope on the ");
      append(out, view(f.key));
      break;
    case PlacedFace::Kind::Lane:
      append(out, "the lane ");
      append_excerpt(out, view(f.key));
      break;
    }
    append(out, " from ");
    append_float(out, std::round(f.distance * 100) / 100);
    append(out, " m on");
  }
  void add(string &out, PersistentId id) const
  {
    for (int i = 0; i < int(ids_.size()); i++) {
      if (ids_[i] == id) {
        return add(out, uint32_t(i));
      }
    }
  }

private:
  static void append_metres(string &out, int64_t steps)
  {
    append_float(out, std::round(double(steps) / terrain::kSteps * 100) / 100);
  }

  const PlacedRoad &road_;
  Vector<PersistentId> ids_;
  /* the first one of each face */
  Vector<geom::Point<geom::Lattice>> corners_;
};

template <typename Faces> void append_faces(string &out, const FaceNames &names, const Faces &faces)
{
  constexpr int kMost = 4;
  const int count = std::min(int(faces.size()), kMost);
  for (int i = 0; i < count; i++) {
    append(out, i > 0 ? " and " : "");
    names.add(out, faces[i]);
  }
  append(out, count > 0 ? ": " : "");
}

} // namespace

bool build_placed(PlacedRoad &road, bool full, shape::Body &out, string &why)
{
  const FaceNames names(road.parts, road);
  shape::BodyIssue issue;
  const auto append_issue = [&] {
    append_faces(why, names, issue.faces);
    append(why, view(issue.text));
    if (issue.others > 0) {
      append(why, " (");
      append_int(why, issue.others);
      append(why, " more faults)");
    }
  };
  uint32_t bent = 0;
  BodyFault fault;
  if (shape::build_body(std::move(road.parts), out, bent, fault)) {
    if (!full || shape::check_body(out, issue)) {
      return true;
    }
    append_issue();
    return false;
  }
  append(why, "the road and the ground don't make a body: ");
  append_faces(why, names, fault.faces);
  append(why, fault.text.size() > 0 ? view(fault.text) : std::string_view("the faces don't enclose one space"));
  /* If the spaces are wrong, faces touch or cross somewhere. Only the full check knows where, and it takes far longer
   * than the rest. */
  const bool wrong_spaces = fault.kind == BodyFault::Kind::Touching || fault.kind == BodyFault::Kind::Open ||
                            fault.kind == BodyFault::Kind::NoSpace || fault.kind == BodyFault::Kind::OneRoom ||
                            fault.kind == BodyFault::Kind::TwoRooms;
  if (wrong_spaces && !full) {
    append(why, ". With `check` = `full` the message says which faces touch or cross, which can take minutes");
  }
  else if (wrong_spaces && !shape::check_body(out, issue)) {
    append(why, ". ");
    append_issue();
  }
  return false;
}

} // namespace ubertopo::road
