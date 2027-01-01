#pragma once

/* A second, slow way to move an outline whose sides run along the axes: the plane is cut into cells, and a cell belongs
 * to the result if the square around it, as wide as twice the distance, is inside (or, outwards, meets) the outline.
 * For right-angled outlines, the cell method gives the same result as moving all sides while keeping the corners
 * sharp. */

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace ubertopo::test {

struct OutlineCells {
  using Ring = std::vector<std::pair<double, double>>;

  struct Moved {
    double area = 0;
    /** In how many parts it is, and how many holes they have. */
    int parts = 0, holes = 0;
  };

  explicit OutlineCells(const std::vector<Ring> &rings)
  {
    for (const Ring &ring : rings) {
      for (const auto &p : ring) {
        xs.push_back(p.first);
        ys.push_back(p.second);
      }
    }
    tidy(xs);
    tidy(ys);
    const int w = int(xs.size()) - 1, h = int(ys.size()) - 1;
    /* sums[i][j]: how many cells left of i and below j are inside */
    sums.assign(w + 1, std::vector<int>(h + 1, 0));
    for (int i = 0; i < w; i++) {
      for (int j = 0; j < h; j++) {
        const double x = (xs[i] + xs[i + 1]) / 2, y = (ys[j] + ys[j + 1]) / 2;
        bool inside = false;
        for (const Ring &ring : rings) {
          for (size_t k = 0; k < ring.size(); k++) {
            const auto &a = ring[k], &b = ring[(k + 1) % ring.size()];
            inside ^= a.first == b.first && a.first > x && (a.second > y) != (b.second > y);
          }
        }
        sums[i + 1][j + 1] = inside + sums[i][j + 1] + sums[i + 1][j] - sums[i][j];
      }
    }
  }

  /** Inwards if @p distance is above 0. */
  Moved moved(double distance) const
  {
    const double d = std::fabs(distance);
    const std::vector<double> x = cuts(xs, d), y = cuts(ys, d);
    const int w = int(x.size()) + 1, h = int(y.size()) + 1; /* with a border of empty cells */
    std::vector<std::vector<int>> cell(w, std::vector<int>(h, 0));
    Moved out;
    for (int i = 1; i + 1 < w; i++) {
      for (int j = 1; j + 1 < h; j++) {
        cell[i][j] = covered((x[i - 1] + x[i]) / 2, (y[j - 1] + y[j]) / 2, d, distance > 0);
        out.area += cell[i][j] * (x[i] - x[i - 1]) * (y[j] - y[j - 1]);
      }
    }
    for (int i = 0; i < w; i++) {
      for (int j = 0; j < h; j++) {
        if (cell[i][j] >= 0) {
          (cell[i][j] ? out.parts : out.holes)++;
          flood(cell, i, j);
        }
      }
    }
    out.holes--; /* the outside */
    return out;
  }

  /** The distances at which something can happen on the way inwards. */
  std::vector<double> events() const
  {
    std::vector<double> out;
    for (const std::vector<double> *line : {&xs, &ys}) {
      for (size_t i = 0; i < line->size(); i++) {
        for (size_t j = 0; j < i; j++) {
          out.push_back(((*line)[i] - (*line)[j]) / 2);
        }
      }
    }
    tidy(out);
    return out;
  }

  /** Where the outline first is in more than one part, or gone, on the way inwards. @p gone says which. */
  double first_end(bool &gone) const
  {
    const std::vector<double> all = events();
    for (size_t i = 0; i < all.size(); i++) {
      const int parts = moved(i + 1 < all.size() ? (all[i] + all[i + 1]) / 2 : all[i] + 1).parts;
      if (parts != 1) {
        gone = parts == 0;
        return all[i];
      }
    }
    return -1;
  }

private:
  static void tidy(std::vector<double> &v)
  {
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end(), [](double a, double b) { return b - a < 1e-9; }), v.end());
  }
  static std::vector<double> cuts(const std::vector<double> &line, double d)
  {
    std::vector<double> out;
    for (const double v : line) {
      out.push_back(v - d);
      out.push_back(v + d);
    }
    tidy(out);
    return out;
  }
  bool covered(double x, double y, double d, bool whole) const
  {
    const auto range = [](const std::vector<double> &line, double from, double to, int &a, int &b) {
      a = int(std::upper_bound(line.begin(), line.end(), from) - line.begin()) - 1;
      b = int(std::lower_bound(line.begin(), line.end(), to) - line.begin());
      const bool beyond = a < 0 || b > int(line.size()) - 1;
      a = std::max(a, 0);
      b = std::max(a, std::min(b, int(line.size()) - 1));
      return beyond;
    };
    int a, b, c, e;
    const bool beyond_x = range(xs, x - d, x + d, a, b), beyond_y = range(ys, y - d, y + d, c, e);
    const int inside = sums[b][e] - sums[a][e] - sums[b][c] + sums[a][c];
    return whole ? !beyond_x && !beyond_y && inside == (b - a) * (e - c) : inside > 0;
  }
  /* marks the cells of one kind that hang together with -1 */
  static void flood(std::vector<std::vector<int>> &cell, int i, int j)
  {
    const int kind = cell[i][j];
    std::vector<std::pair<int, int>> left = {{i, j}};
    cell[i][j] = -1;
    while (!left.empty()) {
      const auto [x, y] = left.back();
      left.pop_back();
      for (const auto &[dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
        const int u = x + dx, v = y + dy;
        if (u >= 0 && v >= 0 && u < int(cell.size()) && v < int(cell[0].size()) && cell[u][v] == kind) {
          cell[u][v] = -1;
          left.push_back({u, v});
        }
      }
    }
  }

  std::vector<double> xs, ys;
  std::vector<std::vector<int>> sums;
};

} // namespace ubertopo::test
