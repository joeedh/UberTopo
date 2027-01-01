#include "ubertopo/gen/road/place/place_corridor.h"

#include "ubertopo/gen/road/place/placing.h"

#include <cmath>

namespace ubertopo::road {

using curves::attr::PoolRef;
using proc::append;
using proc::append_float;
using shape::BodyParts;

constexpr const char *kNumberColumn = "number";

/* Metres, to the centimetre. */
static void append_height(string &out, double steps)
{
  append_float(out, std::round(steps / terrain::kSteps * 100) / 100);
}

/* A strip is highest and lowest at its borders. Between two places the height changes far less than the metre that the
 * road has to stay above the bottom. */
static bool check_depth(const Corridor &c, double bottom, string &why)
{
  const Vector<Gap> gaps = c.gaps();
  double lowest = INFINITY, at = 0;
  for (const Border &border : c.borders) {
    const int count = std::max(int(std::ceil((border.leave - border.enter) / terrain::kSteps)), 1);
    for (int i = 0; i <= count; i++) {
      const double s = border.enter + (border.leave - border.enter) * (double(i) / count);
      if (std::any_of(gaps.begin(), gaps.end(), [&](const Gap &gap) { return gap.holds(s, s); })) {
        continue;
      }
      const double height = border.height.eval(s);
      at = height < lowest ? s : at;
      lowest = std::min(lowest, height);
    }
  }
  if (lowest >= bottom + kLeastDepth * terrain::kSteps) {
    return true;
  }
  why = "the road goes down to ";
  append_height(why, lowest);
  append(why, " m, ");
  append_float(why, std::round(c.distance(at) * 100) / 100);
  append(why, " m along its curve, and the bottom of the ground is at ");
  append_height(why, bottom);
  append(why, " m. There has to be at least 1 m between them, so terrain.body needs a larger `depth`");
  return false;
}

/* ---- The new body ---- */

uint32_t Placing::keep_vertex(uint32_t old)
{
  uint32_t &out = new_vertex_[int(old)];
  if (out == kNew) {
    out = uint32_t(parts_.vertices.size());
    parts_.vertices.append(ground_.parts.vertices[int(old)]);
  }
  return out;
}

/* Takes over what the ground says about the edge between two of its vertices, if it says something. */
void Placing::keep_edge(uint32_t from, uint32_t to)
{
  const uint32_t *place = old_edges_.lookup_ptr(either_key(from, to));
  if (!place || has_edge_[int(*place)]) {
    return;
  }
  has_edge_[int(*place)] = 1;
  BodyParts::Edge edge = ground_.parts.edges[int(*place)];
  edge.from = keep_vertex(edge.from);
  edge.to = keep_vertex(edge.to);
  parts_.edges.append(edge);
}

void Placing::close_loop()
{
  parts_.loop_sizes.append(uint32_t(parts_.corners.size()) - loop_start_);
  loop_start_ = uint32_t(parts_.corners.size());
  loops_++;
}

void Placing::add_face(BodyParts::Face face, std::string_view face_class, std::string_view material, int old)
{
  if (loop_start_ < parts_.corners.size()) {
    close_loop();
  }
  face.name = classes_.number(face_class);
  face.material = materials_.number(material);
  face.loops = loops_;
  loops_ = 0;
  parts_.faces.append(face);
  old_face_.append(old);
}

void Placing::keep_face(uint32_t old)
{
  const BodyParts &from = ground_.parts;
  const BodyParts::Face &face = from.faces[int(old)];
  add_face(face, view(from.classes[int(face.name)]), view(from.materials[int(face.material)]), int(old));
}

void Placing::add_made(PlacedFace made, PoolRef surface)
{
  BodyParts::Face face;
  face.id = made.id;
  face.side[1] = ground_.faces.space;
  face.draw_key = made.draw_key;
  face.surface = surface;
  add_face(face, view(made.face_class), view(made.material), -1);
  out_.faces.append(std::move(made));
}

void Placing::add_blocks(const OpenGround &open)
{
  for (int b = 0; b < int(open.stays.size()); b++) {
    if (!open.stays[b]) {
      continue;
    }
    const uint32_t face = ground_.faces.blocks[b], first = ground_.first[int(face)];
    for (uint32_t i = 0; i < 4; i++) {
      const uint32_t from = ground_.parts.corners[int(first + i)], to = ground_.parts.corners[int(first + (i + 1) % 4)];
      keep_edge(from, to);
      add_corner(keep_vertex(from));
    }
    keep_face(face);
  }
}

/* ---- The road ---- */

PlacedFace Placing::face_of(int strip, const char *slope, const char *lane, const Station &station)
{
  const bool is_slope = c_.is_slope(strip);
  const char *what = is_slope ? slope : lane;
  PlacedFace out;
  out.key = is_slope ? string(kSideNames[strip == 0 ? kRight : kLeft]) : c_.lanes[strip - 1].key;
  out.id = ids_.make({what, &station, view(out.key)});
  out.draw_key = ident::derive(ident::tag::ProcDraw, what, int(station.kind), view(station.key), station.number,
                               view(out.key));
  return out;
}

void Placing::add_pieces()
{
  Vector<Step> steps;
  for (int piece = 0; piece < net_.pieces(); piece++) {
    if (c_.is_open(piece)) {
      continue;
    }
    const Station &station = net_.begin_of(piece);
    for (int strip = 0; strip < c_.strips(); strip++) {
      PlacedFace made = face_of(strip, "slope", "lane", station);
      const bool slope = c_.is_slope(strip);
      made.kind = slope ? PlacedFace::Kind::Slope : PlacedFace::Kind::Lane;
      made.face_class = slope ? string(kSlopeClass) : c_.lanes[strip - 1].lane_class;
      made.material = slope ? c_.slope_material : c_.lanes[strip - 1].material;
      made.number = piece;
      const double begin = std::min(c_.borders[strip].enter, c_.borders[strip + 1].enter);
      made.distance = c_.distance(piece == 0 ? begin : station.at);
      steps.clear();
      net_.round_piece(piece, strip, steps);
      for (const Step &step : steps) {
        add_corner(step.vertex, step.line);
      }
      add_made(std::move(made), net_.curves().surface(c_, strip));
    }
  }
}

/* ---- Below ---- */

/* The sides get the edges that only one face on top has. They have to go once round the tile, from corner to corner. */
bool Placing::add_sides(string &why)
{
  why = "the faces on top don't end at the edge of the tile";
  Map<uint64_t, uint8_t> edges;
  edges.reserve(parts_.corners.size());
  int corner = 0;
  const auto each_edge = [&](const auto &f) {
    corner = 0;
    for (const uint32_t size : parts_.loop_sizes) {
      for (int i = 0; i < int(size); i++) {
        f(parts_.corners[corner + i], parts_.corners[corner + (i + 1) % int(size)]);
      }
      corner += int(size);
    }
  };
  bool good = true;
  each_edge([&](uint32_t a, uint32_t b) { good = edges.add(key(a, b), uint8_t(1)) && good; });
  Map<uint32_t, uint32_t> next;
  uint32_t corners[terrain::kSides] = {kNew, kNew, kNew, kNew};
  int count = 0;
  each_edge([&](uint32_t a, uint32_t b) {
    if (edges.lookup_ptr(key(b, a))) {
      return;
    }
    good = next.add(a, b) && good;
    count++;
    for (int side = 0; side < terrain::kSides; side++) {
      const Place p = place(a), q = edge_.corner(side);
      corners[side] = p.x == q.x && p.y == q.y ? a : corners[side];
    }
  });
  uint32_t low[terrain::kSides];
  for (int side = 0; side < terrain::kSides; side++) {
    good = good && corners[side] != kNew;
    low[side] = keep_vertex(ground_.faces.low[side]);
  }
  for (int side = 0; side < terrain::kSides && good; side++) {
    const int other = (side + 1) % terrain::kSides;
    const Place start = edge_.corner(side), stop = edge_.corner(other);
    const bool along_x = start.y == stop.y;
    const double way = along_x ? stop.x - start.x : stop.y - start.y;
    Vector<uint32_t> upper;
    double before = -1;
    for (uint32_t at = corners[side]; good;) {
      upper.append(at);
      const Place p = place(at);
      const double part = (along_x ? p.x - start.x : p.y - start.y) / way;
      good = (along_x ? p.y == start.y : p.x == start.x) && part > before;
      before = part;
      if (at == corners[other]) {
        break;
      }
      const uint32_t *to = next.lookup_ptr(at);
      good = good && to;
      at = to ? *to : at;
      count--;
    }
    Vector<uint32_t> loop;
    terrain::append_side(side, low, upper, loop);
    for (const uint32_t vertex : loop) {
      add_corner(vertex);
    }
    keep_face(ground_.faces.sides[side]);
  }
  if (!good || count != 0) {
    return false;
  }
  const uint32_t bottom = ground_.faces.bottom;
  for (uint32_t c = ground_.first[int(bottom)]; c < ground_.first[int(bottom) + 1]; c++) {
    add_corner(keep_vertex(ground_.parts.corners[int(c)]));
  }
  keep_face(bottom);
  why = string();
  return true;
}

/* Twice the area of all faces on top, seen from above, has to be twice that of the tile. The sums of single faces can
 * go beyond 64 bits only if something is wrong, and what is left is right again in the end. */
bool Placing::check_area(string &why) const
{
  uint64_t sum = 0;
  int corner = 0;
  for (const uint32_t size : parts_.loop_sizes) {
    for (int i = 0; i < int(size); i++) {
      const auto &a = parts_.vertices[int(parts_.corners[corner + i])].at;
      const auto &b = parts_.vertices[int(parts_.corners[corner + (i + 1) % int(size)])].at;
      sum += uint64_t(int64_t(a[0].raw)) * uint64_t(int64_t(b[1].raw)) -
             uint64_t(int64_t(a[1].raw)) * uint64_t(int64_t(b[0].raw));
    }
    corner += int(size);
  }
  const uint64_t wanted = 8 * uint64_t(ground_.half_x) * uint64_t(ground_.half_y);
  if (sum == wanted) {
    return true;
  }
  why = "the faces on top don't have the area of the tile. Seen from above, they have ";
  append_float(why, double(int64_t(sum - wanted)) / 2 / (terrain::kSteps * terrain::kSteps));
  append(why, " m2 too much");
  return false;
}

/* ---- Columns ---- */

bool Placing::add_columns(string &why)
{
  const int count = int(parts_.faces.size());
  for (const BodyParts::Column &column : ground_.parts.columns) {
    if (view(column.name) == kNumberColumn) {
      continue;
    }
    const proc::CellType type = column.cells->type();
    proc::CellsBuilder cells(type, count);
    for (const int old : old_face_) {
      switch (type) {
      case proc::CellType::Bool:
        cells.add_bool(old >= 0 && column.cells->boolean(old));
        break;
      case proc::CellType::Int:
        cells.add_int(old >= 0 ? column.cells->whole(old) : 0);
        break;
      default:
        cells.add_float(old >= 0 ? column.cells->number(old) : 0);
        break;
      }
    }
    parts_.columns.append(BodyParts::Column{column.name, cells.finish(why)});
  }
  proc::CellsBuilder numbers(proc::CellType::Int, count);
  for (int i = 0; i < count; i++) {
    const int made = i - out_.first_face;
    numbers.add_int(old_face_[i] < 0 ? out_.faces[made].number : -1);
  }
  parts_.columns.append(BodyParts::Column{kNumberColumn, numbers.finish(why)});
  std::sort(parts_.columns.begin(), parts_.columns.end(),
            [](const BodyParts::Column &a, const BodyParts::Column &b) { return view(a.name) < view(b.name); });
  return std::all_of(parts_.columns.begin(), parts_.columns.end(),
                     [](const BodyParts::Column &column) { return bool(column.cells); });
}

bool Placing::run(string &why)
{
  const BodyParts &from = ground_.parts;
  parts_.geometry = std::move(ground_.parts.geometry);
  parts_.skeleton_tolerance = from.skeleton_tolerance;
  parts_.edge_tolerance = from.edge_tolerance;
  parts_.inside = from.inside;
  new_vertex_.resize(from.vertices.size());
  std::fill(new_vertex_.begin(), new_vertex_.end(), kNew);
  has_edge_.resize(from.edges.size());
  std::fill(has_edge_.begin(), has_edge_.end(), uint8_t(0));
  old_edges_.reserve(from.edges.size());
  for (uint32_t i = 0; i < from.edges.size(); i++) {
    old_edges_.add(either_key(from.edges[int(i)].from, from.edges[int(i)].to), i);
  }
  Vector<OutlinePiece> outline;
  OpenGround open;
  if (!net_.build(why)) {
    return false;
  }
  if (!net_.outline(outline)) {
    why = "the foot of a slope can't be followed";
    return false;
  }
  if (!open_ground(ground_, outline, open, why)) {
    return false;
  }
  add_blocks(open);
  out_.first_face = int(parts_.faces.size());
  add_pieces();
  const bool closed = c_.has_gaps() ? add_walls(why) && close_around_gaps(open, why) :
                                      close_side(open, kRight, why) && close_side(open, kLeft, why);
  if (!closed || !check_area(why) || !add_sides(why)) {
    return false;
  }
  const Vector<uint32_t> classes = classes_.sort(parts_.classes), materials = materials_.sort(parts_.materials);
  for (BodyParts::Face &face : parts_.faces) {
    face.name = classes[int(face.name)];
    face.material = materials[int(face.material)];
  }
  return add_columns(why);
}

int64_t count_ids(const Corridor &c)
{
  int64_t cuts = 0;
  for (const Vector<Cut> &end : c.cuts) {
    for (const Cut &cut : end) {
      cuts += int64_t(cut.points.size());
    }
  }
  /* for the walls at both ends of a gap: their lower corners and their faces */
  const int64_t walls = 4 * int64_t(c.gaps().size()) * int64_t(c.borders.size());
  return cuts + walls + (int64_t(c.stations.size()) + 2) * 2 * (int64_t(c.borders.size()) + 1);
}

bool place_corridor(Ground ground, const Corridor &corridor, PlaceIds &ids, PlacedRoad &out, string &why)
{
  return check_depth(corridor, ground.bottom, why) && Placing(ground, corridor, ids, out).run(why);
}

} // namespace ubertopo::road
