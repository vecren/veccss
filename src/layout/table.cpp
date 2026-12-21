module veccss;
import rstd;
import :layout;
import :layout.geometry;
import :layout.document;
import :layout.table;

using namespace rstd::prelude;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss::table {
void Column::include(Measure cell) {
    minimum = max(minimum, cell.minimum);
    if (constrained == cell.constrained)
        maximum = max(maximum, cell.maximum);
    else if (cell.constrained)
        maximum = cell.maximum;
    maximum = max(maximum, minimum);
    constrained |= cell.constrained;
    percent = max(percent, cell.percent);
}

void Columns::distribute_fixed(Scalar width) {
    Scalar specified {}, percent {}, count {};
    for (const auto &column : tracks) {
        if (column.percent)
            percent += column.percent;
        else if (column.constrained)
            specified += column.maximum;
        else
            ++count;
    }
    const auto remainder = max(0., width - specified);
    const auto percentages = specified || count ? min(remainder, width * percent) : width;
    const auto extra = max(0., remainder - percentages);
    for (auto &column : tracks) {
        if (column.percent)
            column.used = percentages * column.percent / percent;
        else if (!column.constrained)
            column.used = extra / count;
        else
            column.used = column.maximum + (!count && specified ? extra * column.maximum / specified : 0.);
    }
}

void Columns::distribute(usize first, usize end, Scalar width, bool constrained) {
    Scalar base {}, targets[3] {}, weights[3] {}, counts[3] {};
    const auto kind = [](const Column &column) {
        return column.percent ? 0 : column.constrained ? 1
                                                       : 2;
    };
    for (auto i = first; i < end; ++i) {
        auto &column = tracks[i];
        const auto group = kind(column);
        base += column.minimum;
        column.used = column.percent ? max(column.minimum, width * column.percent) : column.maximum;
        targets[group] += column.used - column.minimum;
        weights[group] += group ? column.maximum : column.percent;
        ++counts[group];
    }
    // Interpolate between the minimum, percentage, specified and maximum sizing guesses.
    Scalar extra = max(0., width - base);
    Scalar factors[3] {};
    for (int i = 0; i < 3; ++i) {
        if (targets[i] > 0) {
            const auto growth = min(extra, targets[i]);
            factors[i] = growth / targets[i];
            extra -= growth;
        }
    }
    const int grow = counts[2] ? 2 : counts[1] ? 1
                                               : 0;
    for (auto i = first; i < end; ++i) {
        auto &column = tracks[i];
        const auto group = kind(column);
        column.used = column.minimum + factors[group] * (column.used - column.minimum);
        if (extra > 0 && group == grow && (group != 1 || constrained)) {
            const auto weight = group ? column.maximum : column.percent;
            column.used += extra * (weights[group] ? weight / weights[group] : 1 / counts[group]);
        }
    }
}

void Columns::include_span(const Span &span) {
    const auto [first, end, cell] = span;
    if (cell.percent > 0) {
        Scalar remaining = cell.percent, weight {}, count {};
        for (auto i = first; i < end; ++i) {
            const auto &column = tracks[i];
            if (column.percent)
                remaining -= column.percent;
            else {
                weight += column.maximum;
                ++count;
            }
        }
        if (remaining > 0 && count)
            for (auto i = first; i < end; ++i)
                if (!tracks[i].percent)
                    tracks[i].percent = remaining * (weight ? tracks[i].maximum / weight : 1 / count);
    }
    distribute(first, end, cell.minimum, true);
    for (auto i = first; i < end; ++i) {
        auto &column = tracks[i];
        column.minimum = max(column.minimum, column.used);
        column.maximum = max(column.maximum, column.minimum);
    }
    distribute(first, end, cell.maximum, cell.constrained);
    for (auto i = first; i < end; ++i)
        tracks[i].maximum = max(tracks[i].maximum, tracks[i].used);
}

void Columns::resolve(Vec<Span> &spans, Scalar limit) {
    rstd::slice_::sort_by_key(spans.as_mut_slice().as_mut_ref(), [](const Span &span) {
        return span.end - span.first;
    });
    for (const auto &span : spans)
        include_span(span);
    Scalar remaining = 1, non_percent {};
    for (auto &column : tracks) {
        minimum += column.minimum;
        if (!fixed) {
            column.percent = min(column.percent, remaining);
            remaining -= column.percent;
            if (column.percent)
                maximum = max(maximum, column.maximum / column.percent);
            else
                non_percent += column.maximum;
        }
    }
    if (non_percent)
        maximum = max(maximum, remaining > 0 ? non_percent / remaining : limit);
    maximum = max(minimum, min(limit, maximum));
}

void Columns::assign(Scalar available) {
    if (fixed)
        distribute_fixed(available);
    else
        distribute({}, tracks.len(), available, true);
}
} // namespace veccss::table

