module veccss:layout.grid;
import :model;
import :css;

using namespace rstd::prelude;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss::grid {
struct Cell {
    NodeId id;
    Index row, column;
};

class Placement {
    rstd::collections::HashSet<usize> occupied_;

    auto occupy(Index row, Index column) -> bool {
        return occupied_.insert(usize(row - 1) * usize(GridStyle::track_limit) + usize(column - 1));
    }

  public:
    Vec<Cell> cells;
    Index rows, columns;

    explicit Placement(const GridStyle &grid)
        : rows(Index(grid.rows.len().to_primitive())), columns(Index(grid.columns.len().to_primitive())) {}

    void add(NodeId id, const GridStyle &position) {
        const auto row = min(position.row, GridStyle::track_limit);
        const auto column = min(position.column, GridStyle::track_limit);
        cells.push({ id, row, column });
        rows = max(rows, row);
        columns = max(columns, column);
        if (row && column)
            occupy(row, column);
    }

    // Reserve definite cells before flowing items into holes, preserving paint order.
    auto resolve() -> bool {
        if (columns > GridStyle::track_limit || rows > GridStyle::track_limit)
            return false;
        if (cells.is_empty())
            return true;
        Vec<Index> cursors;
        cursors.resize(usize(rows), Index(1));
        for (auto &cell : cells) {
            if (!cell.row || cell.column)
                continue;
            auto &cursor = cursors[usize(cell.row - 1)];
            while (cursor <= GridStyle::track_limit && !occupy(cell.row, cursor))
                ++cursor;
            if (cursor > GridStyle::track_limit)
                return false;
            cell.column = cursor++;
            columns = max(columns, cell.column);
        }
        columns = max(1u, columns);
        Index row = 1, column = 1;
        for (auto &cell : cells) {
            if (cell.row)
                continue;
            if (cell.column) {
                if (cell.column < column)
                    ++row;
                column = cell.column;
                while (row <= GridStyle::track_limit && !occupy(row, column))
                    ++row;
            } else {
                while (row <= GridStyle::track_limit) {
                    if (column > columns) {
                        column = 1;
                        ++row;
                    } else if (occupy(row, column)) {
                        break;
                    } else {
                        ++column;
                    }
                }
            }
            if (row > GridStyle::track_limit)
                return false;
            cell.row = row;
            cell.column = column;
            rows = max(rows, row);
        }
        return true;
    }
};

struct Track {
    Scalar size {}, offset {}, fraction {};
    bool automatic { true };
};

class Axis {
    Vec<Track> tracks_;
    Scalar gap_;

  public:
    Axis(Index count, slice<GridTrack> specified, Scalar gap, Option<Scalar> available, auto resolve)
        : gap_(gap) {
        tracks_.resize(usize(count), Track {});
        for (usize i {}; i < specified.len(); ++i) {
            auto &track = tracks_[i];
            const auto &rule = specified[i];
            if (rule.size.unit == LengthUnit::Auto || (!available && rule.size.unit == LengthUnit::Percent))
                continue;
            track.automatic = false;
            track.fraction = rule.fraction;
            track.size = resolve(rule.size, available.unwrap_or(0.));
        }
    }

    auto operator[](Index line) -> Track & { return tracks_[usize(line - 1)]; }

    auto distribute(Option<Scalar> available, bool stretch, bool shrink) -> Scalar {
        if (tracks_.is_empty())
            return 0;
        Scalar fixed = gap_ * Scalar(tracks_.len().to_primitive() - 1);
        Scalar intrinsic {}, count {}, factors {}, fraction {};
        for (const auto &track : tracks_) {
            if (track.automatic) {
                ++count;
                intrinsic += track.size;
            } else if (track.fraction > 0) {
                factors += track.fraction;
                fraction = max(fraction, track.size / max(1., track.fraction));
            } else {
                fixed += track.size;
            }
        }
        Scalar scale = 1, extra {};
        if (available) {
            const auto free = *available - fixed - intrinsic;
            if (shrink && free < 0 && intrinsic > 0)
                scale = max(0., *available - fixed) / intrinsic;
            fraction = max(0., free) / max(1., factors);
            if (stretch && count > 0)
                extra = max(0., free - factors * fraction) / count;
        }
        Scalar offset {};
        for (auto &track : tracks_) {
            if (track.automatic)
                track.size = track.size * scale + extra;
            else if (track.fraction > 0)
                track.size = max(track.size, fraction * track.fraction);
            track.offset = offset;
            offset += track.size + gap_;
        }
        return offset - gap_;
    }
};
} // namespace veccss::grid
