#pragma once

/* Writes a shape as JSON, for a program that draws it:
 *
 *   {"points": [[x, y, z], ...], "faces": [{"loops": [[0, 1, 2], ...], "class": "wall", "material": "", "number": 0}]}
 *
 * The points are in metres. The first loop of a face is the outer one, counter-clockwise from outside. */

#include "ubertopo/shape/faces/shape.h"
#include "ubertopo/shape/units.h"

#include <cstdio>
#include <string>

namespace ubertopo::test {

inline std::string shape_json(const shape::Shape &s)
{
  proc::string out;
  const auto text = [&](const char *name, std::string_view value) {
    proc::append(out, name);
    proc::append_quoted(out, value);
  };
  proc::append(out, "{\"points\": [");
  for (int i = 0; i < s.places()->size(); i++) {
    const shape::StepPoint &p = (*s.places())[i];
    proc::append(out, i > 0 ? ",\n[" : "\n[");
    proc::append_float(out, p.x * shape::kStep);
    proc::append(out, ", ");
    proc::append_float(out, p.y * shape::kStep);
    proc::append(out, ", ");
    proc::append_float(out, p.z * shape::kStep);
    proc::append(out, "]");
  }
  proc::append(out, "],\n\"faces\": [");
  const shape::Loops &loops = *s.loops();
  for (int face = 0; face < loops.faces(); face++) {
    proc::append(out, face > 0 ? ",\n{\"loops\": [" : "\n{\"loops\": [");
    for (int loop = loops.first_loop(face); loop < loops.first_loop(face + 1); loop++) {
      proc::append(out, loop > loops.first_loop(face) ? ", [" : "[");
      for (int i = 0; i < loops.size(loop); i++) {
        proc::append(out, i > 0 ? ", " : "");
        proc::append_int(out, loops.points(loop)[i]);
      }
      proc::append(out, "]");
    }
    text("], \"class\": ", s.face_class(face));
    text(", \"material\": ", s.material(face));
    proc::append(out, ", \"number\": ");
    proc::append_int(out, s.number(face));
    proc::append(out, "}");
  }
  proc::append(out, "]}\n");
  return std::string(out.c_str(), out.size());
}

inline bool dump_shape(const shape::Shape &s, const char *file)
{
  FILE *f = fopen(file, "wb");
  if (!f) {
    fprintf(stderr, "can't write %s\n", file);
    return false;
  }
  const std::string text = shape_json(s);
  const bool good = fwrite(text.data(), 1, text.size(), f) == text.size();
  return fclose(f) == 0 && good;
}

} // namespace ubertopo::test