namespace veccss::layout_detail {
auto TableRule::priority(BorderStyle style) -> unsigned {
    switch (style) {
    case BorderStyle::Hidden:
        return 6;
    case BorderStyle::Solid:
        return 5;
    case BorderStyle::Dashed:
        return 4;
    case BorderStyle::Dotted:
        return 3;
    case BorderStyle::Outset:
        return 2;
    case BorderStyle::Inset:
        return 1;
    case BorderStyle::None:
        return 0;
    }
    return 0;
}

void TableRule::merge(TableRule candidate) {
    if (style == BorderStyle::Hidden || candidate.style == BorderStyle::None)
        return;
    if (candidate.style == BorderStyle::Hidden || candidate.width > width ||
        (candidate.width == width && priority(candidate.style) > priority(style)))
        *this = candidate;
}

void TableLines::init(usize tracks, usize count) {
    segments = count;
    rules.resize((tracks + usize(1)) * segments, TableRule {});
}

void TableLines::merge(usize line, usize first, usize end, TableRule rule) {
    if (rule.style == BorderStyle::None)
        return;
    for (auto i = first; i < end; ++i)
        rules[line * segments + i].merge(rule);
}

auto TableLines::half_width(usize line, usize first, usize end) const -> Scalar {
    Scalar width {};
    for (auto i = first; i < end; ++i)
        width = max(width, at(line, i).width);
    return width / 2;
}

void TableBorders::merge(const ComputedStyle &format, usize top, usize bottom, usize start, usize end) {
    const auto widths = resolve_edges(format.border_width, 0, format.font_size);
    auto edge = [&](unsigned side, Scalar width) {
        const auto color = format.visibility == Visibility::Visible ? format.border_color_at(side) : Color {};
        return TableRule { width, color, format.border_style[side] };
    };
    horizontal.merge(top, start, end, edge(0, widths.top));
    horizontal.merge(bottom, start, end, edge(2, widths.bottom));
    const auto left = edge(3, widths.left), right = edge(1, widths.right);
    vertical.merge(start, top, bottom, rtl ? right : left);
    vertical.merge(end, top, bottom, rtl ? left : right);
}

auto TableBorders::insets(usize top, usize bottom, usize start, usize end) const -> BoxEdges {
    const auto before = vertical.half_width(start, top, bottom);
    const auto after = vertical.half_width(end, top, bottom);
    return { horizontal.half_width(top, start, end), rtl ? before : after, horizontal.half_width(bottom, start, end), rtl ? after : before };
}
} // namespace veccss::layout_detail

