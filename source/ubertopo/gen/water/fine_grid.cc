/* The ground at the nodes of the fine grid. */

#include "ubertopo/gen/water/fine_grid.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::water {

/* The weights of the four samples round a place (curves/heightfield.h), at a = k / count. With count = 4 or 32 all
 * intermediate numbers are exact. */
static void weights_at(int k, int count, double out[4])
{
  const double a = double(k) / count, a2 = a * a, a3 = a2 * a;
  out[0] = (2 * a2 - a - a3) / 2;
  out[1] = (2 - 5 * a2 + 3 * a3) / 2;
  out[2] = (a + 4 * a2 - 3 * a3) / 2;
  out[3] = (a3 - a2) / 2;
}

/* Their means from k / kFine to (k + 1) / kFine. */
static void mean_weights(int k, double out[4])
{
  /* the integrals of a, a^2 and a^3 */
  const double a = double(k) / kFine, b = double(k + 1) / kFine;
  const double i1 = (b * b - a * a) / 2, i2 = (b * b * b - a * a * a) / 3, i3 = (b * b * b * b - a * a * a * a) / 4;
  out[0] = (2 * i2 - i1 - i3) / 2 * kFine;
  out[1] = (2 * (b - a) - 5 * i2 + 3 * i3) / 2 * kFine;
  out[2] = (i1 + 4 * i2 - 3 * i3) / 2 * kFine;
  out[3] = (i3 - i2) / 2 * kFine;
}

static double weigh(const double w[4], double a, double b, double c, double d)
{
  return w[0] * a + w[1] * b + w[2] * c + w[3] * d;
}

FineGround::FineGround(const curves::Heightfield &field) : rows_(int(field.ny)), columns_(int(field.nx))
{
  samples_.reserve_exact(size_t(rows_ + 2) * size_t(columns_ + 2));
  for (int row = -1; row <= rows_; row++) {
    for (int column = -1; column <= columns_; column++) {
      samples_.append(field.ghost(column, row));
    }
  }
}

Vector<double> FineGround::heights() const
{
  double w[kFine + 1][4];
  for (int k = 0; k <= kFine; k++) {
    weights_at(k, kFine, w[k]);
  }
  /* first along x, for each row of samples */
  const int columns = fine_columns(), rows = fine_rows();
  Vector<double> along;
  along.reserve_exact(size_t(rows_ + 2) * size_t(columns));
  for (int row = -1; row <= rows_; row++) {
    for (int column = 0; column < columns; column++) {
      const int cell = std::min(column / kFine, columns_ - 2), k = column - cell * kFine;
      along.append(weigh(w[k], sample(row, cell - 1), sample(row, cell), sample(row, cell + 1), sample(row, cell + 2)));
    }
  }
  Vector<double> out;
  out.reserve_exact(size_t(rows) * size_t(columns));
  for (int row = 0; row < rows; row++) {
    const int cell = std::min(row / kFine, rows_ - 2), k = row - cell * kFine;
    /* the row of samples before the cell; the first one is that of the ghosts */
    const double *z = along.data() + size_t(cell) * size_t(columns);
    for (int column = 0; column < columns; column++) {
      out.append(weigh(w[k], z[column], z[column + columns], z[column + 2 * columns], z[column + 3 * columns]));
    }
  }
  return out;
}

void FineGround::parts(int row, int column, double out[kParts + 1][kParts + 1]) const
{
  const int cell_row = row / kFine, cell_column = column / kFine;
  double along[4][kParts + 1];
  for (int i = 0; i <= kParts; i++) {
    double w[4];
    weights_at((column % kFine) * kParts + i, kFine * kParts, w);
    for (int q = 0; q < 4; q++) {
      const int r = cell_row - 1 + q;
      along[q][i] = weigh(w, sample(r, cell_column - 1), sample(r, cell_column), sample(r, cell_column + 1),
                          sample(r, cell_column + 2));
    }
  }
  for (int j = 0; j <= kParts; j++) {
    double w[4];
    weights_at((row % kFine) * kParts + j, kFine * kParts, w);
    for (int i = 0; i <= kParts; i++) {
      out[j][i] = weigh(w, along[0][i], along[1][i], along[2][i], along[3][i]);
    }
  }
}

double FineGround::mean(int row, int column) const
{
  double u[4], v[4], along[4];
  mean_weights(column % kFine, u);
  mean_weights(row % kFine, v);
  const int cell_row = row / kFine, cell_column = column / kFine;
  for (int q = 0; q < 4; q++) {
    const int r = cell_row - 1 + q;
    along[q] = weigh(u, sample(r, cell_column - 1), sample(r, cell_column), sample(r, cell_column + 1),
                     sample(r, cell_column + 2));
  }
  return weigh(v, along[0], along[1], along[2], along[3]);
}

/* A function whose second derivatives along x and y are at most U and V differs by at most (U + V) d^2 / 8 from the
 * bilinear one through the corners of a square of side d. Here d = h / kFine.
 *
 * Along a row of samples, h^2 times the second derivative goes in a straight line from 2 D1 - D2 to 2 D2 - D1, where D1
 * and D2 are the second differences of the samples at both ends of the gap. So it is at most 3 max(|D1|, |D2|). Across
 * the rows the weights add up to at most 5/4 without their signs. */
double FineGround::most_bend(int row, int column) const
{
  double most_u = 0, most_v = 0;
  for (int q = -1; q <= 2; q++) {
    for (int e = 0; e <= 1; e++) {
      most_u = std::max(most_u, std::fabs(sample(row + q, column + e - 1) - 2 * sample(row + q, column + e) +
                                          sample(row + q, column + e + 1)));
      most_v = std::max(most_v, std::fabs(sample(row + e - 1, column + q) - 2 * sample(row + e, column + q) +
                                          sample(row + e + 1, column + q)));
    }
  }
  return (most_u + most_v) * (3 * 1.25 / (8 * kFine * kFine));
}

} // namespace ubertopo::water
