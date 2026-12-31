#pragma once

/** \file
 * What to say about names that writers expect and that aren't there. */

#include <string_view>

#include "ubertopo/implicit/lang/message.h"

namespace ubertopo::implicit::lang {

/** What to write instead of a function of Python, or empty. */
std::string_view hint_for_name(std::string_view name);
/** What to write instead of `np.name`, or empty. */
std::string_view hint_for_np(std::string_view name);

/** What to write instead of `value.name`. Appends to @p out, or leaves it empty. @p value: its text, such as `x`. */
void hint_for_attribute(std::string_view value, std::string_view name, util::string &out);

} // namespace ubertopo::implicit::lang
