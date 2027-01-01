#include "ubertopo/shape/implicit/implicit_report.h"

#include "ubertopo/proc/text/text.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

/* A loop can make thousands of parts and pieces. */
constexpr int kMostParts = 60, kMostPieces = 5;

void append_short(string &out, double v)
{
  char buffer[64];
  const double size = std::fabs(v);
  if (size < 1e-12) { /* the rest of a difference, not a length */
    append(out, "0");
    return;
  }
  const bool whole = size >= 1000 && size < 1e15;
  const std::to_chars_result end =
      whole ? std::to_chars(buffer, buffer + sizeof(buffer), v, std::chars_format::fixed, 0) :
              std::to_chars(buffer, buffer + sizeof(buffer), v, std::chars_format::general, 4);
  append(out, std::string_view(buffer, size_t(end.ptr - buffer)));
}

void append_place(string &out, const double (&at)[3])
{
  for (int a = 0; a < 3; a++) {
    append(out, a ? ", " : "(");
    append_short(out, at[a]);
  }
  append(out, ")");
}

namespace {

struct Extent {
  double lo[3] = {INFINITY, INFINITY, INFINITY}, hi[3] = {-INFINITY, -INFINITY, -INFINITY};

  void add(const double (&p)[3])
  {
    for (int a = 0; a < 3; a++) {
      lo[a] = std::min(lo[a], p[a]);
      hi[a] = std::max(hi[a], p[a]);
    }
  }
};

/* What the triangles of a piece or a part add up to, in the model's units. */
struct Sum {
  Extent extent;
  double volume = 0, area = 0;
  int64_t triangles = 0;
};

class Report {
public:
  explicit Report(const ImplicitReportInput &input) : in_(input)
  {
    const int parts = int(in_.parts.size());
    parts_.resize(size_t(parts) + 1); /* the last one: without a name */
    pieces_.resize(in_.pieces.list.size());
    const double scale = kStep / in_.meters_per_unit;
    for (int t = 0; t < int(in_.mesh.triangle_count()); t++) {
      double p[3][3], side[2][3], normal[3];
      for (int i = 0; i < 3; i++) {
        for (int a = 0; a < 3; a++) {
          p[i][a] = double(in_.mesh.vertices[int(in_.mesh.corners[3 * t + i])][a].raw) * scale;
        }
      }
      for (int a = 0; a < 3; a++) {
        side[0][a] = p[1][a] - p[0][a];
        side[1][a] = p[2][a] - p[0][a];
      }
      /* from a corner of the mesh, or the volume of a small piece far away would be lost in the rounding */
      if (t == 0) {
        std::copy(p[0], p[0] + 3, origin_);
      }
      double volume = 0, length = 0;
      for (int a = 0; a < 3; a++) {
        const int b = (a + 1) % 3, c = (a + 2) % 3;
        normal[a] = side[0][b] * side[1][c] - side[0][c] * side[1][b];
        volume += normal[a] * (p[0][a] - origin_[a]);
        length += normal[a] * normal[a];
      }
      const int owner = in_.mesh.owner[t] < 0 ? parts : int(in_.mesh.owner[t]);
      for (Sum *sum : {&parts_[owner], &pieces_[int(in_.pieces.of_triangle[t])], &all_}) {
        sum->triangles++;
        sum->volume += volume / 6;
        sum->area += std::sqrt(length) / 2;
        for (const auto &corner : p) {
          sum->extent.add(corner);
        }
      }
    }
  }

  string text()
  {
    cells();
    sizes();
    pieces();
    parts();
    warnings();
    return std::move(out_);
  }

private:
  Report &operator<<(std::string_view s)
  {
    append(out_, s);
    return *this;
  }
  Report &operator<<(double v)
  {
    append_short(out_, v);
    return *this;
  }
  Report &operator<<(int64_t v)
  {
    append_int(out_, v);
    return *this;
  }
  Report &operator<<(const Extent &e)
  {
    for (int a = 0; a < 3; a++) {
      *this << (a ? ", " : "") << std::string_view(&"xyz"[a], 1) << " from " << e.lo[a] << " to " << e.hi[a];
    }
    return *this;
  }
  Report &between(const implicit::SmallPlaces::Place &p)
  {
    *this << "between ";
    append_place(out_, p.lo);
    *this << " and ";
    append_place(out_, p.hi);
    return *this;
  }
  /* A number and its word, with an s if there are several. */
  Report &count(int64_t n, std::string_view word)
  {
    return *this << n << " " << word << (n == 1 ? "" : "s");
  }

