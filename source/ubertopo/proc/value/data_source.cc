#include "ubertopo/proc/value/data_source.h"

#include <bit>
#include <cstdio>

namespace ubertopo::proc {

/* The samples are written and read as they are in memory. */
static_assert(std::endian::native == std::endian::little && sizeof(double) == 8);

GridPtr MemoryData::find(Hash128 hash, string &why) const
{
  if (const GridPtr *grid = grids_.lookup_ptr(hash)) {
    return *grid;
  }
  why = "it isn't among the grids in memory";
  return GridPtr();
}

/* ---- Files ---- */

static string path_of(const string &folder, Hash128 hash)
{
  return folder + "/" + hash.hex() + ".grid";
}

static string file_head(int64_t rows, int64_t columns)
{
  string out = "ubertopo-grid 1\nsize ";
  append_int(out, rows);
  out += ' ';
  append_int(out, columns);
  out += '\n';
  return out;
}

/* Reads the two lines at the start of @p s. Their one form is the one that file_head() writes. */
static bool parse_head(std::string_view s, int64_t &rows, int64_t &columns, size_t &length)
{
  const size_t size = s.find("\nsize ");
  const size_t end = size == std::string_view::npos ? size : s.find('\n', size + 1);
  if (end == std::string_view::npos) {
    return false;
  }
  length = end + 1;
  const std::string_view numbers = s.substr(size + 6, end - size - 6);
  const size_t space = numbers.find(' ');
  return space != std::string_view::npos && parse_int(numbers.substr(0, space), rows) &&
         parse_int(numbers.substr(space + 1), columns) && view(file_head(rows, columns)) == s.substr(0, length);
}

/* Null, with a reason. The file may have come from anywhere: nothing is allocated for a size that its
 * length doesn't fit. */
static GridPtr read_file(FILE *f, string &why)
{
  char start[64]; /* the longest correct head has 40 bytes */
  const size_t got = fread(start, 1, sizeof(start), f);
  int64_t rows = 0, columns = 0;
  size_t head = 0;
  if (!parse_head(std::string_view(start, got), rows, columns, head)) {
    why = "the file doesn't start with the lines of a grid file";
    return GridPtr();
  }
  if (const ValueFault fault = check_grid_size(rows, columns); fault != ValueFault::Ok) {
    why = string("the file has a wrong size: ") + grid_size_text(fault);
    return GridPtr();
  }
  const size_t count = size_t(rows * columns);
  const int64_t expected = int64_t(head + count * sizeof(double));
  const int64_t length = fseek(f, 0, SEEK_END) == 0 ? int64_t(ftell(f)) : -1;
  if (length != expected) {
    why = length < 0          ? "the file's length can't be found"
          : length < expected ? "the file is cut off"
                              : "the file has something after its samples";
    return GridPtr();
  }
  Vector<double, 1> samples;
  samples.reserve_exact(count);
  samples.resize<false>(count);
  if (fseek(f, long(head), SEEK_SET) != 0 ||
      (count > 0 && fread(samples.data(), sizeof(double), count, f) != count)) {
    why = "the file can't be read to its end";
    return GridPtr();
  }
  return Grid::make(rows, columns, std::move(samples), why);
}

GridPtr FolderData::find(Hash128 hash, string &why) const
{
  const string path = path_of(folder_, hash);
  FILE *f = fopen(path.c_str(), "rb");
  if (!f) {
    why = string("the file ") + path + " doesn't exist or can't be opened";
    return GridPtr();
  }
  GridPtr grid = read_file(f, why);
  fclose(f);
  if (grid && grid->hash() != hash) {
    why = string("the file's content has the hash ") + grid->hash().hex();
    grid = GridPtr();
  }
  if (!grid) {
    why = why + " (" + path + ")";
  }
  return grid;
}

bool write_grid(const string &folder, const Grid &grid, string &why)
{
  const string path = path_of(folder, grid.hash());
  FILE *f = fopen(path.c_str(), "wb");
  if (!f) {
    why = string("can't open ") + path + " to write it";
    return false;
  }
  const string head = file_head(grid.rows(), grid.columns());
  const size_t count = grid.samples().size();
  bool ok = fwrite(head.c_str(), 1, head.size(), f) == head.size();
  ok = ok && (count == 0 || fwrite(&grid.samples()[0], sizeof(double), count, f) == count);
  ok = fclose(f) == 0 && ok;
  if (!ok) {
    remove(path.c_str());
    why = string("can't write all of ") + path;
  }
  return ok;
}

} // namespace ubertopo::proc
