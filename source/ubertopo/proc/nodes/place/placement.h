#pragma once

/* Placements: rows of a collection that say where things stand (docs/plans/2026-12-24-placement-record/record.md).
 * A row is an instance of a prototype, or only a frame, such as a station or a connector. Some columns have an agreed
 * name and type. All others belong to the user, and the ops carry them along.
 *
 * A frame is always in the space of the collection, and never relative to another row. */

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/prototype.h"

namespace ubertopo::proc {

/** A `frame`. The only column that every placement has. */
inline constexpr const char *kFrameColumn = "frame";
/** A `prototype`. An instance has it. */
inline constexpr const char *kPrototypeColumn = "prototype";
/** A `bool`: left and right are swapped before the frame applies. Without the column nothing is mirrored. */
inline constexpr const char *kMirroredColumn = "mirrored";
/** A `float`: how many times as large as its prototype an instance is, the same in all directions. Without the column
 * every size is 1. */
inline constexpr const char *kScaleColumn = "scale";
inline constexpr double kLeastScale = 0.01, kMostScale = 100;
/** A `ref` to the instance on whose connector the row stands, and the name of that connector. They belong together. */
inline constexpr const char *kConnectorOfColumn = "connector_of";
inline constexpr const char *kConnectorColumn = "connector";
/** The connector's kind. It can be there alone. */
inline constexpr const char *kConnectorKindColumn = "connector_kind";
/** What place.mate writes. The four belong together: a `ref` to the parent (null: not attached), the names of the
 * parent's connector and of the part's own, and the gap between the two in metres. */
inline constexpr const char *kAttachedToColumn = "attached_to";
inline constexpr const char *kAttachedConnectorColumn = "attached_connector";
inline constexpr const char *kMateConnectorColumn = "mate_connector";
inline constexpr const char *kMateOffsetColumn = "mate_offset";
/** What place.joint writes besides those four. The five belong together, and a table without an attachment can't have
 * them: the kind (joint.h), the joint's value, the least and the most that it can be, and its name, which may be
 * empty. The numbers are floats, in degrees or metres. */
inline constexpr const char *kMateColumn = "mate";
inline constexpr const char *kMateValueColumn = "mate_value";
inline constexpr const char *kMateMinColumn = "mate_min";
inline constexpr const char *kMateMaxColumn = "mate_max";
inline constexpr const char *kMateNameColumn = "mate_name";

/** Where an instance has the points of its prototype: they are multiplied by @p scale, then y becomes -y if it is
 * mirrored, and then the frame applies. */
FrameMatrix placement_matrix(const Frame &f, bool mirrored, double scale);

/** A collection of placements whose agreed columns were checked. It points into the collection, which has to stay. */
struct Placements {
  /** Null if the check failed. */
  const Collection *items = nullptr;
  const Cells *frames = nullptr;
  /** Each of the others is null if the collection doesn't have the column. */
  const Cells *prototypes = nullptr;
  const Cells *mirrored = nullptr;
  const Cells *connector_of = nullptr;
  const Cells *connector = nullptr;
  const Cells *connector_kind = nullptr;
  const Cells *attached_to = nullptr;
  const Cells *attached_connector = nullptr;
  const Cells *mate_connector = nullptr;
  const Cells *mate_offset = nullptr;
  const Cells *scales = nullptr;
  const Cells *mate = nullptr;
  const Cells *mate_value = nullptr;
  const Cells *mate_min = nullptr;
  const Cells *mate_max = nullptr;
  const Cells *mate_name = nullptr;

