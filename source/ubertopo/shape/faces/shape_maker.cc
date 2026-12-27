#include "ubertopo/shape/faces/shape_maker.h"

#include "ubertopo/proc/nodes/place/frame.h"

namespace ubertopo::shape {

using namespace proc;

/* ---- Columns ---- */

bool add_cell(CellsBuilder &out, CellType type, CellSource from)
{
  const Cells *cells = from.cells;
  switch (type) {
  case CellType::Bool:
    out.add_bool(cells && cells->boolean(from.row));
    return true;
  case CellType::Int:
    out.add_int(cells ? cells->whole(from.row) : 0);
    return true;
  case CellType::Float:
    out.add_float(cells ? cells->number(from.row) : 0);
    return true;
  case CellType::String:
    out.add_text(cells ? cells->text(from.row) : std::string_view());
    return true;
  case CellType::Ref:
    out.add_ref(cells ? (*cells->refs())[from.row] : PersistentId());
    return true;
  case CellType::Prototype:
    if (cells) {
      out.add_prototype(cells->prototypes()[cells->place(from.row)]);
    }
    return cells != nullptr;
  case CellType::Frame:
    add_frame(out, cells ? frame_in(*cells, from.row) : Frame());
    return true;
  case CellType::Vec2:
  case CellType::Vec3:
  case CellType::Vec4:
    break;
  }
  double v[kMaxCellNumbers] = {};
  for (int i = 0; cells && i < cell_numbers(type); i++) {
    v[i] = cells->number(from.row, i);
  }
  out.add_vector(v);
  return true;
}

static void add_value(CellsBuilder &out, FaceColumn column, const FaceValues &v)
{
  switch (column) {
  case FaceColumn::Class:
    return out.add_text(view(v.name));
  case FaceColumn::Material:
    return out.add_text(view(v.material));
  case FaceColumn::Thickness:
    return out.add_float(v.thickness);
  case FaceColumn::Corner:
    return out.add_text(view(v.corner));
  case FaceColumn::Storey:
    return out.add_ref(v.storey);
  case FaceColumn::Number:
    return out.add_int(v.number);
  case FaceColumn::Front:
    return out.add_ref(v.side[0]);
  case FaceColumn::Back:
    return out.add_ref(v.side[1]);
  case FaceColumn::Fills:
    return out.add_bool(v.fills);
  }
}

/* The old object if the new one is equal, so that both shapes share it. */
template <typename Ptr> static Ptr keep_equal(Ptr made, const Ptr &old)
{
  return old && made->hash() == old->hash() ? old : made;
}

/* The columns of a table hold plain pointers; this gives a shared one. */
static CellsPtr shared(const Cells *cells)
{
  return CellsPtr(cells);
}

/* ---- Points and faces ---- */

ShapeMaker::ShapeMaker(const Shape &from) : from_(&from), first_new_(from.faces().size())
{
  point_ids_ = from.point_ids()->all();
  points_.reserve_exact(size_t(from.places()->size()));
  for (int i = 0; i < from.places()->size(); i++) {
    points_.append((*from.places())[i]);
  }
}

int ShapeMaker::point(PersistentId id, StepPoint at)
{
  const auto key = [](StepPoint p) { return ident::derive(ident::tag::ProcKey, p.x, p.y, p.z); };
  if (point_at_.size() == 0) {
    for (int i = 0; i < int(points_.size()); i++) {
      point_at_.add(key(points_[i]), i);
    }
  }
  const Hash128 place = key(at);
  if (const int *found = point_at_.lookup_ptr(place)) {
    return *found;
  }
  const int number = int(points_.size());
  point_at_.add(place, number);
  point_ids_.append(id);
  points_.append(at);
  return number;
}

int ShapeMaker::add_face(PersistentId id, Hash128 draw_key, FaceValues values, FaceLoops loops)
{
  new_faces_.append(NewRow{id, draw_key});
  new_values_.append(std::move(values));
  new_loops_.append(std::move(loops));
  return faces() - 1;
}

const FaceValues *ShapeMaker::own_values(int face) const
{
  if (face >= first_new_) {
    return &new_values_[face - first_new_];
  }
  const int *at = values_at_.lookup_ptr(face);
  return at ? &changed_values_[*at] : nullptr;
}

const FaceLoops *ShapeMaker::own_loops(int face) const
{
  if (face >= first_new_) {
    return &new_loops_[face - first_new_];
  }
  const int *at = loops_at_.lookup_ptr(face);
  return at ? &changed_loops_[*at] : nullptr;
}

FaceValues ShapeMaker::values(int face) const
{
  if (const FaceValues *own = own_values(face)) {
    return *own;
  }
  FaceValues v;
  v.name = make_string(from_->face_class(face));
  v.material = make_string(from_->material(face));
  v.thickness = from_->thickness(face);
  v.corner = make_string(from_->corner(face));
  v.storey = (*from_->face_cells(FaceColumn::Storey)->refs())[face];
  v.number = from_->number(face);
  v.side[0] = from_->side(face, 0);
  v.side[1] = from_->side(face, 1);
  v.fills = from_->face_cells(FaceColumn::Fills)->boolean(face);
  return v;
}

void ShapeMaker::set_values(int face, FaceValues values)
{
  if (face >= first_new_) {
    new_values_[face - first_new_] = std::move(values);
  }
  else if (const int *at = values_at_.lookup_ptr(face)) {
    changed_values_[*at] = std::move(values);
  }
  else {
    values_at_.add(face, int(changed_values_.size()));
    changed_values_.append(std::move(values));
  }
}

FaceLoops ShapeMaker::loops(int face) const
{
  if (const FaceLoops *own = own_loops(face)) {
    return *own;
  }
  const Loops &all = *from_->loops();
  FaceLoops out;
  for (int loop = all.first_loop(face); loop < all.first_loop(face + 1); loop++) {
    Vector<int> points;
    for (int i = 0; i < all.size(loop); i++) {
      points.append(all.points(loop)[i]);
    }
    out.append(std::move(points));
  }
  return out;
}

void ShapeMaker::set_loops(int face, FaceLoops loops)
{
  if (face >= first_new_) {
    new_loops_[face - first_new_] = std::move(loops);
  }
  else if (const int *at = loops_at_.lookup_ptr(face)) {
    changed_loops_[*at] = std::move(loops);
  }
  else {
    loops_at_.add(face, int(changed_loops_.size()));
    changed_loops_.append(std::move(loops));
  }
}

void ShapeMaker::add_space(PersistentId id, Hash128 draw_key, SpaceValues values)
{
  new_spaces_.append(NewRow{id, draw_key});
  new_space_values_.append(std::move(values));
}

void ShapeMaker::remove_space(PersistentId id)
{
  removed_spaces_.add(id);
}

/* ---- The result ---- */

/* @p numbers gets the new number of each point, or -1 if no loop has it. */
void ShapeMaker::finish_points(IdArrayPtr &ids, PlacesPtr &places, Vector<int, 1> &numbers)
{
  numbers.resize(points_.size());
  std::fill(numbers.begin(), numbers.end(), -1);
  for (int face = 0; face < faces(); face++) {
    if (const FaceLoops *own = own_loops(face)) {
      for (const Vector<int> &loop : *own) {
        for (const int point : loop) {
          numbers[point] = 0;
        }
      }
      continue;
    }
    const Loops &all = *from_->loops();
    for (int loop = all.first_loop(face); loop < all.first_loop(face + 1); loop++) {
      for (int i = 0; i < all.size(loop); i++) {
        numbers[all.points(loop)[i]] = 0;
      }
    }
  }
  int used = 0;
  for (int i = 0; i < int(points_.size()); i++) {
    if (numbers[i] < 0) {
      continue;
    }
    point_ids_[used] = point_ids_[i];
    points_[used] = points_[i];
    numbers[i] = used++;
  }
  point_ids_.resize(size_t(used));
  points_.resize(size_t(used));
  ids = make_ids(std::move(point_ids_));
  places = PlacesPtr(litestl::alloc::New<Places>("proc object", std::move(points_)));
  if (from_) {
    ids = keep_equal(ids, from_->point_ids());
    places = keep_equal(places, from_->places());
  }
}

LoopsPtr ShapeMaker::finish_loops(const Vector<int, 1> &numbers) const
{
  Loops out;
  Vector<int> points;
  const auto add = [&](const int *from, int count) {
    points.clear();
    for (int i = 0; i < count; i++) {
      points.append(numbers[from[i]]);
    }
    out.add_loop(points.data(), count);
  };
  for (int face = 0; face < faces(); face++) {
    out.add_face();
    if (const FaceLoops *own = own_loops(face)) {
      for (const Vector<int> &loop : *own) {
        add(loop.data(), int(loop.size()));
      }
      continue;
    }
    const Loops &all = *from_->loops();
    for (int loop = all.first_loop(face); loop < all.first_loop(face + 1); loop++) {
      add(all.points(loop), all.size(loop));
    }
  }
  out.finish();
  LoopsPtr made(litestl::alloc::New<Loops>("proc object", std::move(out)));
  return from_ ? keep_equal(made, from_->loops()) : made;
}

bool ShapeMaker::finish_faces(Collection &out, string &why) const
{
  const int count = faces();
  if (from_ && new_faces_.size() == 0) {
    out = from_->faces();
    if (changed_values_.size() == 0) {
      return true;
    }
  }
  else {
    Rows rows(count);
    for (int face = 0; face < first_new_; face++) {
      rows.add((*from_->faces().ids())[face], (*from_->faces().draw_keys())[face]);
    }
    for (const NewRow &row : new_faces_) {
      rows.add(row.id, row.draw_key);
    }
    out = Collection(std::move(rows));
    /* those of the graph; the agreed ones come below */
    for (int i = 0; from_ && i < int(from_->faces().columns().size()); i++) {
      const Collection::Column &column = from_->faces().columns()[i];
      const auto source = [&](int row) {
        return row < first_new_ ? CellSource{column.cells.get(), row} : CellSource();
      };
      CellsPtr cells = gather_cells(column.cells->type(), count, source, why);
      if (!cells) {
        why = string("the faces have the column ");
        append_excerpt(why, view(column.name));
        append(why, " with prototypes, and a new face would have none; take it out with attr.remove before");
        return false;
      }
      out.set(view(column.name), std::move(cells));
    }
  }
  for (int c = 0; c < kFaceColumnCount; c++) {
    const Cells *old = from_ ? from_->face_cells(FaceColumn(c)) : nullptr;
    CellsBuilder cells(kFaceColumns[c].type, count);
    for (int face = 0; face < count; face++) {
      if (const FaceValues *own = own_values(face)) {
        add_value(cells, FaceColumn(c), *own);
      }
      else {
        add_cell(cells, kFaceColumns[c].type, CellSource{old, face});
      }
    }
    CellsPtr made = cells.finish(why);
    if (!made) {
      return false;
    }
    out.set(kFaceColumns[c].name, old ? keep_equal(made, shared(old)) : made);
  }
  return true;
}

Collection ShapeMaker::finish_spaces() const
{
  if (from_ && new_spaces_.size() == 0 && removed_spaces_.size() == 0) {
    return from_->spaces();
  }
  Vector<int, 1> kept;
  for (int i = 0; from_ && i < from_->spaces().size(); i++) {
    if (!removed_spaces_.contains((*from_->spaces().ids())[i])) {
      kept.append(i);
    }
  }
  const int count = int(kept.size() + new_spaces_.size());
  Rows rows(count);
  CellsBuilder name(CellType::String, count), storey(CellType::Ref, count), number(CellType::Int, count);
  for (const int i : kept) {
    rows.add((*from_->spaces().ids())[i], (*from_->spaces().draw_keys())[i]);
    name.add_text(from_->space_cells(SpaceColumn::Class)->text(i));
    storey.add_ref((*from_->space_cells(SpaceColumn::Storey)->refs())[i]);
    number.add_int(from_->space_cells(SpaceColumn::Number)->whole(i));
  }
  for (int i = 0; i < int(new_spaces_.size()); i++) {
    rows.add(new_spaces_[i].id, new_spaces_[i].draw_key);
    name.add_text(view(new_space_values_[i].name));
    storey.add_ref(new_space_values_[i].storey);
    number.add_int(new_space_values_[i].number);
  }
  string why;
  Collection out(std::move(rows));
  out.set(kSpaceColumns[int(SpaceColumn::Class)].name, name.finish(why));
  out.set(kSpaceColumns[int(SpaceColumn::Storey)].name, storey.finish(why));
  out.set(kSpaceColumns[int(SpaceColumn::Number)].name, number.finish(why));
  return out;
}

ObjectPtr ShapeMaker::finish(string &why)
{
  IdArrayPtr ids;
  PlacesPtr places;
  Vector<int, 1> numbers;
  finish_points(ids, places, numbers);
  Collection table{Rows()};
  if (!finish_faces(table, why)) {
    return ObjectPtr();
  }
  Shape made(std::move(ids), std::move(places), finish_loops(numbers), std::move(table), finish_spaces());
  return check_shape(made, why) ? make_object(std::move(made)) : ObjectPtr();
}

} // namespace ubertopo::shape
