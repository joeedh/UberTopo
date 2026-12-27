#include "ubertopo/shape/draw/drawn_faces.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

const DrawnFaces::Part *DrawnFaces::part_of(uint32_t face) const
{
  const Part *first = parts.data(), *end = first + parts.size();
  const Part *part = std::lower_bound(first, end, face, [](const Part &p, uint32_t n) { return p.face < n; });
  return part != end && part->face == face ? part : nullptr;
}

double DrawnFaces::area(const Part &part) const
{
  double sum = 0;
  for (uint32_t i = part.first_index; i < index_end(size_t(&part - parts.data())); i += 3) {
    const float *at[3];
    for (int c = 0; c < 3; c++) {
      at[c] = positions.data() + 3 * size_t(indices.data()[i + c]);
    }
    double n[3];
    for (int c = 0; c < 3; c++) {
      const int d = (c + 1) % 3, e = (c + 2) % 3;
      n[c] = (double(at[1][d]) - at[0][d]) * (double(at[2][e]) - at[0][e]) -
             (double(at[1][e]) - at[0][e]) * (double(at[2][d]) - at[0][d]);
    }
    sum += std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) / 2;
  }
  return sum;
}

} // namespace ubertopo::shape
