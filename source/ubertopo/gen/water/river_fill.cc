/* What a river covers. */

#include "ubertopo/gen/water/river_fill.h"

#include "ubertopo/gen/water/fill.h"
#include "ubertopo/gen/water/fine_grid.h"
#include "ubertopo/gen/water/joined.h"
#include "ubertopo/gen/water/river_gaps.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::water {

using terrain::kSteps;

/* A line may rise this much over all of its length, in metres. */
constexpr double kMostRise = 0.001;
/* The line is looked at in steps of at most this many metres, and at least twice in each gap of the fine grid. */
constexpr double kStation = 0.5;

namespace {

class RiverFiller {
public:
  RiverFiller(const terrain::Terrain &terrain, const Water *before, const RiverLine &line, terrain::Crossing part,
              double reach, RiverMade &out, RiverFault &fault)
      : terrain_(terrain), field_(terrain.field()), before_(before), line_(line), part_(part), reach_(reach), out_(out),
        fault_(fault), gap_(field_.h / kSteps / kFine), rows_((terrain.rows() - 1) * kFine + 1),
        columns_((terrain.columns() - 1) * kFine + 1), first_(terrain.margin() * kFine)
  {
  }

  bool fill()
  {
    if (before_) {
      out_.marks = before_->marks();
      own_ = int(before_->sources().size()) + 1;
    }
    else {
      out_.marks.reserve_exact(size_t(rows_) * size_t(columns_));
      out_.marks.resize(size_t(rows_) * size_t(columns_));
      std::fill(out_.marks.begin(), out_.marks.end(), uint16_t(0));
    }
    return find_stations() && find_mouth() && set_heights() && flood() && check_mouth() && check_jumps() &&
           finish_surface() && settle() && check_gaps() && find_widest();
  }

private:
  using Kind = RiverFault::Kind;
  struct Station {
    double x = 0, y = 0, ux = 0, uy = 0, along = 0;
    /* of the line */
    double height = 0;
  };
  /* A node that the river covers. */
  struct Taken {
    int node = 0;
    RiverPlace place;
  };

  bool fail(Kind kind, double x, double y, double height = 0, double other = 0, int source = 0)
  {
    fault_.kind = kind;
    fault_.x = x;
    fault_.y = y;
    fault_.height = height;
    fault_.other = other;
    fault_.source = source;
    return false;
  }
  double x_of(int node) const
  {
    return field_.x0 / kSteps + node % columns_ * gap_;
  }
  double y_of(int node) const
  {
    return field_.y0 / kSteps + node / columns_ * gap_;
  }
  /* Inside the tile, and not on its edge. */
  bool is_inside(int node) const
  {
    const int row = node / columns_, column = node % columns_;
    return row > first_ && column > first_ && row < rows_ - 1 - first_ && column < columns_ - 1 - first_;
  }
  /* The south-western node of the fine cell with a place. */
  int cell_at(double x, double y) const
  {
    const auto at = [&](double place, double origin, int count) {
      return int(std::clamp(std::floor((place - origin / kSteps) / gap_), 0.0, double(count - 2)));
    };
    return at(y, field_.y0, rows_) * columns_ + at(x, field_.x0, columns_);
  }
  template <typename Visit> void each_corner(int cell, Visit &&visit) const
  {
    for (const int node : {cell, cell + 1, cell + columns_, cell + columns_ + 1}) {
      visit(node);
    }
  }
  template <typename Visit> void each_beside(int node, Visit &&visit) const
  {
    const int row = node / columns_, column = node % columns_;
    if (row > 0) {
      visit(node - columns_);
    }
    if (column > 0) {
      visit(node - 1);
    }
    if (column + 1 < columns_) {
      visit(node + 1);
    }
    if (row + 1 < rows_) {
      visit(node + columns_);
    }
  }
  WaterKind kind_of(int mark) const
  {
    return mark == own_ ? WaterKind::River : before_->sources()[mark - 1].kind;
  }

