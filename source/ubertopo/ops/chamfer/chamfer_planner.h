#pragma once

/** \file
 * Inside chamfer_plan: the class that makes a plan. Its members are in five files: chamfer_read.cc reads the body,
 * chamfer_line.cc finds straight edges with vertices in the middle, chamfer_solve.cc solves the corners and checks the
 * lengths, and chamfer_plan.cc does the rest of the plan. chamfer_corners.cc has what chamfer_corners() does instead. */

#include <limits>
#include <map>
#include <set>
#include <type_traits>

#include "ubertopo/ops/chamfer/chamfer_corners.h"
#include "ubertopo/ops/chamfer/chamfer_follow.h"
#include "ubertopo/ops/chamfer/chamfer_plan.h"
#include "ubertopo/topo/face_skeleton.h"

namespace ubertopo::ops::chamfer_detail {

using ident::ElemKind;
using topo::EditCode;

inline double largest_of(const double3 &p)
{
  return std::max({std::fabs(p[0]), std::fabs(p[1]), std::fabs(p[2])});
}

/** The distance between neighbouring coordinates near @p size. */
template <geom::CoordType C> double step_at(double size)
{
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    return 1;
  }
  else {
    const C s = C(size);
    return double(std::nextafter(s, std::numeric_limits<C>::infinity()) - s);
  }
}

inline uint32_t last_of(const litestl::util::Vector<uint32_t> &list)
{
  return list[list.size() - 1];
}

inline CornerPatchStyle patch_style(ChamferCornerStyle style)
{
  return style == ChamferCornerStyle::Square ? CornerPatchStyle::Square : CornerPatchStyle::Flat;
}

