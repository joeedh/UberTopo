#pragma once

/** \file
 * What the functions of the library share: they read their arguments with these, and say what is wrong with one. */

#include <cstdint>
#include <string_view>

#include "litestl/util/span.h"
#include "ubertopo/implicit/lang/functions.h"

namespace ubertopo::implicit::lang {

/* The evaluator's check() takes no larger numbers, and no smaller squares of half axes and edges. */
inline constexpr double kMostSize = 1e100;
inline constexpr double kLeastSquare = 1e-100;

/** Points with 3 columns, as p. */
bool points_of(Context &context, const Value &value, std::string_view function, const Points *&out);
/** A known number up to kMostSize. @p name: of the argument. */
bool number_of(Context &context, const Value &value, std::string_view name, double &out);
/** A size, which can't be negative. */
bool size_of(Context &context, const Value &value, std::string_view name, double &out);
/** @p count known numbers. @p two: what they are called if there are 2. */
bool vector_of(Context &context, const Value &value, std::string_view name, int count, double *out,
               std::string_view two = " x, y");
/** How many elements the list in an argument has. */
bool count_of(Context &context, const Value &value, std::string_view name, int32_t &out);
/** Reads the vertices of an outline to @p out, which has room for all of them. Those that repeat the one before are
 * left out. @p two: as above. */
bool outline_of(Context &context, const Value &value, int32_t &count, double *out, std::string_view two = " x, y");
/** Whether an outline has 3 different vertices. */
bool has_three_vertices(const double *v, int32_t count);
/** Whether the evaluator would take two vertices of an outline as the same. */
bool same_vertex(const double *a, const double *b);
/** One number for each point, or a known number. */
bool distance(Context &context, const Value &value, std::string_view function);

/** The distance that a shape made. */
bool one_node(Context &context, int32_t node, Value &out);

/* additions.cc */
bool part(Context &context, const Arguments &a, Value &out);
bool curve(Context &context, const Arguments &a, Value &out);
bool revolve(Context &context, const Arguments &a, Value &out);
bool around(Context &context, const Arguments &a, Value &out);

} // namespace ubertopo::implicit::lang