  /* ---- The line ---- */

  bool find_stations()
  {
    const double length = part_.leave - part_.enter, step = std::min(gap_ / 2, kStation);
    const int count = std::max(int(std::ceil(length / step)), 1);
    double least = HUGE_VAL;
    for (int i = 0; i <= count; i++) {
      const double at = i == count ? part_.leave : part_.enter + length * i / count;
      const proc::Frame frame = line_.along().at_distance(at);
      const proc::FrameMatrix m = proc::matrix_of(frame);
      if (frame.at[2] > least + kMostRise) {
        return fail(Kind::Rises, frame.at[0], frame.at[1], frame.at[2], least);
      }
      least = std::min(least, frame.at[2]);
      stations_.append(Station{frame.at[0], frame.at[1], m.m[0][0], m.m[1][0], at, frame.at[2]});
    }
    return true;
  }

  /* Whether the lake goes on for more than `reach` on one side of the line. */
  bool is_open(const Station &station) const
  {
    const auto is_lake = [&](double x, double y) {
      const double column = std::floor((x - field_.x0 / kSteps) / gap_ + 0.5);
      const double row = std::floor((y - field_.y0 / kSteps) / gap_ + 0.5);
      return column < 0 || row < 0 || column >= columns_ || row >= rows_ ||
             out_.marks[int(row) * columns_ + int(column)] == mouth_;
    };
    if (!is_lake(station.x, station.y)) {
      return false;
    }
    const int count = int(std::ceil(reach_ / gap_));
    for (const double side : {gap_, -gap_}) {
      int k = 1;
      while (k <= count && is_lake(station.x - k * side * station.uy, station.y + k * side * station.ux)) {
        k++;
      }
      if (k > count) {
        return true;
      }
    }
    return false;
  }

  /* The lake at the end of the line, and from where its level counts. */
  bool find_mouth()
  {
    const Station &start = stations_[0], &end = stations_.last();
    const terrain::HalfTile half = terrain::half_tile(terrain_);
    int first = 0;
    if (before_) {
      each_corner(cell_at(start.x, start.y), [&](int node) { first = first ? first : out_.marks[node]; });
      each_corner(cell_at(end.x, end.y), [&](int node) { mouth_ = mouth_ ? mouth_ : out_.marks[node]; });
    }
    if (mouth_ && kind_of(mouth_) == WaterKind::River) {
      return fail(Kind::EndsInRiver, end.x, end.y, 0, 0, mouth_);
    }
    if (first && first != mouth_) {
      return fail(Kind::BeginsInWater, start.x, start.y, 0, 0, first);
    }
    if (!mouth_) {
      const bool inside = std::fabs(end.x) < half.x * (1 - 0x1p-40) && std::fabs(end.y) < half.y * (1 - 0x1p-40);
      return !inside || fail(Kind::EndsOnLand, end.x, end.y);
    }
    level_ = before_->sources()[mouth_ - 1].level * kSteps;
    int stop = 0;
    while (stop + 1 < int(stations_.size()) && stations_[stop].height * kSteps > level_ && !is_open(stations_[stop])) {
      stop++;
    }
    const Station &at = stations_[stop];
    if (stop == 0) {
      return fail(Kind::BeginsInWater, at.x, at.y, at.height, level_ / kSteps, mouth_);
    }
    stop_ = at.along;
    step_ = std::max(at.height - level_ / kSteps, 0.0);
    /* where a slope ends in a level, the smooth surface is up to 0.13 of the fall over one gap away from both */
    const double before = line_.along().at_distance(std::max(stop_ - kFine * gap_, 0.0)).at[2];
    turn_ = 0.15 * std::max(before - at.height, 0.0);
    return step_ <= kMostStep || fail(Kind::Step, at.x, at.y, at.height, level_ / kSteps, mouth_);
  }

  /* Of the river's surface, in steps. */
  double height_of(double along, double height) const
  {
    return !mouth_ ? height * kSteps : along >= stop_ ? level_ : std::max(height * kSteps, level_);
  }