template <geom::CoordType C> class Planner {
public:
  Planner(const topo::Editor<C> &ed, const ChamferInput &input, Plan<C> &plan, ChamferResult &out, bool flat, double merge,
          const Plan<C> *first)
      : ed_(ed), k_(ed.complex()), in_(input), p_(plan), out_(out), flat_(flat), merge_(merge), first_(first),
        root_(chamfer_root(input.seed)), follow_(k_, input), skeleton_(k_)
  {
  }

  EditCode run()
  {
    for (const auto step : {&Planner::read, &Planner::solve, &Planner::check_lengths, &Planner::settle_choices,
                            &Planner::make_verts, &Planner::make_outlines, &Planner::check_ids})
    {
      if (const EditCode c = (this->*step)(); c != EditCode::Ok) {
        return c;
      }
    }
    return EditCode::Ok;
  }

  /** What chamfer_corners() does, instead of run(). */
  EditCode list_corners(ChamferCorners &out);

private:
  const topo::Editor<C> &ed_;
  const topo::Complex<C> &k_;
  const ChamferInput &in_;
  Plan<C> &p_;
  ChamferResult &out_;
  bool flat_; /* Automatic is Flat at all corners */
  double merge_;
  const Plan<C> *first_;
  PersistentId root_;
  Follow<C> follow_;
  topo::Skeleton<C> skeleton_; /* a face can have curved edges elsewhere */
  std::map<uint32_t, uint32_t> face_at_, chamfer_at_; /* row -> index in the plan */
  std::map<uint32_t, RingsAt> corners_at_;             /* by vertex row */
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> ring_at_; /* vertex and edge row -> index in Plan::corners */
  /* Faces that stay as they are, but count for the sides of a straight line. Their indices go on after those of
   * Plan::faces, and a face that chamfers can't be made on has NONE. */
  std::vector<PlanFace> others_;
  std::map<uint32_t, uint32_t> other_at_; /* by row */
  std::map<uint32_t, const CornerWayName *> chosen_; /* by the index in Plan::corners */

  double3 at(VertRef v) const
  {
    return geom::to_double3<C>(k_.pos(v));
  }
  VertRef other_end(EdgeRef e, VertRef v) const
  {
    const auto vs = k_.edge_verts(e);
    return vs[0] == v ? vs[1] : vs[0];
  }
  EditCode no(ChamferRefusal r, ElemKind kind, PersistentId id, const char *text, EditCode code = EditCode::BadArgument)
  {
    return refuse(out_, r, code, kind, id, text);
  }
  EditCode no_edge(ChamferRefusal r, EdgeRef e, const char *text, EditCode code = EditCode::BadArgument)
  {
    return no(r, ElemKind::Edge, k_.edge_id(e), text, code);
  }

  /* chamfer_read.cc: the edges, faces and corners of the plan, with all that is known without the solver */
  EditCode read();
  EditCode check_edge(EdgeRef e, bool can_be_rim);
  EditCode read_edges();
  EditCode check_material();
  EditCode read_faces();
  ChamferRefusal read_face(PlanFace &pf, double &off);
  EditCode check_sides();
  std::vector<EdgeRef> fan_of(VertRef v, EdgeRef e) const;
  PersistentId smallest_face(const std::vector<EdgeRef> &fan) const;
  void read_corner(VertRef v, PersistentId id);
  void read_ring(PlanCornerRing &r, EdgeRef any) const;
  EditCode read_rings();
  EditCode finish_chamfers();
  CornerMaterial material(std::span<const uint32_t> faces, const std::vector<bool> &turned) const;

  /* chamfer_line.cc: side A, and the two sides of the straight line that each edge belongs to */
  struct Line;
  EditCode read_lines();
  void follow_line(Line &line, VertRef v, double distance, std::set<uint32_t> &passed);
  void use_line(const Line &line);
  bool read_other_ring(PlanCornerRing &r, EdgeRef any);
  uint32_t other_face(FaceRef f);
  FaceRef usual_side_a(EdgeRef e) const;
  static void join_distances(std::vector<double *> &distances, double close);
  bool distances_cross(const PlanCornerRing &r) const;

  /* chamfer_solve.cc */
  double3 normal_in(const PlanCornerRing &r, size_t i) const;
  double3 edge_direction(const PlanCornerRing &r, const std::vector<double3> &normals, size_t i) const;
  bool straight_rim(const PlanCornerRing &r, double3 &line) const;
  void make_straight(const PlanCornerRing &r, std::vector<double3> &normals, std::vector<double3> &directions) const;
  ChamferCorner corner_of(const PlanCornerRing &r, double distance = 0) const;
  bool names_corner(const CornerWayName &name, const PlanCornerRing &r) const;
  EditCode read_choices();
  EditCode solve();
  EditCode solve_point(uint32_t ri);
  EditCode refuse_corner(const PlanCornerRing &r);
  /* The edge that is the shortest compared with what the corners at its ends take away from it. */
  struct Shortest {
    double scale = std::numeric_limits<double>::infinity(); /* the edge is just long enough for distances times this */
    PersistentId id;
    EdgeRef edge;
    VertRef ends[2];
    bool chamfered = false;
  };
  Shortest shortest() const;
  EditCode square_ends(const Shortest &s, bool &changed);
  EditCode check_lengths();
  EditCode settle_choices();

  /* chamfer_plan.cc */
  double from_chamfers(const PlanCornerRing &r, const CornerWay::Point &point, const double3 &x) const;
  bool in_place(const PlanCornerRing &r, const CornerWay &way, uint32_t point, const double3 &x) const;
  double along_edge(const PlanCornerRing &r, const CornerWay::Point &point, const double3 &along) const;
  EditCode place_points(PlanCornerRing &r, std::vector<geom::Point<C>> &places);
  bool patch_is_flat(const CornerWay &way, const std::vector<geom::Point<C>> &places) const;
  EditCode place_corner(PlanCornerRing &r, std::vector<geom::Point<C>> &places);
  EditCode make_verts();
  EditCode make_outlines();
  void make_patch(uint32_t ri);
  uint32_t followed(const PlanCornerRing &r, const CornerPlane &plane) const;
  EdgeRef between(const PlanCornerRing &r, uint32_t a, uint32_t b) const;
  EditCode check_ids();

  /* chamfer_corners.cc */
  void add_options(PlanCornerRing r, bool place, ChamferCorners::Corner &out);
  double largest_scale();

  /* A face of the plan, or one of others_. */
  const PlanFace &face_of(uint32_t i) const
  {
    return i < p_.faces.size() ? p_.faces[i] : others_[i - p_.faces.size()];
  }
  uint32_t face_index(FaceRef f) const
  {
    const auto it = face_at_.find(f.i);
    return it != face_at_.end() ? it->second : other_at_.at(f.i);
  }
  /* The ring of the fan at @p v that has the edge. Null if no edge of that fan is chamfered. */
  PlanCornerRing *ring_at(VertRef v, EdgeRef e)
  {
    const auto it = ring_at_.find({v.i, e.i});
    return it == ring_at_.end() ? nullptr : &p_.corners[it->second];
  }
  const PlanCornerRing *ring_at(VertRef v, EdgeRef e) const
  {
    return const_cast<Planner *>(this)->ring_at(v, e);
  }
  /* How far the end of an edge or of a contact line moves towards the other end. */
  static double moved(const PlanCornerRing &r, uint32_t point, const double3 &dir)
  {
    const double *p = r.way().points[point].at;
    return dot(double3(p[0], p[1], p[2]), dir);
  }
  /* The largest distance that rounding may leave a corner point off a plane before the planner moves the point. */
  double close_to(const PlanCornerRing &r) const
  {
    double most = 0;
    for (const int i : r.chamfer) {
      most = i >= 0 ? std::max({most, p_.chamfers[i].distance[0], p_.chamfers[i].distance[1]}) : most;
    }
    const double size = largest_of(at(r.vert)) + most;
    return std::is_same_v<C, geom::Lattice> ? 2 : std::max(8 * step_at<C>(size), 1e-9 * size);
  }
  static bool is_on(const CornerWay::Point &point, PersistentId id, CornerPlaneKind kind)
  {
    return std::find(point.planes.begin(), point.planes.end(), CornerPlane{id, kind}) != point.planes.end();
  }
  static size_t slot(const PlanCornerRing &r, EdgeRef e)
  {
    return size_t(std::find(r.edges.begin(), r.edges.end(), e) - r.edges.begin());
  }
  /* The points of @p list, in the order that is seen from the back of the ring if @p turned. */
  template <typename Fn> static void each_point(const PlanCornerRing &r, const auto &list, bool turned, const Fn &fn)
  {
    for (int i = 0; i < int(list.size()); i++) {
      fn(PlanVert{true, r.first_vert + list[turned ? int(list.size()) - 1 - i : i]});
    }
  }
};

} // namespace ubertopo::ops::chamfer_detail
