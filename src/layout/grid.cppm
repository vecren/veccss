module veccss:layout.grid;
import rstd;
import :model;
import :css;

using namespace rstd::prelude;

namespace veccss::grid {
struct Cell {
    NodeId id;
    Index row, column, span, row_span;
};

struct LengthResolver;
class TrackList;

class Placement {
    struct Interval {
        Index start, end;
    };
    Vec<Vec<Interval>> occupied_;
    auto next_free_in_row(Index row, Index start, Index span) const -> Index;
    auto next_free(Index row, Index start, const Cell &cell) const -> Index;
    void occupy_row(Index row, Index column, Index span);
    void occupy(const Cell &cell);

  public:
    Vec<Cell> cells;
    Index rows, columns;

    Placement(Index row_count, Index column_count) : rows(row_count), columns(column_count) {}
    void add(NodeId id, const GridStyle &position, const TrackList &row_list, const TrackList &column_list);

    // Definite items reserve their full spans before auto-placement.
    auto resolve() -> bool;
    void transpose();
};

struct Track {
    Scalar size {}, offset {}, fraction {};
    Option<Scalar> maximum;
    Index preceding {};
    Option<GridTrack::Intrinsic> intrinsic;
    bool automatic { true }, automatic_minimum { true }, collapsed {};
    auto content_sized() const -> bool { return automatic_minimum || intrinsic || fraction > 0; }
    auto zero_flex() const -> bool { return !automatic && automatic_minimum && fraction == 0; }
};

class Axis {
    Vec<Track> tracks_;
    Scalar gap_;
    Index visible_ {};

  public:
    Axis(Index count, const TrackList &specified, Scalar gap, Option<Scalar> available, LengthResolver resolve,
         slice<Cell> cells, bool columns, GridTrack implicit = {});
    auto operator[](Index line) -> Track & { return tracks_[usize(line - 1)]; }
    auto count() const -> Index { return visible_; }
    auto definite_extent(Index line, Index span) -> Option<Scalar>;
    void accommodate(Index line, Index span, Scalar size);
    auto extent(Index line, Index span, Scalar extra) -> Scalar;
    auto distribute(Option<Scalar> available, bool stretch, bool min_content = false) -> Scalar;
};
} // namespace veccss::grid

namespace veccss::layout_detail {
struct GridLayout {
    grid::Placement placement;
    Vec<NodeId> positioned;
    grid::Axis columns, rows;
    Scalar width, row_gap;
};
} // namespace veccss::layout_detail
