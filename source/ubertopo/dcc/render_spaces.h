#pragma once

/** \file
 * What a renderer that cuts objects open has to know of a block's faces: which regions they bound, and which of those
 * are solid. dcc::render_spaces() gives it of a complex (complex_render.h), and dcc::generated_spaces() of what a graph
 * makes (proc/generated_faces.h). */

#include "ubertopo/topo/occupancy.h"

#include "litestl/util/vector.h"

namespace ubertopo::dcc {

/** The regions that a block's faces bound, for a renderer that cuts it open. */
struct RenderSpaces {
  enum class State : uint8_t {
    NotStated, /* nothing says which regions are solid or empty; the lists are empty */
    Lost,      /* something does, but the regions can't be built; the lists are empty */
    Known,
  };
  State state = State::NotStated;
  /** By region row. */
  litestl::util::Vector<topo::Occupancy> occupancy;
  /** Two region rows for each face number: behind the face, then in front of
   * it. NONE for a number that is no live face's. A face without a number (-1)
   * isn't here. */
  litestl::util::Vector<uint32_t> sides;
};

} // namespace ubertopo::dcc
