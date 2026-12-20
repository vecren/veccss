module veccss:layout.grid;
import :model;
import :css;

using namespace rstd::prelude;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss::grid {
struct Cell {
    NodeId id;
    Index row, column, span;
};

class TrackList {
    slice<GridTrack> tracks_;
    GridRepeat repeat_;
    Index additional_ {};

  public:
    TrackList(slice<GridTrack> tracks, GridRepeat repeat, Scalar gap, Option<Scalar> available, auto resolve, Scalar minimum = 0)
        : tracks_(tracks), repeat_(repeat) {
        if (!repeat.count || (!available && minimum <= 0))
            return;
        const auto basis = available.unwrap_or(Scalar(minimum));
        Scalar fixed {}, pattern {};
        for (Index i {}; i < tracks.len().to_primitive(); ++i) {
            const auto &track = tracks[usize(i)];
            auto size = resolve(track.size, basis);
            if (track.maximum)
                size = max(size, resolve(*track.maximum, basis));
            if (i >= repeat.first && i < repeat.first + repeat.count)
                pattern += max(1., size) + gap;
            else
                fixed += size + gap;
        }
        const auto limit = (GridStyle::track_limit - count()) / repeat.count;
        const auto count_needed = (basis + gap - fixed) / pattern;
        const auto repetitions = min(Scalar(limit + 1), max(1., available ? count_needed : f64(count_needed).ceil().to_primitive()));
        additional_ = (Index(repetitions) - 1) * repeat.count;
    }

    auto count() const -> Index { return Index(tracks_.len().to_primitive()) + additional_; }
    auto collapsible(Index i) const -> bool {
        return repeat_.fit && i >= repeat_.first && i < repeat_.first + repeat_.count + additional_;
    }
    auto operator[](Index i) const -> const GridTrack & {
        if (i >= repeat_.first + repeat_.count + additional_)
            i -= additional_;
        else if (i >= repeat_.first)
            i = repeat_.first + (i - repeat_.first) % repeat_.count;
        return tracks_[usize(i)];
    }
};

class Placement {
    struct Interval {
        Index start, end;
    };
    Vec<Vec<Interval>> occupied_;
    Index explicit_columns_;

    auto next_free(Index row, Index start, Index span) const -> Index {
        if (usize(row) > occupied_.len())
            return start;
        for (const auto &range : occupied_[usize(row - 1)]) {
            if (start + span <= range.start)
                break;
            start = max(start, range.end);
        }
        return start;
    }

    void occupy(Index row, Index column, Index span) {
        while (occupied_.len() < usize(row))
            occupied_.push(Vec<Interval> {});
        auto &ranges = occupied_[usize(row - 1)];
        Interval range { column, column + span };
        usize i {};
        while (i < ranges.len() && ranges[i].end < range.start)
            ++i;
        while (i < ranges.len() && ranges[i].start <= range.end) {
            const auto old = ranges.remove(i);
            range.start = min(range.start, old.start);
            range.end = max(range.end, old.end);
        }
        ranges.insert(i, rstd::move(range));
    }

  public:
    Vec<Cell> cells;
    Index rows, columns;

    Placement(Index row_count, Index column_count)
        : explicit_columns_(column_count), rows(row_count), columns(column_count) {}

    void add(NodeId id, const GridStyle &position) {
        auto line = [&](int n) -> Index {
            return n < 0 ? Index(max(1, int(explicit_columns_) + 2 + n)) : Index(n);
        };
        const auto row = min(position.row, GridStyle::track_limit);
        auto column = line(position.column);
        const auto end = line(position.column_end);
        auto span = max(1u, position.column_start_span ? position.column_start_span : position.column_end_span);
        if (column && end) {
            span = max(1u, max(column, end) - min(column, end));
            column = min(column, end);
        } else if (end) {
            column = end > span ? end - span : 1u;
        }
        cells.push({ id, row, column, span });
        rows = max(rows, row);
        columns = max(columns, (column ? column - 1 : 0) + span);
        if (row && column)
            occupy(row, column, span);
    }

    // Definite items reserve their full spans before auto-placement.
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
            cell.column = next_free(cell.row, cursor, cell.span);
            cursor = cell.column + cell.span;
            if (cursor - 1 > GridStyle::track_limit)
                return false;
            occupy(cell.row, cell.column, cell.span);
            columns = max(columns, cursor - 1);
        }
        Index row = 1, column = 1;
        for (auto &cell : cells) {
            if (cell.row)
                continue;
            if (cell.column) {
                if (cell.column < column)
                    ++row;
                column = cell.column;
                while (row <= GridStyle::track_limit && next_free(row, column, cell.span) != column)
                    ++row;
            } else {
                while (row <= GridStyle::track_limit) {
                    column = next_free(row, column, cell.span);
                    if (column + cell.span - 1 <= columns)
                        break;
                    column = 1;
                    ++row;
                }
            }
            if (row > GridStyle::track_limit)
                return false;
            cell.row = row;
            cell.column = column;
            occupy(row, column, cell.span);
            rows = max(rows, row);
        }
        return true;
    }
};

