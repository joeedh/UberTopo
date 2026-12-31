#pragma once

/** \file
 * What everything that runs a program shares: its memory, the graph, the limits and the fault.
 *
 * Functions that can fail return a bool. False means that the fault is set and everything stops. */

#include <cstdint>
#include <initializer_list>

#include "ubertopo/implicit/lang/builder.h"
#include "ubertopo/implicit/lang/memory.h"
#include "ubertopo/implicit/lang/message.h"
#include "ubertopo/implicit/lang/syntax.h"

namespace ubertopo::implicit::lang {

inline constexpr int kMostSteps = 1000000; /* expressions, passes of loops, elements that are read or written */
inline constexpr int kMostElements = 5000; /* of a list, a range or an array */
inline constexpr int kMostColumns = 64;    /* numbers for each point */
inline constexpr int kMostCalls = 40;      /* inside each other */
inline constexpr int kMostNested = 200;    /* expressions and blocks inside each other, over all calls */

/** The parts that `part` has named, by their numbers. */
struct Parts {
  Names names; /* with their indices, as in `limb[3]` */
  util::Vector<PartText> texts;
  util::Vector<int32_t> lines; /* where each was named first */
};

class Context {
public:
  Context(Memory &memory, double overlap, ReadFault &fault) : memory(memory), overlap(overlap), fault_(fault) {}
  Context(const Context &) = delete;
  Context &operator=(const Context &) = delete;

  Memory &memory;
  Builder builder;
  Parts parts;
  const double overlap;

  /** Faults and nodes belong to this place from now on. */
  void move_to(Position at)
  {
    at_ = at;
    builder.set_line(at.line);
  }
  Position at() const
  {
    return at_;
  }

  bool fail(std::initializer_list<Piece> pieces);

  /** Counts work before it is done. */
  bool step(int64_t count = 1)
  {
    steps_ += count;
    return steps_ <= kMostSteps || too_many_steps();
  }
  /** Whether the graph could be made so far. Ask after each operation, so that a fault has the right line. */
  bool built()
  {
    return builder.problem() == Builder::Problem::none || not_built();
  }

  /** The calls that led to where the program is now. */
  bool enter_call();
  void leave_call()
  {
    call_count_--;
  }

  /** One more expression or block inside others. */
  bool enter()
  {
    return ++nested_ <= kMostNested || too_deep();
  }
  void leave()
  {
    nested_--;
  }

private:
  bool too_many_steps();
  bool too_deep();
  bool not_built();

  ReadFault &fault_;
  Position at_;
  int64_t steps_ = 0;
  int nested_ = 0;
  int call_count_ = 0;
  int32_t call_lines_[kMostCalls];
};

} // namespace ubertopo::implicit::lang
