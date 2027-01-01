#include "ubertopo/implicit/lang/context.h"

namespace ubertopo::implicit::lang {

bool Context::fail(std::initializer_list<Piece> pieces)
{
  if (fault_.text.size()) {
    return false;
  }
  set_fault(fault_, at_, pieces);
  constexpr int kMostLines = 3;
  for (int i = 0; i < kMostLines && i < call_count_; i++) {
    Piece(i == 0 ? " (called from line " : ", which is called from line ").append_to(fault_.text);
    Piece(call_lines_[call_count_ - 1 - i]).append_to(fault_.text);
  }
  if (call_count_ > 0) {
    fault_.text += ')';
  }
  return false;
}

bool Context::too_many_steps()
{
  return fail({"the program takes more than ", kMostSteps, " steps. Use fewer passes of loops or shorter lists."});
}

bool Context::too_deep()
{
  return fail({"calls and expressions are nested too deep: at most ", kMostNested, " levels in all"});
}

bool Context::enter_call()
{
  if (call_count_ == kMostCalls) {
    return fail(
        {"more than ", kMostCalls, " calls are inside each other. Does a function call itself without an end?"});
  }
  call_lines_[call_count_++] = at_.line;
  return true;
}

bool Context::not_built()
{
  switch (builder.problem()) {
    case Builder::Problem::none:
      return true;
    case Builder::Problem::too_many_nodes:
      return fail({"the model takes more than ",
                   kMostNodes,
                   " calculations for each point. Use fewer shapes, or put cones "
                   "into one `sweep`."});
    case Builder::Problem::too_many_numbers:
      return fail(
          {"the shapes have more than ", kMostNumbers, " numbers in all. Use fewer points in outlines and sweeps."});
    case Builder::Problem::not_finite:
      return fail({"the result isn't a finite number at any point"});
    case Builder::Problem::division_by_zero:
      return fail({"there is a division by zero here"});
  }
  return false;
}

} // namespace ubertopo::implicit::lang
