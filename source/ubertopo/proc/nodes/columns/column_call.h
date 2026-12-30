#pragma once

/* What the ops on collections and columns share: matching rows by id, and the messages of their errors. */

#include "ubertopo/proc/nodes/columns/collection.h"
#include "ubertopo/proc/run/op_call.h"

namespace ubertopo::proc {

/** The start of a message: the op's name, `column.math` say. */
string op_says(const OpCall &call);
/** `row 3 (id 0123…)`. Places count from 0. */
void append_row(string &out, const IdArray &rows, int row);
/** The run ends with `OP: row 3 (id …) ` and then @p what. */
void fail_row(OpCall &call, const IdArray &rows, int row, std::string_view what, int input = -1);

/** Whether the column of @p input has numbers. If not, the call fails. */
bool needs_numbers(OpCall &call, int input);
/** Whether it has values of @p type. If not, the call fails. */
bool needs_type(OpCall &call, int input, CellType type);

/** Whether an op may make that many rows. It has to ask before it allocates anything for them. If not, the call
 * fails. */
bool check_row_count(OpCall &call, int64_t rows);
/** The names of the columns, for a message: `; it has "a", "b"`. */
void append_columns(string &out, const Collection &items);
/** The call fails, as the collection of @p input has no column @p name. */
void fail_no_column(OpCall &call, int input, std::string_view name);
/** The column @p name of the collection of @p input. The call fails, and the result is null, if there is none or if its
 * values aren't of @p type. */
const Cells *typed_column(OpCall &call, int input, std::string_view name, CellType type);
/** The same for @p items, which belong to @p input, as the table of a row does. */
const Cells *typed_column(OpCall &call, int input, const Collection &items, std::string_view name, CellType type);
/** The same for a column of ints or floats, which Cells::as_float() reads. */
const Cells *number_column(OpCall &call, int input, std::string_view name);
/** The same for @p items, which belong to @p input, as the table of a row does. */
const Cells *number_column(OpCall &call, int input, const Collection &items, std::string_view name);

/** Finds a value in the column of @p column for each of @p rows, which are those of the input @p owner. The
 * call fails if there is none for a row. Values for other rows are ignored, unless @p no_others. */
bool match_column(OpCall &call, const IdArray &rows, int owner, int column, bool no_others, RowMap &out);

/** What a join calls the columns of @p from: their names after @p prefix. The call fails if @p items, the collection of the
 * input @p owner, has a column with one of them already. */
bool joined_names(OpCall &call, const Collection &items, int owner, const Collection &from, std::string_view prefix,
                  Vector<string> &out);
/** Adds the columns of the collection of @p input to @p out, whose rows are those that @p rows names, with the names of
 * joined_names(). False if the call has failed. */
bool join_columns(OpCall &call, int input, const RowMap &rows, const Vector<string> &names, Collection &out);

inline void give_column(OpCall &call, int output, const IdArrayPtr &rows, CellsPtr cells)
{
  call.give(output, make_object(ColumnValues(rows, std::move(cells))));
}

/* By file: column_ops.cc, vector_ops.cc and random_pick.cc. */
bool add_column_ops(OpTable &table, string &why);
bool add_vector_ops(OpTable &table, string &why);
bool add_random_pick(OpTable &table, string &why);

} // namespace ubertopo::proc
