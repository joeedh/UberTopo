#pragma once

/* The poses of assembly.place: each copy of an assembly can have its own values for the joints
 * (docs/plans/2026-12-28-small-site/poses.md). Everything here is calculated in the space of the original, before the
 * frame of the copy applies. So a copy has the bits of an original that was made in that pose and then copied. */

#include "ubertopo/proc/nodes/place/assembly.h"
#include "ubertopo/proc/nodes/place/joint.h"

namespace ubertopo::proc {

/** The parts of an assembly in one list, by table and then by row, each with the part that it stands on. It points into
 * the assembly, which has to stay. */
struct AssemblyParts {
  struct Part {
    int table = 0, row = 0;
    /** The part that it is attached to, or on whose connector it was placed. -1 if the assembly doesn't have it. */
    int parent = -1;
  };
  const AssemblyTables *tables = nullptr;
  /** By table. */
  Vector<Placements, 1> items;
  /** By table: which part its first row is. */
  Vector<int, 1> first;
  Vector<Part, 1> parts;
  litestl::util::Map<PersistentId, int> places;

  int size() const { return int(parts.size()); }
  const Placements &items_of(int part) const { return items[parts[part].table]; }
  Frame frame(int part) const { return items_of(part).frame(parts[part].row); }
  PersistentId id(int part) const { return items_of(part).id(parts[part].row); }
  /** The part with that id, or -1. */
  int find(PersistentId id) const;
};
/** Reads the assembly of @p input. The call fails, and the result is false, if a table has a second column of frames,
 * which would stay where it is. */
bool read_parts(OpCall &call, int input, AssemblyParts &out);
/** For a message: `row 3 (id …) of "arms"`. */
void append_part(string &out, const AssemblyParts &from, int part);

/** What the list `poses` says, and where it puts the parts. */
class AssemblyPoses {
public:
  /** A part with a joint that the list names, or with such a joint somewhere between it and the ground. */
  struct Move {
    int part = 0;
    /** The entry for its own joint, or -1. */
    int entry = -1;

    /* For the copy of the last call of set_copy(): */
    /** The value of its joint. Only if there is an entry. */
    double value = 0;
    /** In the space of the original. */
    Frame frame;

  private:
    friend class AssemblyPoses;
    /* Whether it stands elsewhere than in the original. */
    bool has_moved = false;
    /* The move of the part that it stands on, or -1 if that part never moves. */
    int parent = -1;
    Frame parent_frame;
    /* A part that was only placed uses `there` and `parent_mirrored`. */
    bool is_attached = false;
    Attachment attachment;
    /* In the original: its joint's value, its frame, and how far it is from where its connector would put it, if
     * something moved it after it was attached. */
    double first_value = 0;
    Frame first_frame;
    bool is_off = false;
    Frame off;

    Frame on_parent(const Frame &parent) const;
  };

  /** Reads the entries, which are the input @p before and the first parameter, and finds their joints and their columns
   * in @p frames, the input @p input. All of that is checked even if there are no frames. @p from and @p frames have to
   * stay. False if the call has failed. */
  bool read(OpCall &call, int before, const AssemblyParts &from, const Placements &frames, int input);
  /** Calculates the moves for the copy on the row @p copy of the frames. False if the call has failed. */
  bool set_copy(OpCall &call, int copy);

  int entry_count() const { return int(entries_.size()); }
  /** Each after the one that it stands on. All other parts stay where they are in every copy. */
  const Vector<Move, 1> &moves() const { return moves_; }

private:
  struct Entry {
    std::string_view joint;
    double times = 1, plus = 0;
    const Cells *numbers = nullptr;

    double value(int copy) const;
  };
  const AssemblyParts *from_ = nullptr;
  const Placements *frames_ = nullptr;
  int input_ = 0;
  /* It has the texts of the entries. */
  ListPtr list_;
  Vector<Entry> entries_;
  Vector<Move, 1> moves_;

  bool find_joints(OpCall &call, Vector<int, 1> &entry_of) const;
  bool find_moves(OpCall &call, const Vector<int, 1> &entry_of);
  bool find_connectors(OpCall &call, Move &m) const;
};

} // namespace ubertopo::proc