  bool set_heights()
  {
    const int count = int(field_.nx * field_.ny);
    Vector<double> relative;
    relative.reserve_exact(size_t(count));
    samples_.reserve_exact(size_t(count));
    for (int i = 0; i < count; i++) {
      const int node = i / int(field_.nx) * kFine * columns_ + i % int(field_.nx) * kFine;
      const RiverPlace place = line_.nearest(x_of(node), y_of(node));
      samples_.append(place.found() ? height_of(place.along, place.height) : HUGE_VAL);
      relative.append(place.found() ? field_.z[i] - samples_[i] : 0.0);
    }
    return make_relative(std::move(relative));
  }

  /* The ground as heights above the water, and those of the nodes. The sizes are those of the terrain, so there is no
   * reason to refuse it. */
  bool make_relative(Vector<double> relative)
  {
    curves::Heightfield::make(field_.x0, field_.y0, field_.h, field_.nx, field_.ny, std::move(relative), relative_);
    above_ = FineGround(relative_).heights();
    return true;
  }
  bool is_wet(int node) const
  {
    return above_[node] < -kWetBelow;
  }

  /* ---- The water ---- */

  /* Where the river can go on from a node: 1 if it covers this one now, -1 if it would get too far, else 0. */
  int take(int node, int &met)
  {
    const int mark = out_.marks[node];
    if (mark == own_ || !is_wet(node)) {
      return 0;
    }
    const RiverPlace place = line_.nearest(x_of(node), y_of(node));
    if (mark && mark != mouth_) {
      met = met < 0 ? node : std::min(met, node);
      return 0;
    }
    if (mouth_ && place.found() && place.along >= stop_) {
      return 0;
    }
    if (!(place.square <= reach_ * reach_)) {
      return mark || !is_inside(node) ? 0 : -1;
    }
    out_.marks[node] = uint16_t(own_);
    taken_.append(Taken{node, place});
    return 1;
  }

  bool flood()
  {
    const curves::HeightfieldView above(&relative_);
    int met = -1;
    bool too_far = false;
    for (const Station &station : stations_) {
      if (mouth_ && station.along >= stop_) {
        break;
      }
      const double depth = -above.height(station.x * kSteps, station.y * kSteps);
      if (!(depth > kWetBelow)) {
        return fail(Kind::Dry, station.x, station.y, station.height, station.height - depth / kSteps);
      }
      bool any = false;
      each_corner(cell_at(station.x, station.y), [&](int node) {
        any = any || is_wet(node);
        take(node, met);
      });
      if (!any) {
        return fail(Kind::Narrow, station.x, station.y);
      }
    }
    seeds_ = int(taken_.size());
    for (int i = 0; i < int(taken_.size()); i++) {
      const int node = taken_[i].node;
      each_beside(node, [&](int next) { too_far = take(next, met) < 0 || too_far; });
    }
    if (met >= 0) {
      return fail(Kind::Meets, x_of(met), y_of(met), 0, 0, out_.marks[met]);
    }
    return !too_far || find_way_out();
  }