namespace veccss {
using namespace layout_detail;

constexpr Index max_table_columns = 4096;

auto DocumentLayout::TableGrid::horizontal_spacing() const -> Scalar {
    return columns.tracks.is_empty() ? 0. : spacing.width * (Scalar(columns.tracks.len().to_primitive()) + 1);
}

auto DocumentLayout::TableGrid::minimum(Scalar insets) const -> Scalar {
    return max(columns.minimum + horizontal_spacing(), caption_minimum - insets);
}

auto DocumentLayout::TableGrid::assign_columns(Scalar width) -> Scalar {
    columns.assign(max(0., width - horizontal_spacing()));
    if (!collapsed_columns)
        return width;
    bool visible {};
    for (const auto &column : columns.tracks)
        if (column.collapsed)
            width -= column.used + spacing.width;
        else
            visible = true;
    return visible ? max(0., width) : 0.;
}

void DocumentLayout::TableGrid::grow_rows(usize first, usize end, Scalar extent, bool spanning) {
    if (first == end)
        return;
    auto extra = extent - spacing.height * Scalar((end - first - usize(1)).to_primitive());
    Scalar deficit {};
    for (auto i = first; i < end; ++i) {
        extra -= rows[i].height;
        if (!spanning)
            deficit += max(0., rows[i].target - rows[i].height);
    }
    if (extra <= 0)
        return;
    if (deficit > 0) {
        const auto budget = min(extra, deficit);
        for (auto i = first; i < end; ++i)
            rows[i].height += max(0., rows[i].target - rows[i].height) * budget / deficit;
        extra -= budget;
        if (extra <= 0)
            return;
    }
    auto distribute = [&](auto weight) {
        Scalar total {};
        for (auto i = first; i < end; ++i)
            total += weight(i);
        if (!total)
            return false;
        for (auto i = first; i < end; ++i)
            rows[i].height += extra * weight(i) / total;
        return true;
    };
    if (spanning && distribute([&](usize i) {
            return i != first && rows[i].spans ? 1. : 0.;
        }))
        return;
    if (distribute([&](usize i) {
            return rows[i].constrained ? 0. : rows[i].height;
        }))
        return;
    if (!spanning && distribute([&](usize i) {
            return rows[i].constrained ? 0. : 1.;
        }))
        return;
    if (distribute([&](usize i) {
            return rows[i].height;
        }))
        return;
    if (spanning)
        rows[end - usize(1)].height += extra;
    else
        distribute([](usize) {
            return 1.;
        });
}

auto DocumentLayout::measure_cell(TableGrid::Cell &part, Scalar width, Option<Scalar> height, Link link, Index depth,
                                  const BoxEdges *shared) -> Result<Scalar, Error> {
    const auto id = part.id;
    const auto handle = document_.handle(id);
    const auto revision = style_cache_ ? style_cache_->subtree_revision(id) : 0;
    const bool cacheable = revision && link.id == no_node;
    if (cacheable) {
        if (auto &found = tables_->cells_[usize(id)]) {
            auto &cell = **found;
            const auto &outer = cell.boxes[usize()];
            const bool same_border = shared ? outer.shared_borders &&
                                                  outer.border.x == shared->left && outer.border.y == shared->top &&
                                                  outer.trailing.x == shared->right && outer.trailing.y == shared->bottom
                                            : !outer.shared_borders;
            if (cell.handle == handle && cell.revision == revision && cell.width == width && cell.containing_height == height &&
                cell.depth == depth && cell.inline_boxes == options_.inline_boxes && same_border) {
                cell.used = true;
                ++result_.reused_cells_;
                for (const auto &box : cell.boxes) {
                    result_.boxes_.push(Layout::Box(box));
                    if (options_.paragraphs)
                        options_.paragraphs->keep(box.id);
                }
                for (const auto &draw : cell.draws)
                    result_.draws_.push(draw.clone());
                auto contents = part.begin;
                ++contents.boxes;
                contents.draws += cell.decoration_count;
                part.flow = { contents, mark(), cell.natural_height };
                return Ok(Scalar(cell.height));
            }
        }
    }

    ++result_.measured_cells_;
    const auto start = mark();
    const auto groups = contexts_.len();
    auto measured = block(id, {}, width, link, depth, 1, { .outer_width = Some(Scalar(width)), .containing_height = height, .shared_borders = shared, .table_cell = true }, &part.flow);
    // A cell snapshot only owns boxes and draws. Replaying it cannot restore a stacking group.
    if (!measured || !cacheable || contexts_.len() != groups)
        return measured;

    // Links, controls, image sizes and absolute positioning can depend on state outside the cell.
    auto walk = document_.shadow_including_subtree(id);
    while (auto child = walk.next()) {
        const auto &node = document_.node(*child);
        const auto &format = style(*child);
        if ((node.role != ContentRole::Normal && node.role != ContentRole::LineBreak) ||
            !node.link.is_empty() || out_of_flow(format.position) || format.position == BoxPosition::Sticky || !format.z_auto ||
            format.transformed || format.backdrop_blur || format.opacity < 1 ||
            format.overflow_y != Overflow::Visible || format.overflow_x != Overflow::Visible ||
            format.has_background_image() || format.has_mask() || (format.before && (*format.before)->is_box()) ||
            (format.after && (*format.after)->is_box()) || format.is_table() || &format == canvas_background_)
            return measured;
    }
    // Store local coordinates before the row stretches the outer box or its decoration.
    TableCache::Cell cell { handle, revision, width, *measured, height, depth, options_.inline_boxes, true, part.flow.height, part.flow.begin.draws - start.draws };
    cell.boxes.reserve(result_.boxes_.len() - start.boxes);
    cell.draws.reserve(result_.draws_.len() - start.draws);
    for (auto i = start.boxes; i < result_.boxes_.len(); ++i)
        cell.boxes.push(Layout::Box(result_.boxes_[i]));
    for (auto i = start.draws; i < result_.draws_.len(); ++i)
        cell.draws.push(result_.draws_[i].clone());
    tables_->cells_[usize(id)] = Some(Box<TableCache::Cell>::make(rstd::move(cell)));
    return measured;
}

auto DocumentLayout::table_grid(NodeId id, Index depth) -> Result<TableGrid, Error> {
    if (depth > max_depth)
        return Err(Error::Limit);
    if (auto prepared = nested_tables_.remove(id))
        return Ok(prepared.unwrap());
    TableGrid grid;
    const auto &format = style(id);
    grid.columns.fixed = format.fixed_table && format.width.unit != LengthUnit::Auto && format.width.unit != LengthUnit::MaxContent;
    if (!format.border_collapse)
        grid.spacing = style(id).border_spacing;
    auto &rows = grid.rows;
    auto &captions = grid.captions;
    auto &cells = grid.cells;
    Vec<usize> limits;
    NodeId header = no_node, footer = no_node;
    for (Vec<NodeId> flat; auto child : box_children(id, flat)) {
        if (document_.node(child).kind != NodeKind::Element)
            continue;
        if (style(child).display == Display::TableHeaderGroup && header == no_node)
            header = child;
        if (style(child).display == Display::TableFooterGroup && footer == no_node)
            footer = child;
    }
    auto finish_group = [&] {
        while (limits.len() < rows.len())
            limits.push(rows.len());
    };
    auto continuing_cell = [&] {
        if (cells.is_empty() || rows.len() == limits.len())
            return false;
        const auto &last = cells[cells.len() - usize(1)];
        return last.id == no_node && last.row + usize(1) == rows.len();
    };
    auto add_cell = [&](NodeId child) {
        const auto row = rows.len() - usize(1);
        if (style(child).display == Display::TableCell) {
            cells.push({ child, 0, max(1u, document_.node(child).column_span), row, row + usize(1) });
            return;
        }
        if (item_kind(document_.node(child), style(child)) == ItemKind::Skip &&
            !(document_.node(child).is_text() && continuing_cell()))
            return;
        if (!continuing_cell())
            cells.push({ no_node, 0, 1, row, row + usize(1) });
        cells[cells.len() - usize(1)].contents.push(NodeId(child));
    };
    auto add_row_item = [&](NodeId parent, NodeId child) {
        if (item_kind(document_.node(child), style(child)) == ItemKind::Skip) {
            if (document_.node(child).is_text() && continuing_cell() && rows[rows.len() - usize(1)].id == no_node)
                add_cell(child);
            return;
        }
        if (style(child).display == Display::TableRow) {
            rows.push({ child, parent });
            for (Vec<NodeId> nested; auto cell : box_children(child, nested))
                add_cell(cell);
        } else {
            if (rows.is_empty() || rows.len() == limits.len() || rows[rows.len() - usize(1)].id != no_node)
                rows.push({ no_node, parent });
            add_cell(child);
        }
    };
    auto group = [&](NodeId child) {
        finish_group();
        const auto first = rows.len();
        for (Vec<NodeId> nested; auto row : box_children(child, nested))
            add_row_item(child, row);
        if (rows.len() != first)
            grid.groups.push({ child, first, rows.len() });
        finish_group();
    };
    usize declared {};
    auto add_column = [&](NodeId column) {
        const auto span = max(1u, document_.node(column).column_span);
        const auto end = min(usize(max_table_columns), declared + usize(span));
        if (declared < end)
            grid.column_boxes.push({ column, declared, end });
        declared = end;
    };
    if (header != no_node)
        group(header);
    for (Vec<NodeId> flat; auto child : box_children(id, flat)) {
        if (child == header || child == footer)
            continue;
        switch (style(child).display) {
        case Display::TableCaption:
            finish_group();
            captions.push(NodeId(child));
            break;
        case Display::TableColumn:
            finish_group();
            add_column(child);
            break;
        case Display::TableColumnGroup: {
            finish_group();
            const auto index = grid.column_boxes.len();
            grid.column_boxes.push({ child, declared, declared });
            for (Vec<NodeId> nested; auto column : box_children(child, nested))
                if (style(column).display == Display::TableColumn)
                    add_column(column);
            auto &range = grid.column_boxes[index];
            if (range.first == declared)
                declared = min(usize(max_table_columns), declared + usize(max(1u, document_.node(child).column_span)));
            range.end = declared;
            break;
        }
        case Display::TableHeaderGroup:
        case Display::TableFooterGroup:
        case Display::TableRowGroup:
            group(child);
            break;
        default:
            add_row_item(id, child);
            break;
        }
    }
    if (footer != no_node)
        group(footer);
    finish_group();
    Vec<usize> occupied;
    Index column {};
    usize previous {};
    for (auto &cell : cells) {
        const auto row = cell.row;
        if (row != previous)
            column = 0;
        previous = row;
        const auto columns = cell.columns;
        if (columns > max_table_columns)
            return Err(Error::Limit);
        for (;;) {
            if (column + columns > max_table_columns)
                return Err(Error::Limit);
            Index free {};
            while (free < columns && (usize(column + free) >= occupied.len() || occupied[usize(column + free)] <= row))
                ++free;
            if (free == columns)
                break;
            column += free + 1;
        }
        cell.column = column;
        const auto span = cell.id == no_node ? 1u : document_.node(cell.id).row_span;
        cell.end_row = span ? row + min(limits[row] - row, usize(span)) : limits[row];
        if (usize(column + columns) > occupied.len())
            occupied.resize(usize(column + columns), usize {});
        for (Index i {}; i != columns; ++i)
            occupied[usize(column + i)] = cell.end_row;
        column += columns;
    }
    // Slots covered only by spans do not create additional gutters in auto layout.
    Vec<Index> starts;
    if (grid.columns.fixed && declared > occupied.len())
        occupied.resize(declared, usize {});
    starts.resize(occupied.len(), Index(grid.columns.fixed));
    starts.push(Index {});
    for (const auto &cell : cells)
        starts[usize(cell.column)] = 1;
    for (auto &range : grid.column_boxes) {
        range.first = min(range.first, occupied.len());
        range.end = min(range.end, occupied.len());
        if (style(range.id).width.is_simple() && style(range.id).width.value > 0)
            for (auto i = range.first; i < range.end; ++i)
                starts[i] = 1;
    }
    Index count {};
    for (auto &start : starts) {
        const auto active = start;
        start = count;
        count += active;
    }
    for (auto &cell : cells) {
        const auto first = starts[usize(cell.column)];
        cell.columns = starts[usize(cell.column + cell.columns)] - first;
        cell.column = first;
    }
    for (auto &range : grid.column_boxes) {
        range.first = usize(starts[range.first]);
        range.end = usize(starts[range.end]);
    }
    grid.columns.tracks.resize_with(usize(count), [] {
        return table::Column {};
    });
    if (style(id).border_collapse && count && !rows.is_empty()) {
        if (rows.len() > usize(1024 * 1024) / usize(count))
            return Err(Error::Limit);
        collapse_borders(id, grid);
    }
    auto measured = measure_columns(grid, depth);
    if (!measured)
        return Err(measured.unwrap_err());
    return Ok(rstd::move(grid));
}

auto DocumentLayout::measure_columns(TableGrid &grid, Index depth) -> Result<empty, Error> {
    auto &columns = grid.columns;
    auto &tracks = columns.tracks;
    for (auto id : grid.captions) {
        auto caption = preferred_width(id, 0, depth + 1, {}, WidthMeasure::Contribution, IntrinsicWidth::MinContent);
        if (!caption)
            return Err(caption.unwrap_err());
        grid.caption_minimum = max(grid.caption_minimum, *caption);
    }
    const auto percentage = [](const Length &length) {
        return length.unit == LengthUnit::Percent && length.is_simple() ? max(0., length.value / 100.) : 0.;
    };
    for (const auto &range : grid.column_boxes) {
        const auto &format = style(range.id);
        const auto width = format.width.unit == LengthUnit::Px ? format.width.value : 0.;
        const auto percent = percentage(format.width);
        for (auto i = range.first; i < range.end; ++i) {
            auto &column = tracks[i];
            if (width || percent) {
                column.constrained = width > 0;
                column.maximum = width;
                column.minimum = columns.fixed ? width : 0.;
                column.percent = percent;
            }
            column.collapsed |= format.visibility == Visibility::Collapse;
            grid.collapsed_columns |= column.collapsed;
        }
    }
    Vec<table::Span> spans;
    for (const auto &cell : grid.cells) {
        if (columns.fixed && (cell.row != usize() || cell.id == no_node))
            continue;
        const auto &row = grid.rows[cell.row];
        const bool anonymous = cell.id == no_node;
        const auto owner = anonymous ? (row.id == no_node ? row.parent : row.id) : cell.id;
        const auto &format = style(owner);
        const auto first = usize(cell.column), end = first + usize(cell.columns);
        const auto spacing = grid.spacing.width * (cell.columns - 1);
        const auto decoration = padding_edges(format, 0).horizontal() + border_edges(format, 0).horizontal();
        const auto border = grid.borders.active() ? cell.border : border_edges(format, 0);
        const auto insets = anonymous ? 0. : padding_edges(format, 0).horizontal() + border.horizontal();
        const auto fixed = !anonymous && format.width.unit == LengthUnit::Px;
        const auto specified = fixed ? content_size(format.width, 0, format.font_size, insets, format.border_box) : 0.;
        table::Measure measure;
        measure.constrained = fixed;
        measure.percent = anonymous ? 0. : percentage(format.width);
        if (columns.fixed) {
            if (!fixed && !measure.percent)
                continue;
            for (auto i = first; i < end; ++i) {
                auto &column = tracks[i];
                if (column.constrained || column.percent)
                    continue;
                column.percent = measure.percent / cell.columns;
                if (fixed) {
                    column.minimum = column.maximum = max(0., specified + insets - spacing) / cell.columns;
                    column.constrained = true;
                }
            }
            continue;
        }
        const auto limits = anonymous ? SizeLimits {} : size_limits(format, format.min_width, format.max_width, {}, insets);
        const auto extra = anonymous ? 0. : decoration + resolve_edges(format.margin, 0, format.font_size).horizontal();
        auto content = [&](IntrinsicWidth mode) -> Result<Scalar, Error> {
            Option<slice<NodeId>> children;
            if (anonymous)
                children = Some(cell.contents.as_slice());
            auto amount = preferred_width(owner, 0, depth + 1, {}, WidthMeasure::Content, mode, children);
            if (!amount)
                return Err(amount.unwrap_err());
            return Ok(limits.clamp(max(0., *amount - extra)) + insets);
        };
        auto minimum = content(IntrinsicWidth::MinContent);
        if (!minimum)
            return Err(minimum.unwrap_err());
        measure.minimum = max(0., *minimum - spacing);
        if (fixed)
            measure.maximum = max(measure.minimum, limits.clamp(specified) + insets - spacing);
        else {
            auto maximum = content(IntrinsicWidth::MaxContent);
            if (!maximum)
                return Err(maximum.unwrap_err());
            measure.maximum = max(measure.minimum, *maximum - spacing);
        }
        if (cell.columns == 1)
            tracks[first].include(measure);
        else
            spans.push({ first, end, measure });
    }
    columns.resolve(spans, max_extent - grid.horizontal_spacing());
    if (!valid_extent(columns.maximum))
        return Err(Error::Limit);
    return Ok(empty {});
}

void DocumentLayout::collapse_borders(NodeId id, TableGrid &grid) {
    const auto rows = grid.rows.len(), columns = grid.columns.tracks.len();
    auto &borders = grid.borders;
    borders.rtl = style(id).direction == Direction::Rtl;
    borders.horizontal.init(rows, columns);
    borders.vertical.init(columns, rows);

    // On equal width and style the earlier candidate wins, in CSS table order.
    for (const auto &cell : grid.cells) {
        const usize start(cell.column), end(cell.column + cell.columns);
        if (cell.id != no_node)
            borders.merge(style(cell.id), cell.row, cell.end_row, start, end);
        for (auto i = cell.row + usize(1); i < cell.end_row; ++i)
            borders.horizontal.merge(i, start, end, { .style = BorderStyle::Hidden });
        for (auto i = start + usize(1); i < end; ++i)
            borders.vertical.merge(i, cell.row, cell.end_row, { .style = BorderStyle::Hidden });
    }
    for (usize i {}; i < rows; ++i)
        if (const auto row = grid.rows[i].id; row != no_node)
            borders.merge(style(row), i, i + usize(1), {}, columns);
    for (const auto &group : grid.groups)
        borders.merge(style(group.id), group.first, group.end, {}, columns);
    for (const auto &range : grid.column_boxes) {
        const auto &column = style(range.id);
        if (column.display == Display::TableColumn)
            for (auto i = range.first; i < range.end; ++i)
                borders.merge(column, {}, rows, i, i + usize(1));
    }
    for (const auto &range : grid.column_boxes) {
        const auto &group = style(range.id);
        if (group.display == Display::TableColumnGroup && range.first < range.end)
            borders.merge(group, {}, rows, range.first, range.end);
    }
    borders.merge(style(id), {}, rows, {}, columns);
    grid.border = borders.insets({}, rows, {}, columns);
    for (auto &cell : grid.cells)
        cell.border = borders.insets(cell.row, cell.end_row, usize(cell.column), usize(cell.column + cell.columns));
}

auto DocumentLayout::table(NodeId id, Point origin, Scalar width, Option<Scalar> height, Link link, Index depth, TableGrid &grid)
    -> Result<Scalar, Error> {
    auto &rows = grid.rows;
    auto &captions = grid.captions;
    auto &cells = grid.cells;
    auto &columns = grid.columns.tracks;
    if (rows.is_empty() && captions.is_empty())
        return flow(id, origin, width, link, depth);
    auto &caption_height = grid.caption_height;
    for (auto child : captions) {
        auto caption = block(child, { origin.x, origin.y + caption_height }, width, link, depth + 1);
        if (caption.is_err())
            return Err(caption.unwrap_err());
        caption_height += caption.unwrap();
    }

    if (columns.is_empty())
        return Ok(Scalar {});

    const auto dx = grid.spacing.width, dy = grid.spacing.height;
    Vec<Scalar> edges;
    edges.push(Scalar(dx));
    for (const auto &column : columns)
        edges.push(edges[edges.len() - usize(1)] + column.used + dx);
    if (tables_ && tables_->cells_.len() < styles_.len())
        tables_->cells_.resize_with(styles_.len(), [] {
            return None<Box<TableCache::Cell>>();
        });
    const auto first_column = mark();
    const auto first_context = contexts_.len();
    for (const auto &column : grid.column_boxes) {
        result_.boxes_.push({ column.id, {} });
        result_.boxes_[result_.boxes_.len() - usize(1)].pointer_events = false;
        reserve_background(style(column.id));
    }
    for (const auto &group : grid.groups) {
        result_.boxes_.push({ group.id, {} });
        reserve_background(style(group.id));
    }
    auto block_size = [](const ComputedStyle &style, Option<Scalar> basis) -> Option<Scalar> {
        if (style.height.unit == LengthUnit::Auto || style.height.is_intrinsic() || (style.height.unit == LengthUnit::Percent && !basis))
            return None();
        return Some(style.height.used(basis.unwrap_or(0.), style.font_size));
    };
    auto constrain = [&](TableGrid::Row &row, const ComputedStyle &format) {
        const auto size = block_size(format, height);
        if (!size)
            return;
        row.constrained = true;
        if (format.height.unit == LengthUnit::Percent)
            row.target = max(row.target, *size);
    };
    for (auto &row : rows) {
        auto containing = height;
        if (row.parent != id && row.parent != no_node) {
            row.offset = relative_offset(style(row.parent), width, height);
            containing = block_size(style(row.parent), height);
        }
        if (row.id == no_node)
            continue;
        const auto &format = style(row.id);
        result_.boxes_.push({ row.id, {} });
        reserve_background(format);
        const auto local = relative_offset(format, width, containing);
        row.offset.x += local.x;
        row.offset.y += local.y;
        constrain(row, format);
        row.specified = block_size(format, None());
        if (row.specified)
            row.height = *row.specified;
    }
    for (auto &cell : cells) {
        cell.begin = mark();
        const auto left = edges[usize(cell.column)], right = edges[usize(cell.column + cell.columns)] - dx;
        auto &row = rows[cell.row];
        auto basis = row.specified;
        if (cell.id != no_node && cell.end_row == cell.row + usize(1)) {
            const auto &format = style(cell.id);
            constrain(row, format);
            if (format.height.unit == LengthUnit::Percent)
                basis = None();
        }
        auto measured = cell.id == no_node
                            ? flow(row.id == no_node ? row.parent : row.id, {}, right - left, link, depth + 1, row.specified, nullptr, Some(cell.contents.as_slice()))
                            : measure_cell(cell, right - left, basis, link, depth + 1, grid.borders.active() ? &cell.border : nullptr);
        if (measured.is_err())
            return Err(measured.unwrap_err());
        cell.height = measured.unwrap();
        cell.end = mark();
        if (cell.row + usize(1) == cell.end_row)
            row.height = max(row.height, cell.height);
    }
    // Preserve the original line breaks and row heights when removing collapsed tracks.
    Vec<usize> hidden;
    if (grid.collapsed_columns) {
        usize count {};
        hidden.push(usize(count));
        for (usize i {}; i < columns.len(); ++i) {
            const auto &column = columns[i];
            if (column.collapsed)
                ++count;
            hidden.push(usize(count));
            edges[i + usize(1)] = edges[i] + (column.collapsed ? 0. : column.used + dx);
        }
    }
    Vec<usize> spans;
    for (usize i {}; i < cells.len(); ++i) {
        const auto &cell = cells[i];
        if (cell.end_row > cell.row + usize(1)) {
            spans.push(usize(i));
            rows[cell.row].spans = true;
        }
    }
    rstd::slice_::sort_by_key(spans.as_mut_slice().as_mut_ref(), [&](usize i) {
        return cells[i].end_row - cells[i].row;
    });
    for (auto i : spans) {
        const auto &cell = cells[i];
        grid.grow_rows(cell.row, cell.end_row, cell.height, true);
    }
    for (const auto &group : grid.groups)
        if (auto target = block_size(style(group.id), height))
            grid.grow_rows(group.first, group.end, *target, false);
    if (height)
        grid.grow_rows({}, rows.len(), *height - 2 * dy, false);
    Vec<Scalar> tops;
    auto bottom = origin.y + caption_height + dy;
    for (const auto &row : rows) {
        tops.push(Scalar(bottom));
        bottom += row.height + dy;
    }
    tops.push(Scalar(bottom));
    const auto inner = max(0., width - 2 * dx);
    const bool rtl = style(id).direction == Direction::Rtl;
    auto draw = first_column.draws;
    auto index = first_column.boxes;
    auto set_bounds = [&](Rect bounds) {
        auto &box = result_.boxes_[index++];
        box.bounds = bounds;
        box.content_size = { bounds.width, bounds.height };
        draw = update_background(draw, { bounds }, style(box.id));
    };
    for (const auto &column : grid.column_boxes) {
        const auto left = edges[column.first];
        const auto right = max(left, edges[column.end] - dx);
        set_bounds({ origin.x + (rtl ? width - right : left), tops[usize()], right - left, bottom - dy - tops[usize()] });
    }
    for (const auto &group : grid.groups) {
        const auto shift = relative_offset(style(group.id), width, height);
        set_bounds({ origin.x + dx + shift.x, tops[group.first] + shift.y, inner, tops[group.end] - dy - tops[group.first] });
    }
    for (usize i {}; i < rows.len(); ++i)
        if (rows[i].id != no_node)
            set_bounds({ origin.x + dx + rows[i].offset.x, tops[i] + rows[i].offset.y, inner, rows[i].height });
    for (const auto &cell : cells) {
        const auto offset = tops[cell.row];
        const auto end = tops[cell.end_row] - dy;
        const auto growth = max(0.0, end - offset - cell.height);
        const auto first = usize(cell.column), last = first + usize(cell.columns);
        const bool collapsed = grid.collapsed_columns && hidden[first] != hidden[last];
        const auto cell_width = max(0., edges[last] - dx - edges[first]);
        if (cell.id != no_node) {
            const auto &format = style(cell.id);
            auto &box = result_.boxes_[cell.begin.boxes];
            const BoxEdges border { box.border.y, box.trailing.x, box.trailing.y, box.border.x };
            const auto padding = padding_edges(format, cell_width);
            if (collapsed) {
                box.content_size.width = max(0., box.content_size.width - (box.bounds.width - cell_width));
                box.bounds.width = cell_width;
            }
            if (growth > 0 || collapsed) {
                box.bounds.height += growth;
                box.content_size.height += growth;
                update_decoration(cell.begin.draws, box.bounds, border, padding, format, box.shared_borders);
            }
            finish_block(cell.begin, cell.end, cell.flow, border, padding);
        }
        if (collapsed)
            clip_fragments(cell.begin, cell.end, { 0., 0., cell_width, end - offset });
        const auto left = rtl ? width - edges[first] - cell_width : edges[first];
        const auto shift = rows[cell.row].offset;
        translate(cell.begin, cell.end, { origin.x + left + shift.x, offset + shift.y });
    }
    if (grid.borders.active()) {
        const auto end = result_.draws_.len();
        table_rules(grid, origin, width, edges.as_slice(), tops.as_slice(), rtl);
        if (end != result_.draws_.len())
            order_foreground(first_column.draws, first_context);
    }
    return Ok(Scalar(bottom - origin.y - caption_height));
}

void DocumentLayout::table_rules(const TableGrid &grid, Point origin, Scalar width, slice<Scalar> edges,
                                 slice<Scalar> tops, bool rtl) {
    const auto &borders = grid.borders;
    auto paint = [&](const TableLines &lines, const TableLines &cross, bool horizontal) {
        const auto along = horizontal ? edges : tops;
        const auto across = horizontal ? tops : edges;
        for (usize line {}; line < across.len(); ++line) {
            auto extent = [&](usize point, const TableRule &rule, bool start) {
                const auto first = line == usize() ? line : line - usize(1);
                const auto last = min(line + usize(1), cross.segments);
                const auto half = cross.half_width(point, first, last);
                if (half == 0)
                    return 0.;
                // Only one axis paints the intersection, including at a T junction.
                if (half * 2 > rule.width || (half * 2 == rule.width && !horizontal))
                    return -half;
                if (start ? point > usize() && lines.at(line, point - usize(1)).width > 0
                          : point < lines.segments && lines.at(line, point).width > 0)
                    return 0.;
                return half;
            };
            for (usize next {}; next < lines.segments;) {
                const auto first = next++;
                const auto &rule = lines.at(line, first);
                if (rule.width <= 0 || !rule.color.alpha)
                    continue;
                while (next < lines.segments && lines.at(line, next) == rule && extent(next, rule, false) >= 0)
                    ++next;
                const auto start = along[first] - extent(first, rule, true);
                const auto end = along[next] + extent(next, rule, false);
                if (end <= start)
                    continue;
                const auto offset = across[line] - rule.width / 2;
                Rect bounds = horizontal ? Rect { start, offset, end - start, rule.width }
                                         : Rect { offset, start, rule.width, end - start };
                bounds.x = origin.x + (rtl ? width - bounds.x - bounds.width : bounds.x);
                const auto kind = rule.style == BorderStyle::Dashed ? Layout::Kind::Dashed : rule.style == BorderStyle::Dotted ? Layout::Kind::Dotted
                                                                                                                               : Layout::Kind::Fill;
                result_.draws_.push({ kind, bounds, rule.color });
            }
        }
    };
    paint(borders.horizontal, borders.vertical, true);
    paint(borders.vertical, borders.horizontal, false);
}

void TableCache::clear() { cells_.clear(); }

auto TableCache::layout(const Document &document, const StyleCache &styles, Scalar width, ref<dyn<TextBackend>> text,
                        LayoutOptions options) -> Result<Layout, Error> {
    if (canvas_ != options.canvas_background) {
        clear();
        canvas_ = options.canvas_background;
    }
    auto result = DocumentLayout(document, styles, text, options, *this).run(width);
    for (auto &slot : cells_)
        if (slot && !rstd::exchange((*slot)->used, false))
            slot = None();
    return result;
}
} // namespace veccss
