#pragma once

/** \file
 * What the build of an implicit model has to say about it, as text for people and language models
 * (docs/plans/2026-12-31-implicit-report.md, step 1). */

#include <string_view>

#include "litestl/util/span.h"
#include "ubertopo/implicit/mesh/mesher.h"
#include "ubertopo/shape/implicit/implicit_body.h"

namespace ubertopo::shape {

struct ImplicitReportInput {
  const implicit::TriangleMesh &mesh;
  const implicit::Pieces &pieces;
  const implicit::MeshReport &report;
  /** By the number of the part, as in TriangleMesh::owner. */
  litestl::util::span<const PartNames> parts;
  std::string_view unit; /* "m", "cm" or "mm" */
  double meters_per_unit = 1;
  double detail = 0, cell = 0; /* in the model's units */
};

/** Lines of text, each with a newline: how fine the cells are, the size and the volume, the separate pieces and the
 * hollows, the surface and the size of each part, and a warning for each thing that the mesh doesn't show as the
 * program has it. Lengths are in the model's unit. The same mesh gives the same bytes on every machine. */
string implicit_report(const ImplicitReportInput &input);

/** A number with four digits, or all those before the point if there are more. Nothing in it depends on a locale. */
void append_short(string &out, double v);
/** `(x, y, z)`, with append_short(). */
void append_place(string &out, const double (&at)[3]);

} // namespace ubertopo::shape