  /* The way on which the water gets too far and stays as deep as it can. Where it is shallowest there, the water has to
   * be lower. */
  bool find_way_out()
  {
    struct Entry {
      double depth = 0;
      int node = 0, shallowest = 0;
    };
    const auto later = [](const Entry &a, const Entry &b) {
      return a.depth != b.depth ? a.depth < b.depth : a.node > b.node;
    };
    Vector<uint8_t> seen;
    seen.reserve_exact(above_.size());
    seen.resize(above_.size());
    std::fill(seen.begin(), seen.end(), uint8_t(0));
    Vector<Entry> heap;
    for (int i = 0; i < seeds_; i++) {
      heap.append(Entry{-above_[taken_[i].node], taken_[i].node, taken_[i].node});
      seen[taken_[i].node] = 1;
    }
    std::make_heap(heap.data(), heap.data() + heap.size(), later);
    while (heap.size() > 0) {
      std::pop_heap(heap.data(), heap.data() + heap.size(), later);
      const Entry entry = heap.pop_back();
      if (out_.marks[entry.node] != own_) {
        const double x = x_of(entry.shallowest), y = y_of(entry.shallowest);
        fault_.left = line_.nearest(x, y).left;
        /* a little more, as a surface that is moved goes through other roundings */
        return fail(Kind::TooFar, x, y, (std::floor(entry.depth / kSteps * 100) + 1) / 100);
      }
      each_beside(entry.node, [&](int next) {
        const int mark = out_.marks[next];
        if (seen[next] || !is_wet(next) || (mark != own_ && (mark || !is_inside(next)))) {
          return;
        }
        if (mark != own_ && line_.nearest(x_of(next), y_of(next)).square <= reach_ * reach_) {
          return; /* beyond the end */
        }
        seen[next] = 1;
        const bool lower = -above_[next] < entry.depth;
        heap.append(Entry{lower ? -above_[next] : entry.depth, next, lower ? next : entry.shallowest});
        std::push_heap(heap.data(), heap.data() + heap.size(), later);
      });
    }
    return true;
  }

  /* The river and its lake have to touch, and the line has to lie in one of the two up to its end. */
  bool check_mouth()
  {
    std::sort(taken_.begin(), taken_.end(), [](const Taken &a, const Taken &b) { return a.node < b.node; });
    if (!mouth_) {
      return true;
    }
    const curves::HeightfieldView ground(&field_);
    for (const Station &station : stations_) {
      if (station.along < stop_) {
        continue;
      }
      bool any = false;
      each_corner(cell_at(station.x, station.y),
                  [&](int node) { any = any || out_.marks[node] == mouth_ || out_.marks[node] == own_; });
      if (!any) {
        return fail(Kind::NotJoined, station.x, station.y,
                    ground.height(station.x * kSteps, station.y * kSteps) / kSteps, level_ / kSteps, mouth_);
      }
    }
    for (const Taken &taken : taken_) {
      const double height = height_of(taken.place.along, taken.place.height);
      bool beside = false;
      each_beside(taken.node, [&](int next) { beside = beside || out_.marks[next] == mouth_; });
      if (beside && height - level_ > kMostStep * kSteps * (1 + 0x1p-20)) {
        return fail(Kind::Step, x_of(taken.node), y_of(taken.node), height / kSteps, level_ / kSteps, mouth_);
      }
    }
    return true;
  }

  /* In a tight bend the nearest place of the line jumps from one arm to the other, and the surface bends there. */
  bool check_jumps()
  {
    curves::Heightfield water;
    {
      Vector<double> heights;
      heights.reserve_exact(samples_.size());
      for (const double height : samples_) {
        heights.append(height == HUGE_VAL ? 0.0 : height);
      }
      curves::Heightfield::make(field_.x0, field_.y0, field_.h, field_.nx, field_.ny, std::move(heights), water);
    }
    const curves::HeightfieldView surface(&water);
    const double near = 4 * kFine * gap_;
    double most = 0;
    int worst = -1;
    const auto look = [&](const Taken &taken, double off) {
      const bool at_step = mouth_ && std::fabs(taken.place.along - stop_) < near;
      off = std::fabs(off) / kSteps - (at_step ? step_ + turn_ : 0);
      if (off > most) {
        most = off;
        worst = taken.node;
      }
    };
    for (int i = 0; i < int(taken_.size()); i++) {
      const Taken &taken = taken_[i];
      const double own = height_of(taken.place.along, taken.place.height);
      look(taken, surface.height(x_of(taken.node) * kSteps, y_of(taken.node) * kSteps) - own);
      for (const int next : {taken.node % columns_ + 1 < columns_ ? taken.node + 1 : -1, taken.node + columns_}) {
        const Taken *found = find(next);
        if (found && std::fabs(found->place.along - taken.place.along) > 4 * gap_) {
          look(taken, height_of(found->place.along, found->place.height) - own);
        }
      }
    }
    return most <= kMostJump || fail(Kind::Jumps, x_of(worst), y_of(worst), most);
  }
  const Taken *find(int node) const
  {
    const Taken *end = taken_.data() + taken_.size();
    const Taken *found = std::lower_bound(taken_.data(), end, node, [](const Taken &a, int b) { return a.node < b; });
    return found != end && found->node == node ? found : nullptr;
  }