  explicit operator bool() const
  {
    return items != nullptr;
  }
  int size() const
  {
    return items->size();
  }
  PersistentId id(int row) const
  {
    return (*items->ids())[row];
  }
  Frame frame(int row) const
  {
    return frame_in(*frames, row);
  }
  bool is_mirrored(int row) const
  {
    return mirrored && mirrored->boolean(row);
  }
  double scale(int row) const
  {
    return scales ? scales->number(row) : 1;
  }
  /** Only if there is a column of prototypes. */
  const Prototype &prototype(int row) const
  {
    return prototype_in(*prototypes, row);
  }
  /** Where the points of the prototype go. For a mirrored row the determinant is negative. */
  FrameMatrix matrix(int row) const
  {
    return placement_matrix(frame(row), is_mirrored(row), scale(row));
  }
  /** Where a frame is that lies on the row's part, in the space of the collection. Its position is in metres along the
   * part's own axes, and the size of the row doesn't change it. So a point of the prototype has to be multiplied by
   * scale() first, as own_connector() does it. The result isn't finite if the position is too large. */
  Frame frame_on(int row, const Frame &own) const;
  /** Where the connector @p c of the row's prototype lies on the row's part, for frame_on(). Its position grows with the
   * part, and its directions stay. */
  Frame own_connector(int row, const Connector &c) const;
  /** Where that connector is in the space of the collection. The mirrored flag of such a frame is that of the row. */
  Frame connector_frame(int row, const Connector &c) const
  {
    return frame_on(row, own_connector(row, c));
  }
};

/** What the absence of an agreed column means: the number, the text, and for a flag and a ref always false and null. A
 * frame and a prototype have no such value. */
struct AbsentValue {
  double number = 0;
  const char *text = "";
};
/** Whether @p name is an agreed column, and then the type that it has to have and what a row without it has. The column
 * `copy_of` isn't one of them: place.connectors takes the agreed columns out, but keeps that one. */
bool find_agreed_column(std::string_view name, CellType &type, AbsentValue &absent);

/** Whether every row has to have a prototype. */
enum class PlacementRows : uint8_t { FramesOnly, Instances };

/** Finds the agreed columns of @p items and checks them: their types, columns that belong together, sizes that are too
 * small or too large, kinds of joints, and names that are reserved for later. The values of joints aren't compared with
 * their limits: read_assembly() does that. @p name is what the message calls the collection. If
 * something is wrong, the result is false and @p why says it. */
bool read_placements(const Collection &items, std::string_view name, PlacementRows rows, Placements &out, string &why);
/** The same for the collection of @p input. If something is wrong, the call fails and the result is false. */
Placements read_placements(OpCall &call, int input, PlacementRows rows);

/** The run ends with `OP: row 3 (id …): ` and then @p what. */
void fail_placement(OpCall &call, const Placements &items, int row, std::string_view what, int input);

/** Whether a row isn't attached to another one, for an op that would move the part and leave the attachment behind. If it
 * is, the call fails, and the message says how to detach it. */
bool is_free_row(OpCall &call, const Placements &items, int row, int input);

/** For an op that changes frames: whether `frame` is the only column of frames in @p input. Another one would stay
 * where it is. If there is one, the call fails and names it. */
bool only_one_frame(OpCall &call, int input);

/** The connector @p name of the row's prototype. The call fails, and the result is null, if there is none. The items
 * have prototypes and come from @p input. */
const Connector *needs_connector(OpCall &call, const Placements &items, int row, std::string_view name, int input);

/** For a message: `no connector "seat"; it has "base", "inner"`. */
void append_no_connector(string &out, const Prototype &prototype, std::string_view name);

/** Takes out the columns of joints, for an op that attaches the parts in another way. */
void remove_joint(Collection &items);
/** Takes out the columns of an attachment with those of joints. */
void remove_attachment(Collection &items);

/** The frame @p connector, moved by @p gap metres along its z direction, away from the part. place.mate puts the other
 * connector there. The frame comes from Placements::own_connector(), so the size of the part doesn't change the gap. */
Frame with_gap(const Frame &connector, double gap);

/** Adds a frame that an op calculated for a row of @p items, which come from @p input. The call fails, and the result
 * is false, if the frame isn't finite. */
bool add_new_frame(OpCall &call, CellsBuilder &frames, const Placements &items, int row, const Frame &f, int input);

/** The enum of place.mate. Its only item is `fastened`. */
inline constexpr const char *kMateType = "mate";

/** Adds the enum `mate` and the ops place.set, place.at, place.connectors, place.mate, place.move, place.offset and
 * place.turn. The table needs the types `coll`, `column`, `frame` and `proto` first (add_prototype_ops()). */
bool add_placement_ops(OpTable &table, string &why);

/* By file: place_mate.cc and place_move.cc. */
bool add_place_mate(OpTable &table, string &why);
/** The enum of place.joint: `revolute` and `slider`. */
inline constexpr const char *kJointType = "joint";
/** Adds the enum `joint` and the op place.joint. The table needs add_placement_ops() first, which doesn't call this
 * function, so that the ops before it keep their places in the table. */
bool add_place_joint(OpTable &table, string &why);
bool add_place_moves(OpTable &table, string &why);
/** Adds an exact op whose only output is the collection `items`. */
bool add_place_op(OpTable &table, const char *name, Vector<InputDef> inputs, OpFn fn, string &why,
                  Vector<ParamDef> params = {});

} // namespace ubertopo::proc
