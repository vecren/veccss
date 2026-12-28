module veccss;
import rstd;
import :layout;
import :layout.geometry;
import :layout.document;
import :layout.grid;

using namespace rstd::prelude;
using namespace rstd::literals;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss::grid {
struct LengthResolver {
    Scalar font;

    auto operator()(Length length, Scalar basis) const -> Scalar {
        return max(0., length.used(basis, font));
    }
};

class TrackList {
    slice<GridTrack> tracks_;
    GridRepeat repeat_;
    const GridLineList &names_;
    Index additional_ {}, leading_ {};

    auto named_line(ref<str> name, Index ordinal, bool reverse, int boundary) const -> int {
        const int last = int(count()) + 1;
        Vec<u8> matches;
        if (names_)
            for (const auto &entry : **names_) {
                for (const auto &candidate : *entry.names) {
                    if (candidate.as_str() != name)
                        continue;
                    if (matches.is_empty())
                        matches.resize(usize(last + 1), u8());
                    const auto first = entry.offset + 1;
                    if (entry.repeated) {
                        for (Index i {}; i <= additional_; i += repeat_.count)
                            matches[usize(first + i)] = u8(1);
                    } else {
                        const bool after = entry.offset >= repeat_.first + repeat_.count;
                        matches[usize(first + (after ? additional_ : 0))] = u8(1);
                    }
                    break;
                }
            }
        if (reverse) {
            const auto trailing = Index(max(0, boundary - last - 1));
            if (ordinal <= trailing)
                return boundary - int(ordinal);
            ordinal -= trailing;
            for (int line = min(boundary - 1, last); line > 0 && !matches.is_empty(); --line)
                if (matches[usize(line)] != u8() && !--ordinal)
                    return line;
            return min(1, boundary) - int(ordinal);
        }
        const auto leading = Index(max(0, -boundary));
        if (ordinal <= leading)
            return boundary + int(ordinal);
        ordinal -= leading;
        for (int line = max(1, boundary + 1); line <= last && !matches.is_empty(); ++line)
            if (matches[usize(line)] != u8() && !--ordinal)
                return line;
        return max(last, boundary) + int(ordinal);
    }

    auto line(int n, const GridLineName &name, bool end) const -> Option<int> {
        if (!name)
            return n ? Some(n < 0 ? int(count()) + 2 + n : n) : None<int>();
        const auto label = (*name)->as_str();
        if (!n) {
            auto edge = String::make(label);
            edge.push_str(end ? "-end"_str : "-start"_str);
            const auto found = named_line(edge.as_str(), 1, false, 0);
            if (found <= int(count()) + 1)
                return Some(int(found));
        }
        return Some(named_line(label, Index(n < 0 ? -n : max(n, 1)), n < 0, n < 0 ? int(count()) + 2 : 0));
    }

  public:
    TrackList(slice<GridTrack> tracks, GridRepeat repeat, const GridLineList &names, Scalar gap, Option<Scalar> available, LengthResolver resolve, Scalar minimum = 0)
        : tracks_(tracks), repeat_(repeat), names_(names) {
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
    struct Range {
        Option<int> first;
        Index span;
    };
    auto range(int start, int end, const GridLineName &start_name, const GridLineName &end_name,
               Index start_span, Index end_span) -> Range {
        const auto a = start_span ? None<int>() : line(start, start_name, false);
        const auto b = end_span ? None<int>() : line(end, end_name, true);
        auto definite = [&](int first, int last) -> Range {
            leading_ = max(leading_, Index(max(0, 1 - first)));
            return { Some(first), Index(max(1, last - first)) };
        };
        if (a && b)
            return definite(min(*a, *b), max(*a, *b));
        if (b) {
            const auto span = max(1u, start_span);
            const auto first = start_span && start_name ? named_line((*start_name)->as_str(), span, true, *b) : *b - int(span);
            return definite(first, *b);
        }
        if (a) {
            const auto last = end_span && end_name ? named_line((*end_name)->as_str(), end_span, false, *a) : *a + int(max(1u, end_span));
            return definite(*a, last);
        }
        const bool named_span = start_span ? start_name.is_some() : end_name.is_some();
        return { None(), named_span ? 1u : max(1u, start_span ? start_span : end_span) };
    }
    // Translate only after all items have established the implicit tracks before line one.
    auto translate(const Range &range) const -> Index { return range.first ? Index(*range.first + int(leading_)) : 0; }
    auto extent() const -> Index { return count() + leading_; }
    auto collapsible(Index i) const -> bool {
        return repeat_.fit && i >= leading_ + repeat_.first && i < leading_ + repeat_.first + repeat_.count + additional_;
    }
    auto track(Index i, const GridTrack &implicit) const -> const GridTrack & {
        if (i < leading_ || i >= extent())
            return implicit;
        i -= leading_;
        if (i >= repeat_.first + repeat_.count + additional_)
            i -= additional_;
        else if (i >= repeat_.first)
            i = repeat_.first + (i - repeat_.first) % repeat_.count;
        return tracks_[usize(i)];
    }
};

auto Placement::next_free_in_row(Index row, Index start, Index span) const -> Index {
    if (usize(row) > occupied_.len())
        return start;
    for (const auto &range : occupied_[usize(row - 1)]) {
        if (start + span <= range.start)
            break;
        start = max(start, range.end);
    }
    return start;
}

auto Placement::next_free(Index row, Index start, const Cell &cell) const -> Index {
    for (;;) {
        const auto candidate = start;
        for (Index i {}; i < cell.row_span; ++i)
            start = next_free_in_row(row + i, start, cell.span);
        if (start == candidate)
            return start;
    }
}

void Placement::occupy_row(Index row, Index column, Index span) {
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

void Placement::occupy(const Cell &cell) {
    for (Index i {}; i < cell.row_span; ++i)
        occupy_row(cell.row + i, cell.column, cell.span);
}

void Placement::add(Cell cell) {
    rows = max(rows, (cell.row ? cell.row - 1 : 0) + cell.row_span);
    columns = max(columns, (cell.column ? cell.column - 1 : 0) + cell.span);
    cells.push(rstd::move(cell));
}

auto Placement::resolve(bool dense) -> bool {
    if (columns > GridStyle::track_limit || rows > GridStyle::track_limit)
        return false;
    if (cells.is_empty())
        return true;
    for (const auto &cell : cells)
        if (cell.row && cell.column)
            occupy(cell);
    Vec<Index> cursors;
    cursors.resize(usize(rows), Index(1));
    for (auto &cell : cells) {
        if (!cell.row || cell.column)
            continue;
        auto &cursor = cursors[usize(cell.row - 1)];
        cell.column = next_free(cell.row, dense ? 1 : cursor, cell);
        cursor = cell.column + cell.span;
        if (cursor - 1 > GridStyle::track_limit)
            return false;
        occupy(cell);
        columns = max(columns, cursor - 1);
    }
    Index row = 1, column = 1;
    for (auto &cell : cells) {
        if (cell.row)
            continue;
        if (dense)
            row = column = 1;
        if (cell.column) {
            if (cell.column < column)
                ++row;
            column = cell.column;
            while (row <= GridStyle::track_limit && next_free(row, column, cell) != column)
                ++row;
        } else {
            while (row <= GridStyle::track_limit) {
                column = next_free(row, column, cell);
                if (column + cell.span - 1 <= columns)
                    break;
                column = 1;
                ++row;
            }
        }
        if (row + cell.row_span - 1 > GridStyle::track_limit)
            return false;
        cell.row = row;
        cell.column = column;
        occupy(cell);
        rows = max(rows, row + cell.row_span - 1);
    }
    return true;
}

void Placement::transpose() {
    const auto old_rows = rows;
    rows = columns;
    columns = old_rows;
    for (auto &cell : cells)
        cell = { cell.id, cell.column, cell.row, cell.row_span, cell.span };
}

Axis::Axis(Index count, const TrackList &specified, Scalar gap, Option<Scalar> available, LengthResolver resolve,
           slice<Cell> cells, bool columns, GridTrack implicit)
    : gap_(gap) {
    tracks_.resize(usize(count), Track {});
    for (Index i {}; i < count; ++i) {
        auto &track = tracks_[usize(i)];
        const auto &rule = specified.track(i, implicit);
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
        const auto span = columns ? cell.span : cell.row_span;
        for (Index i {}; i < span; ++i)
            (*this)[line + i].collapsed = false;
    }
    for (auto &track : tracks_) {
        track.preceding = visible_;
        if (!track.collapsed)
            ++visible_;
    }
}

auto Axis::definite_extent(Index line, Index span) -> Option<Scalar> {
    Scalar size = gap_ * (span - 1);
    for (Index i {}; i < span; ++i) {
        const auto &track = (*this)[line + i];
        if (track.content_sized())
            return None();
        size += track.size;
    }
    return Some(size);
}

void Axis::accommodate(Index line, Index span, Scalar size) {
    size -= gap_ * (span - 1);
    Index growable {};
    for (Index i {}; i < span; ++i) {
        const auto &track = (*this)[line + i];
        size -= track.size;
        if (track.content_sized())
            ++growable;
    }
    if (size <= 0 || !growable)
        return;
    for (Index i {}; i < span; ++i) {
        auto &track = (*this)[line + i];
        if (track.content_sized())
            track.size += size / growable;
    }
}

auto Axis::extent(Index line, Index span, Scalar extra) -> Scalar {
    const auto &last = (*this)[line + span - 1];
    return last.offset + last.size - (*this)[line].offset + extra * (span - 1);
}

auto Axis::distribute(Option<Scalar> available, bool stretch, bool min_content) -> Scalar {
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
} // namespace veccss::grid

namespace veccss {
using namespace layout_detail;

auto DocumentLayout::prepare_grid(NodeId id, Option<Scalar> width, Option<Scalar> height, Index depth, IntrinsicWidth mode, Scalar min_width)
    -> Result<GridLayout, Error> {
    const auto &container = style(id);
    const auto &alignment = container.alignment();
    const grid::LengthResolver resolve { container.font_size };
    const bool vertical = container.writing_direction().vertical();
    const auto inline_size = vertical ? height : width;
    const auto block_size = vertical ? width : height;
    const auto column_gap = resolve(alignment.column_gap, inline_size ? *inline_size : 0.);
    const auto row_gap = resolve(alignment.row_gap, block_size ? *block_size : 0.);
    grid::TrackList column_list(container.grid.columns.as_slice(), container.grid.column_repeat, container.grid.column_lines, column_gap, inline_size, resolve, vertical ? 0 : min_width);
    grid::TrackList row_list(container.grid.rows.as_slice(), container.grid.row_repeat, container.grid.row_lines, row_gap, block_size, resolve, vertical ? min_width : 0);
    struct Item {
        NodeId id;
        grid::TrackList::Range row, column;
    };
    Vec<Item> items;
    Vec<NodeId> positioned;
    Vec<NodeId> ordered;
    for (auto child : ordered_children(id, ordered)) {
        const auto kind = item_kind(document_.node(child), style(child));
        if (kind == ItemKind::Positioned)
            positioned.push(NodeId(child));
        else if (kind == ItemKind::Item) {
            const auto &position = style(child).grid;
            items.push({ child,
                         row_list.range(position.row, position.row_end, position.row_name, position.row_end_name, position.row_start_span, position.row_end_span),
                         column_list.range(position.column, position.column_end, position.column_name, position.column_end_name, position.column_start_span, position.column_end_span) });
        }
    }
    grid::Placement placement(row_list.extent(), column_list.extent());
    placement.cells.reserve(items.len());
    for (const auto &item : items)
        placement.add({ item.id, row_list.translate(item.row), column_list.translate(item.column), item.column.span, item.row.span });
    // The placement cursor advances along the minor axis. Track sizing uses physical axes.
    const auto flow = container.grid.auto_flow;
    if (flow.column)
        placement.transpose();
    if (!placement.resolve(flow.dense))
        return Err(Error::Limit);
    if (flow.column != vertical)
        placement.transpose();
    const auto gap_x = vertical ? row_gap : column_gap, gap_y = vertical ? column_gap : row_gap;
    grid::Axis columns(placement.columns, vertical ? row_list : column_list, gap_x, width, resolve, placement.cells.as_slice(), true, vertical ? container.grid.auto_rows.clone() : GridTrack {});
    grid::Axis rows(placement.rows, vertical ? column_list : row_list, gap_y, height, resolve, placement.cells.as_slice(), false, vertical ? GridTrack {} : container.grid.auto_rows.clone());
    const bool stretch = (vertical ? alignment.align_content : alignment.justify) == FlexAlign::Stretch;
    const bool min_content = !width && mode == IntrinsicWidth::MinContent;
    for (const auto &cell : placement.cells) {
        if (cell.span > 1)
            continue;
        auto &track = columns[cell.column];
        auto measure = WidthMeasure::Contribution;
        auto constraint = mode;
        if (track.intrinsic) {
            constraint = *track.intrinsic == GridTrack::Intrinsic::MinContent ? IntrinsicWidth::MinContent : IntrinsicWidth::MaxContent;
        } else if (width || track.zero_flex()) {
            if (!track.automatic_minimum)
                continue;
            measure = WidthMeasure::MinimumContribution;
        } else if (!track.automatic_minimum && (min_content || track.fraction == 0)) {
            continue;
        }
        // The item's percentage basis is its grid area, which is still indefinite.
        auto preferred = preferred_width(cell.id, 0., depth + 1, {}, measure, constraint);
        if (!preferred)
            return Err(preferred.unwrap_err());
        track.size = max(track.size, *preferred);
        if (width && track.automatic && (placement.columns > 1 || !stretch)) {
            auto maximum = preferred_width(cell.id, 0., depth + 1, {}, WidthMeasure::Contribution);
            if (!maximum)
                return Err(maximum.unwrap_err());
            track.maximum = Some(max(track.maximum.unwrap_or(0.), *maximum));
        }
    }
    const auto total = columns.distribute(width, stretch, min_content);
    if (!valid_extent(total))
        return Err(Error::Limit);
    return Ok(GridLayout { rstd::move(placement), rstd::move(positioned), rstd::move(columns), rstd::move(rows), total, gap_y });
}

auto DocumentLayout::grid(NodeId id, Point origin, Scalar width, Option<Scalar> height, Link link, Index depth,
                          Option<Scalar> &first_baseline)
    -> Result<Scalar, Error> {
    auto tracks = prepare_grid(id, Some(Scalar(width)), height, depth);
    if (!tracks)
        return Err(tracks.unwrap_err());
    auto &[placement, positioned, columns, rows, total, row_gap] = *tracks;
    const auto &container = style(id);
    const auto &alignment = container.alignment();
    const auto axes = container.writing_direction();
    const auto content_x = axes.vertical() ? alignment.align_content : alignment.justify;
    const auto content_y = axes.vertical() ? alignment.justify : alignment.align_content;
    const auto item_alignment = [&](const ComputedStyle &item, bool horizontal) {
        const auto &justify = item.grid.justify_self ? item.grid.justify_self : container.grid.justify_items;
        const auto value = horizontal == axes.vertical() ? (item.flex.align_self ? *item.flex.align_self : alignment.align)
                                                         : (justify ? *justify : FlexAlign::Stretch);
        return self_alignment(value, item, horizontal, axes.reversed(horizontal));
    };
    const auto gaps = spacing(content_x, width - total, usize(max(1u, columns.count())));

    struct Fragment {
        FragmentMark begin, end;
        Scalar height;
        BlockFlow flow;
    };
    Vec<Fragment> fragments;
    const grid::Cell *first {};
    for (const auto &cell : placement.cells) {
        if (!first || cell.row < first->row || (cell.row == first->row && cell.column < first->column))
            first = &cell;
        const auto begin = mark();
        Placement box;
        const auto &format = style(cell.id);
        box.fit_width = item_alignment(format, true) != FlexAlign::Stretch;
        box.containing_height = rows.definite_extent(cell.row, cell.row_span);
        if (item_alignment(format, false) == FlexAlign::Stretch && format.height.unit == LengthUnit::Auto &&
            !document_.node(cell.id).is_replaced())
            box.outer_height = box.containing_height;
        BlockFlow flow;
        auto measured = block(cell.id, {}, columns.extent(cell.column, cell.span, gaps.extra), link, depth + 1, 1, box, &flow);
        if (!measured)
            return Err(measured.unwrap_err());
        fragments.push({ begin, mark(), *measured, flow });
        if (cell.row_span == 1) {
            auto contribution = *measured;
            // A 0fr track can grow only to the item's minimum contribution.
            if (rows[cell.row].zero_flex() && format.height.unit == LengthUnit::Auto &&
                (format.min_height.unit != LengthUnit::Auto || scrollable(format.overflow_y))) {
                const auto basis = columns.extent(cell.column, cell.span, gaps.extra);
                const auto insets = border_edges(format, basis).vertical() + padding_edges(format, basis).vertical();
                const auto margin = resolve_edges(format.margin, basis, format.font_size);
                contribution = height_limits(format, box.containing_height, insets).lower + insets + margin.vertical();
            }
            rows.accommodate(cell.row, cell.row_span, contribution);
        }
    }
    for (usize i {}; i < placement.cells.len(); ++i) {
        const auto &cell = placement.cells[i];
        if (cell.row_span > 1)
            rows.accommodate(cell.row, cell.row_span, fragments[i].height);
    }
    const auto extent = rows.distribute(height, content_y == FlexAlign::Stretch);
    if (!valid_extent(extent))
        return Err(Error::Limit);
    const auto used_height = height.unwrap_or(Scalar(extent));
    auto vertical = spacing(content_y, used_height - extent, usize(max(1u, rows.count())));
    // A cyclic percentage gap contributes zero percent to intrinsic sizing, then resolves against the used size.
    const auto &gap_y = axes.vertical() ? alignment.column_gap : alignment.row_gap;
    if (!height && gap_y.unit == LengthUnit::Percent)
        vertical.extra += max(0., gap_y.used(extent, container.font_size)) - row_gap;
    for (usize i {}; i < placement.cells.len(); ++i) {
        const auto &cell = placement.cells[i];
        const auto &fragment = fragments[i];
        const auto &column = columns[cell.column];
        const auto &row = rows[cell.row];
        const auto &format = style(cell.id);
        const auto free = rows.extent(cell.row, cell.row_span, vertical.extra) - fragment.height;
        const auto area_width = columns.extent(cell.column, cell.span, gaps.extra);
        const auto border = border_edges(format, area_width), padding = padding_edges(format, area_width);
        const auto margin = resolve_edges(format.margin, area_width, format.font_size);
        auto &box = result_.boxes_[fragment.begin.boxes];
        if ((free > 0 || (free < 0 && cell.row_span == 1 && row.zero_flex())) &&
            item_alignment(format, false) == FlexAlign::Stretch && format.height.unit == LengthUnit::Auto &&
            !document_.node(cell.id).is_replaced()) {
            auto &bounds = box.bounds;
            const auto limits = height_limits(format, Some(rows.extent(cell.row, cell.row_span, vertical.extra)), border.vertical() + padding.vertical());
            const auto target = limits.clamp(max(0., box.content_size.height + free));
            bounds.height += target - box.content_size.height;
            box.content_size.height = target;
            update_decoration(fragment.begin.draws, bounds, border, padding, format, box.shared_borders);
        }
        auto x = column.offset + gaps.offset + column.preceding * gaps.extra;
        if (axes.reversed(true))
            x = width - x - area_width;
        if (format.margin.left.unit != LengthUnit::Auto && format.margin.right.unit != LengthUnit::Auto) {
            const auto remaining = area_width - box.bounds.width - margin.horizontal();
            const auto offset = spacing(item_alignment(format, true), remaining, usize(1)).offset;
            x += axes.reversed(true) ? remaining - offset : offset;
        }
        const auto remaining_y = rows.extent(cell.row, cell.row_span, vertical.extra) - box.bounds.height - margin.vertical();
        auto y = row.offset + vertical.offset + row.preceding * vertical.extra +
                 spacing(item_alignment(format, false), remaining_y, usize(1)).offset;
        if (axes.reversed(false))
            y = used_height - y - box.bounds.height - margin.vertical();
        if (&cell == first) {
            const auto baseline = box.first_baseline ? box.first_baseline : box.last_baseline;
            first_baseline = Some(y + margin.top + (baseline ? *baseline : box.bounds.height));
        }
        finish_block(fragment.begin, fragment.end, fragment.flow, border, padding);
        translate(fragment.begin, fragment.end, { origin.x + x, origin.y + y });
    }
    for (auto child : positioned) {
        const auto fraction = [&](bool horizontal) {
            const auto amount = spacing(item_alignment(style(child), horizontal), 1, usize(1)).offset;
            return axes.reversed(horizontal) ? 1 - amount : amount;
        };
        const Point offset { fraction(true), fraction(false) };
        const Point anchor { origin.x + width * offset.x, origin.y + used_height * offset.y };
        defer_positioned({ child, anchor, link, depth + 1, offset });
    }
    return Ok(Scalar(extent));
}
} // namespace veccss