  /* ---- The surface ---- */

  Vector<WaterSource> sources() const
  {
    Vector<WaterSource> out;
    if (before_) {
      out = before_->sources();
    }
    out.append(WaterSource{proc::PersistentId(), string(), WaterKind::River, 0});
    return out;
  }

  /* Each sample has the height of the nearest water. One of a surface that falls comes before the lakes with one level,
   * up to four gaps between samples away: those lakes don't need the samples. */
  bool finish_surface()
  {
    joined_ = joined_waters(sources(), out_.marks, columns_);
    Vector<uint16_t> falling;
    falling.reserve_exact(out_.marks.size());
    bool several = false;
    for (const uint16_t mark : out_.marks) {
      const bool is_level = mark && joined_.is_level[mark - 1];
      several = several || is_level;
      falling.append(is_level ? uint16_t(0) : mark);
    }
    const Vector<int> close = nearest_wet_nodes(falling, rows_, columns_);
    const Vector<int> all = several ? nearest_wet_nodes(out_.marks, rows_, columns_) : close;
    const JoinedWaters was =
        before_ ? joined_waters(before_->sources(), before_->marks(), columns_) : JoinedWaters();
    Vector<double> relative;
    relative.reserve_exact(samples_.size());
    out_.heights.reserve_exact(samples_.size());
    for (int i = 0; i < int(samples_.size()); i++) {
      const int row = i / int(field_.nx) * kFine, column = i % int(field_.nx) * kFine;
      const int64_t r = close[i] / columns_ - row, c = close[i] % columns_ - column;
      const int node = r * r + c * c <= 16 * kFine * kFine ? close[i] : all[i], mark = out_.marks[node];
      double height = samples_[i];
      if (mark != own_) {
        height = was.is_level[mark - 1] ? before_->sources()[mark - 1].level * kSteps : before_->surface().z[i];
      }
      else if (height == HUGE_VAL) {
        const RiverPlace place = line_.nearest(x_of(node), y_of(node));
        height = height_of(place.along, place.height);
      }
      out_.heights.append(height + 0.0); /* no -0 */
      relative.append(field_.z[i] - out_.heights[i]);
    }
    return make_relative(std::move(relative));
  }

  /* Near its lake the river has a slightly different surface now, and so has the lake. A few nodes at the shore can
   * change sides. */
  bool settle()
  {
    Vector<int> open;
    for (int node = 0; node < int(out_.marks.size()); node++) {
      uint16_t &mark = out_.marks[node];
      if (mark && (mark == own_ || mark == mouth_)) {
        if (is_wet(node)) {
          open.append(node);
        }
        else {
          mark = 0;
        }
      }
    }
    int far = -1;
    for (int i = 0; i < int(open.size()); i++) {
      const uint16_t mark = out_.marks[open[i]];
      each_beside(open[i], [&](int next) {
        if (out_.marks[next] || !is_wet(next)) {
          return;
        }
        if (mark == own_ && !(line_.nearest(x_of(next), y_of(next)).square <= reach_ * reach_)) {
          far = is_inside(next) ? next : far;
          return;
        }
        out_.marks[next] = mark;
        open.append(next);
      });
    }
    if (far >= 0) {
      fault_.left = line_.nearest(x_of(far), y_of(far)).left;
      return fail(Kind::TooFar, x_of(far), y_of(far), (std::floor(-above_[far] / kSteps * 100) + 1) / 100);
    }
    const JoinedWaters now = joined_waters(sources(), out_.marks, columns_);
    const auto &contacts = now.contacts;
    const bool same = contacts.size() == joined_.contacts.size() &&
                      std::equal(contacts.begin(), contacts.end(), joined_.contacts.begin());
    const Station &end = stations_.last();
    if (mouth_ && std::find(out_.marks.begin(), out_.marks.end(), uint16_t(mouth_)) == out_.marks.end()) {
      return fail(Kind::LakeGone, end.x, end.y, 0, 0, mouth_);
    }
    const bool touches = !mouth_ || (contacts.size() > 0 && contacts[int(contacts.size()) - 1].river == own_);
    return (same && touches) || fail(Kind::NotJoined, end.x, end.y, level_ / kSteps, level_ / kSteps, mouth_);
  }

