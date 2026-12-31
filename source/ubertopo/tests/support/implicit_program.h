#pragma once

/** \file
 * Reads tests/data/implicit_lang/: programs with reference values from real Python and the prototype. Each file
 * describes its format at the top. */

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#include "litestl/util/vector.h"

namespace implicit_test {

using litestl::util::Vector;

inline constexpr const char *kProgramNames[] = {
    "p1C0", "p1C1", "p1D0", "p1D1", "p2C0", "p2C1", "p2D0", "p2D1", "p3C0", "p3C1", "p3D0", "p3D1",
    "q1C",  "q1D",  "q2C",  "q2D",  "q3C",  "q3D",  "q4C",  "q4D",  "q5C",  "q5D",  "q6C",  "q6D"};

struct ProgramPoints {
  Vector<double> x, y, z;
};

struct ProgramCase {
  std::string name, text;
  double overlap = 0;
  Vector<int32_t> at;    /* numbers of points */
  Vector<double> values; /* of sdf(p) there */
  std::string value;     /* or of the name `result` */

  /** It uses a form that the plan leaves open. */
  bool open() const
  {
    return name.starts_with("open_");
  }
};

/** False if the file is missing. */
inline bool read_text(const std::string &path, std::string &out)
{
  FILE *file = fopen(path.c_str(), "rb");
  if (!file) {
    return false;
  }
  out.clear();
  char part[4096];
  while (const size_t n = fread(part, 1, sizeof(part), file)) {
    out.append(part, n);
  }
  fclose(file);
  return true;
}

/** The next word of a line, which gets shorter. Empty at its end. */
inline std::string next_word(std::string_view &line)
{
  while (!line.empty() && line.front() == ' ') {
    line.remove_prefix(1);
  }
  const std::string word(line.substr(0, line.find(' ')));
  line.remove_prefix(word.size());
  return word;
}
inline double next_number(std::string_view &line)
{
  return strtod(next_word(line).c_str(), nullptr);
}
inline int32_t next_whole(std::string_view &line)
{
  return int32_t(strtol(next_word(line).c_str(), nullptr, 10));
}

/** The next line without its end. Lines with '#' at the front and empty ones are skipped. */
inline bool next_line(std::string_view &text, std::string_view &line)
{
  while (!text.empty()) {
    const size_t end = text.find('\n');
    line = text.substr(0, end);
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    if (!line.empty() && line.front() != '#') {
      return true;
    }
  }
  return false;
}

/** One line of a program, whose escapes are replaced. */
inline void append_program_line(std::string_view line, std::string &out)
{
  for (size_t i = 1; i < line.size(); i++) {
    if (line[i] != '\\') {
      out += line[i];
      continue;
    }
    const char c = line[++i];
    if (c == 'x') {
      out += char(strtol(std::string(line.substr(i + 1, 2)).c_str(), nullptr, 16));
      i += 2;
    }
    else {
      out += c == 't' ? '\t' : c == 'r' ? '\r' : c;
    }
  }
  if (line.front() == '|') {
    out += '\n';
  }
}

inline void read_point(std::string_view line, ProgramPoints &points)
{
  points.x.append(next_number(line));
  points.y.append(next_number(line));
  points.z.append(next_number(line));
}

/** python_rules.txt, point_rules.txt or random programs. False if something is missing or unknown. */
inline bool read_cases(const std::string &path, ProgramPoints &points, Vector<ProgramCase> &cases)
{
  std::string file;
  if (!read_text(path, file)) {
    return false;
  }
  std::string_view text = file, line;
  while (next_line(text, line)) {
    if (line.front() == '|' || line.front() == '>') {
      append_program_line(line, cases.last().text);
      continue;
    }
    const std::string word = next_word(line);
    if (word == "case") {
      cases.append(ProgramCase());
      cases.last().name = next_word(line);
    }
    else if (word == "points" || word == "values") {
      for (int32_t i = 0, n = next_whole(line); i < n; i++) {
        if (!next_line(text, line)) {
          return false;
        }
        if (word == "points") {
          read_point(line, points);
        }
        else {
          cases.last().values.append(next_number(line));
        }
      }
    }
    else if (word == "overlap") {
      cases.last().overlap = next_number(line);
    }
    else if (word == "at") {
      while (line.size()) {
        const int32_t first = next_whole(line), count = next_whole(line);
        for (int32_t i = first; i < first + count; i++) {
          cases.last().at.append(i);
        }
      }
    }
    else if (word == "value") {
      cases.last().value = line;
    }
    else if (word == "end") {
      if (cases.last().values.size() != cases.last().at.size() || cases.last().text.empty()) {
        return false;
      }
    }
    else if (word != "from") {
      return false;
    }
  }
  return cases.size() > 0;
}

/** One of the 24 programs, with points of its own. */
struct SavedProgram {
  ProgramCase program;
  ProgramPoints points;
  double size = 0; /* the largest coordinate of its space */
};

inline bool read_program(const std::string &folder, const std::string &name, SavedProgram &out)
{
  std::string file;
  if (!read_text(folder + "/programs/" + name + ".py", out.program.text) ||
      !read_text(folder + "/programs/" + name + ".txt", file))
  {
    return false;
  }
  out.program.name = name;
  std::string_view text = file, line;
  int32_t count = -1;
  while (next_line(text, line)) {
    if (count >= 0) {
      read_point(line, out.points);
      for (int i = 0; i < 3; i++) {
        next_word(line);
      }
      out.program.at.append(int32_t(out.program.at.size()));
      out.program.values.append(next_number(line));
      continue;
    }
    const std::string word = next_word(line);
    if (word == "overlap") {
      out.program.overlap = next_number(line);
    }
    else if (word == "points") {
      count = next_whole(line);
    }
    else if (word == "space") {
      for (int i = 0; i < 6; i++) {
        const double v = next_number(line);
        out.size = v > out.size ? v : -v > out.size ? -v : out.size;
      }
    }
  }
  return count > 0 && out.program.values.size() == size_t(count) && out.size > 0;
}

} // namespace implicit_test
