#pragma once

/* Tables of instances as one JSON file for pictures, in the coordinates of the world and in dump_shape()'s format
 * (shape_dump.h). A wire has no faces, so it is written as a thin tube. */

#include "shape_joins.h"

#include <map>

namespace ubertopo::test {

class SceneJson {
public:
  /** The instances of a table. A face without a material gets the one in the column `material`. */
  void add(const Collection &items)
  {
    Placements p;
    string why;
    UT_CHECK(read_placements(items, "items", PlacementRows::Instances, p, why));
    const Cells *materials = items.find("material");
    for (int row = 0; row < p.size(); row++) {
      const Body &body = static_cast<const Body &>(*p.prototype(row).content().object());
      const std::string material = materials ? std::string(materials->text(row)) : "";
      body.k.faces.live_count() == 0 ? add_wire(body, p.matrix(row))
                                     : add_faces(body, p.matrix(row), p.is_mirrored(row), material);
    }
  }
  bool write(const std::string &file) const
  {
    const std::string text = "{\"points\": [\n" + points_ + "],\n\"faces\": [\n" + faces_ + "]}\n";
    FILE *f = fopen(file.c_str(), "wb");
    if (!f) {
      fprintf(stderr, "can't write %s\n", file.c_str());
      return false;
    }
    const bool good = fwrite(text.data(), 1, text.size(), f) == text.size();
    return fclose(f) == 0 && good;
  }

private:
  static constexpr int kPieces = 24, kSides = 6;

  int point(const double p[3])
  {
    char text[100];
    snprintf(text, sizeof(text), "%s[%.7g, %.7g, %.7g]", count_ > 0 ? ",\n" : "", p[0], p[1], p[2]);
    points_ += text;
    return count_++;
  }
  void face(const std::vector<std::vector<int>> &loops, const std::string &name, const std::string &material)
  {
    faces_ += faces_.empty() ? "{\"loops\": [" : ",\n{\"loops\": [";
    for (size_t l = 0; l < loops.size(); l++) {
      faces_ += l > 0 ? ", [" : "[";
      for (size_t i = 0; i < loops[l].size(); i++) {
        faces_ += (i > 0 ? ", " : "") + std::to_string(loops[l][i]);
      }
      faces_ += "]";
    }
    faces_ += "], \"class\": \"" + name + "\", \"material\": \"" + material + "\", \"number\": 0}";
  }

  void add_faces(const Body &body, const FrameMatrix &m, bool mirrored, const std::string &material)
  {
    BodyParts parts;
    UT_CHECK(shape::parts_of(body, parts));
    const int first = count_;
    for (const BodyParts::Vertex &v : parts.vertices) {
      const auto at = geom::to_double3<geom::Lattice>(v.at);
      const double own[3] = {at[0] * shape::kStep, at[1] * shape::kStep, at[2] * shape::kStep};
      double world[3];
      m.point(own, world);
      point(world);
    }
    size_t corner = 0, loop = 0;
    for (const BodyParts::Face &f : parts.faces) {
      std::vector<std::vector<int>> loops;
      for (const size_t end = loop + f.loops; loop < end; loop++) {
        std::vector<int> numbers;
        for (size_t c = 0; c < parts.loop_sizes[loop]; c++, corner++) {
          numbers.push_back(first + int(parts.corners[corner]));
        }
        if (mirrored) {
          std::reverse(numbers.begin(), numbers.end());
        }
        loops.push_back(std::move(numbers));
      }
      const std::string own = parts.materials[f.material].c_str();
      face(loops, parts.classes[f.name].c_str(), own.empty() ? material : own);
    }
  }

  /* Each ring stands upright across the wire, which hangs in the plane y = 0 of its own space. */
  void add_wire(const Body &body, const FrameMatrix &m)
  {
    const WireShape wire(body);
    constexpr double kTurn[kSides][2] = {{1, 0},  {0.5, 0.8660254},   {-0.5, 0.8660254},
                                         {-1, 0}, {-0.5, -0.8660254}, {0.5, -0.8660254}};
    int rings[kPieces + 1][kSides];
    for (int i = 0; i <= kPieces; i++) {
      double at[3];
      wire.at(double(i) / kPieces, at);
      for (int s = 0; s < kSides; s++) {
        const double own[3] = {at[0], at[1] + wire.radius * kTurn[s][0], at[2] + wire.radius * kTurn[s][1]};
        double world[3];
        m.point(own, world);
        rings[i][s] = point(world);
      }
    }
    for (int i = 0; i < kPieces; i++) {
      for (int s = 0; s < kSides; s++) {
        const int t = (s + 1) % kSides;
        face({{rings[i][s], rings[i][t], rings[i + 1][t], rings[i + 1][s]}}, "wire", wire.material);
      }
    }
  }

  std::string points_, faces_;
  int count_ = 0;
};

} // namespace ubertopo::test