  bool check_gaps()
  {
    CloseWaters close;
    if (!find_close_waters(sources(), joined_, out_.marks, columns_, close)) {
      return true;
    }
    fault_.own = close.falling;
    return fail(Kind::TooClose, x_of(close.node), y_of(close.node), close.gaps * gap_, close.needed * gap_, close.other);
  }

  /* From the shores on both sides of each stretch of the line that is as long as a gap between samples. A shore is
   * between a wet node and a dry one beside it, where a straight line through the ground's heights meets the water. */
  bool find_widest()
  {
    const double stretch = kFine * gap_, length = line_.along().length();
    struct Width {
      double left = 0, right = 0;
    };
    Vector<Width> widths;
    widths.resize(size_t(length / stretch) + 1);
    std::fill(widths.begin(), widths.end(), Width());
    const auto look = [&](double x, double y) {
      const RiverPlace place = line_.nearest(x, y);
      if (place.found() && place.along > 0 && place.along < length) {
        Width &width = widths[int(place.along / stretch)];
        double &side = place.left ? width.left : width.right;
        side = std::max(side, std::sqrt(place.square));
        out_.widest = std::max(out_.widest, width.left + width.right);
      }
    };
    for (const Taken &taken : taken_) {
      const int node = taken.node;
      if (out_.marks[node] != own_ || !is_inside(node)) {
        continue;
      }
      const double x = x_of(node), y = y_of(node);
      look(x, y);
      each_beside(node, [&](int next) {
        if (!out_.marks[next] && above_[next] > above_[node]) {
          const double part = std::min(above_[node] / (above_[node] - above_[next]), 1.0);
          look(x + part * (x_of(next) - x), y + part * (y_of(next) - y));
        }
      });
    }
    return true;
  }

  const terrain::Terrain &terrain_;
  const curves::Heightfield &field_;
  const Water *before_;
  const RiverLine &line_;
  const terrain::Crossing part_;
  const double reach_;
  RiverMade &out_;
  RiverFault &fault_;
  /* the fine grid, with the gap in metres, and the first row and column of the tile */
  double gap_;
  int rows_, columns_, first_;

  Vector<Station> stations_;
  /* marks: that of the river, and that of the lake at its end or 0 */
  int own_ = 1, mouth_ = 0;
  /* of the lake, in steps; from where on the line it counts; and how far the river falls there, in metres, and how much
   * more its smooth surface can be off */
  double level_ = 0, stop_ = HUGE_VAL, step_ = 0, turn_ = 0;
  /* by sample: the height of the river, or HUGE_VAL far from it */
  Vector<double> samples_;
  curves::Heightfield relative_;
  Vector<double> above_;
  /* the nodes of the river, of which the first ones are those at the line until they are sorted */
  Vector<Taken> taken_;
  int seeds_ = 0;
  JoinedWaters joined_;
};

} // namespace

bool fill_river(const terrain::Terrain &terrain, const Water *before, const RiverLine &line, terrain::Crossing part,
                double reach, RiverMade &out, RiverFault &fault)
{
  return RiverFiller(terrain, before, line, part, reach, out, fault).fill();
}

} // namespace ubertopo::water