  void cells()
  {
    *this << "Built with cells of " << in_.cell << " " << in_.unit << " for a detail of " << in_.detail << " "
          << in_.unit << ". Gaps, walls and ridges thinner than " << 1.5 * in_.cell << " " << in_.unit
          << " are uncertain.\n";
  }

  void sizes()
  {
    *this << "Size: " << all_.extent << " " << in_.unit << ".\nVolume: " << all_.volume << " " << in_.unit << "3, with "
          << int64_t(all_.triangles) << " triangles.\n";
  }

  /* The solid pieces or the hollows, the largest first. */
  Vector<int> sorted(bool solid) const
  {
    Vector<int> out;
    for (int i = 0; i < int(pieces_.size()); i++) {
      if (in_.pieces.list[i].solid == solid) {
        out.append(i);
      }
    }
    std::stable_sort(out.begin(), out.end(), [&](int a, int b) {
      return std::fabs(pieces_[a].volume) > std::fabs(pieces_[b].volume);
    });
    return out;
  }

  void list_pieces(std::string_view title, const Vector<int> &which, int first)
  {
    if (first >= int(which.size())) {
      return;
    }
    *this << title << ":\n";
    for (int i = first; i < int(which.size()) && i < first + kMostPieces; i++) {
      const Sum &piece = pieces_[which[i]];
      *this << "- volume " << std::fabs(piece.volume) << " " << in_.unit << "3, " << piece.extent << " " << in_.unit
            << "\n";
    }
    if (int(which.size()) > first + kMostPieces) {
      *this << "- and " << int64_t(int(which.size()) - first - kMostPieces) << " more\n";
    }
  }

  void pieces()
  {
    const Vector<int> solids = sorted(true), hollows = sorted(false);
    count(int64_t(solids.size()), "separate solid piece") << ", ";
    count(int64_t(hollows.size()), "closed hollow") << " inside.\n";
    list_pieces("The pieces after the largest", solids, 1);
    list_pieces("Closed hollows", hollows, 0);
  }

  void parts()
  {
    const int named = int(in_.parts.size());
    if (named == 0) {
      return;
    }
    *this << "Named parts:\n";
    for (int i = 0; i < named && i < kMostParts; i++) {
      *this << "- " << view(in_.parts[i].name);
      if (in_.parts[i].material.size() > 0) {
        *this << " (" << view(in_.parts[i].material) << ")";
      }
      if (parts_[i].triangles == 0) {
        *this << ": has no surface of its own\n";
        continue;
      }
      *this << ": surface " << parts_[i].area << " " << in_.unit << "2, " << parts_[i].extent << " " << in_.unit << "\n";
    }
    if (named > kMostParts) {
      *this << "- and " << int64_t(named - kMostParts) << " more\n";
    }
    if (parts_[named].triangles > 0) {
      *this << "- without a name: surface " << parts_[named].area << " " << in_.unit << "2, " << parts_[named].extent
            << " " << in_.unit << "\n";
    }
  }

  void warnings()
  {
    const implicit::MeshReport &r = in_.report;
    if (r.cut_off_at_box) {
      *this << "WARNING: the shape reaches the border of its space and is cut off there.\n";
    }
    if (r.dropped_pieces > 0) {
      *this << "WARNING: ";
      count(int64_t(r.dropped_pieces), "tiny or flat piece") << (r.dropped_pieces == 1 ? " was" : " were")
                                                             << " left out. The widest lay ";
      between(r.widest_dropped) << ".\n";
    }
    if (r.unclear_owner) {
      *this << "WARNING: two parts are combined by a formula that is no union or cut, so the name there is a guess. "
               "The first such place is ";
      append_place(out_, r.unclear_at);
      *this << ".\n";
    }
    if (r.small_places.count > 0) {
      *this << "WARNING: something may be missing because it is smaller than a cell, at ";
      count(r.small_places.count, "place");
      if (r.small_places.largest.size() > 0) {
        *this << ". The largest lies ";
        between(r.small_places.largest[0]);
      }
      *this << ".\n";
    }
    if (!r.small_places.searched_all) {
      *this << "WARNING: not all places were searched for things that are smaller than a cell, because there were too "
               "many.\n";
    }
  }

  const ImplicitReportInput &in_;
  Vector<Sum> parts_, pieces_;
  Sum all_;
  double origin_[3] = {0, 0, 0};
  string out_;
};

} // namespace

string implicit_report(const ImplicitReportInput &input)
{
  return Report(input).text();
}

} // namespace ubertopo::shape
