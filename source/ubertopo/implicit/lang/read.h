#pragma once

/** \file
 * From a program's text to the graph of an implicit surface (docs/plans/2026-12-31-implicit-reader.md).
 *
 * The language is a small part of Python and NumPy. The reader has its own parser and calculates everything that
 * doesn't depend on p, so nothing outside the language can be called. The time, memory and stack that a text can cost
 * are limited, and a thread with a stack of 512 KB is enough. */

#include <cstdint>
#include <string_view>

#include "litestl/util/string.h"
#include "litestl/util/vector.h"
#include "ubertopo/implicit/eval/formula.h"

namespace ubertopo::implicit {

struct ReadOptions {
  /** The solid grows by this, so that parts that touch are joined. Cutters grow by twice as much, so that a flush cut
   * leaves no film. In the model's units. A millionth of a cell is right. */
  double overlap = 0;
};

struct ReadFault {
  int line = 0, column = 0; /* from 1. 0: about the whole text */
  util::string text;        /* one or two sentences */
};

struct PartText {
  util::string name, material;
};

struct ModelText {
  Formula formula;
  util::Vector<PartText> parts; /* by the number in the marks */
  util::Vector<int32_t> lines;  /* for each node, the line that made it first */
};

/** False if the text has a mistake, and then @p fault says where. Otherwise the formula passes check(). It can be
 * called on many threads at once. */
bool read_model(std::string_view text, const ReadOptions &options, ModelText &out, ReadFault &fault);

} // namespace ubertopo::implicit
