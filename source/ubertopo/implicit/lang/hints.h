#pragma once

/** \file
 * What to say about names that writers expect and that aren't there. */

#include <string_view>

#include "ubertopo/implicit/lang/message.h"
#include "ubertopo/implicit/lang/value.h"

namespace ubertopo::implicit::lang {

/** What to write instead of a function of Python, or empty. */
std::string_view hint_for_name(std::string_view name);
/** What to write instead of `np.name`, or empty. */
std::string_view hint_for_np(std::string_view name);

/** What to write instead of `value.name`. Appends to @p out, or leaves it empty. @p written: the value as the program
 * writes it, if that is a name, or empty. */
void hint_for_attribute(const Value &value, std::string_view written, std::string_view name, util::string &out);

/** What to write if a function of the library got an argument that it doesn't have, or empty. @p argument: empty if
 * there were too many of them. */
std::string_view hint_for_argument(std::string_view function, std::string_view argument);

} // namespace ubertopo::implicit::lang