struct Track {
    Scalar size {}, offset {}, fraction {};
    Option<Scalar> maximum;
    Index preceding {};
    Option<GridTrack::Intrinsic> intrinsic;
    bool automatic { true }, automatic_minimum { true }, collapsed {};

    auto content_sized() const -> bool { return automatic_minimum || intrinsic || fraction > 0; }
};

class Axis {
    Vec<Track> tracks_;
    Scalar gap_;
    Index visible_ {};

  public:
    Axis(Index count, const TrackList &specified, Scalar gap, Option<Scalar> available, auto resolve,
         slice<Cell> cells, bool columns, GridTrack implicit = {})
        : gap_(gap) {
        tracks_.resize(usize(count), Track {});
        for (Index i {}; i < count; ++i) {
            auto &track = tracks_[usize(i)];
            const auto &rule = i < specified.count() ? specified[i] : implicit;
            track.collapsed = specified.collapsible(i);
            if (!rule.intrinsic && (rule.size.unit == LengthUnit::Auto || (!available && rule.size.unit == LengthUnit::Percent)))
                continue;
            track.automatic = false;
            track.intrinsic = rule.intrinsic;
            track.automatic_minimum = !rule.fixed_minimum && !rule.intrinsic;
            track.fraction = rule.fraction;
            track.size = resolve(rule.size, available.unwrap_or(0.));
            if (rule.maximum)
                track.maximum = Some(max(track.size, resolve(*rule.maximum, available.unwrap_or(0.))));
        }
        for (const auto &cell : cells) {
            const auto line = columns ? cell.column : cell.row;
            const auto span = columns ? cell.span : 1u;
            for (Index i {}; i < span; ++i)
                (*this)[line + i].collapsed = false;
        }
        for (auto &track : tracks_) {
            track.preceding = visible_;
            if (!track.collapsed)
                ++visible_;
        }
    }

    auto operator[](Index line) -> Track & { return tracks_[usize(line - 1)]; }
    auto count() const -> Index { return visible_; }
    auto extent(Index line, Index span, Scalar extra) -> Scalar {
        const auto &last = (*this)[line + span - 1];
        return last.offset + last.size - (*this)[line].offset + extra * (span - 1);
    }

    auto distribute(Option<Scalar> available, bool stretch, bool min_content = false) -> Scalar {
        if (!visible_)
            return 0;
        Scalar fixed = gap_ * Scalar(visible_ - 1);
        Scalar count {}, factors {}, fraction {}, minimum {}, growable {};
        for (const auto &track : tracks_) {
            if (track.collapsed)
                continue;
            if (track.fraction > 0) {
                factors += track.fraction;
                minimum += track.size;
                if (!min_content)
                    fraction = max(fraction, track.size / max(1., track.fraction));
            } else {
                fixed += track.size;
                if (track.automatic)
                    ++count;
                if (track.maximum && *track.maximum > track.size)
                    ++growable;
            }
        }
        Scalar extra {};
        if (available) {
            auto free = *available - fixed;
            while (growable > 0 && free > minimum) {
                const auto share = (free - minimum) / growable;
                bool limited {};
                for (auto &track : tracks_) {
                    if (!track.collapsed && track.maximum && track.size < *track.maximum) {
                        const auto growth = min(share, *track.maximum - track.size);
                        track.size += growth;
                        free -= growth;
                        if (track.size >= *track.maximum) {
                            --growable;
                            limited = true;
                        }
                    }
                }
                if (!limited)
                    break;
            }
            // A flexible track below its minimum is fixed before sharing the remaining space.
            for (;;) {
                fraction = max(0., free) / max(1., factors);
                bool limited {};
                for (auto &track : tracks_) {
                    if (!track.collapsed && track.fraction > 0 && track.size > fraction * track.fraction) {
                        free -= track.size;
                        factors -= track.fraction;
                        track.fraction = 0;
                        limited = true;
                    }
                }
                if (!limited)
                    break;
            }
            if (stretch && count > 0)
                extra = max(0., free - factors * fraction) / count;
        }
        Scalar offset {};
        for (auto &track : tracks_) {
            track.offset = offset;
            if (track.collapsed) {
                track.size = 0;
                continue;
            }
            if (track.automatic)
                track.size += extra;
            else if (track.fraction > 0)
                track.size = max(track.size, fraction * track.fraction);
            offset += track.size + gap_;
        }
        return offset - gap_;
    }
};
} // namespace veccss::grid
