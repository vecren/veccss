module veccss;
import rstd;
import :layout;
import :layout.geometry;
import :layout.document;
import :layout.grid;
import :layout.table;

using namespace rstd::prelude;
using namespace rstd::literals;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss {
using namespace layout_detail;

namespace {
struct IntrinsicFloats {
    Scalar left {}, right {}, widest {};

    void add(const ComputedStyle &style, Scalar width) {
        const auto clear = cleared_sides(style.clear, style.direction);
        if (clear.left)
            left = 0;
        if (clear.right)
            right = 0;
        auto &side = style.floating == FloatSide::Left ? left : right;
        side += max(0., width);
        widest = max(widest, left + right);
    }
};

auto marker_text(ListStyle style, int number) -> String {
    switch (style) {
    case ListStyle::None:
        return String {};
    case ListStyle::Disc:
        return String::make("•"_str);
    case ListStyle::Circle:
        return String::make("◦"_str);
    case ListStyle::Square:
        return String::make("▪"_str);
    case ListStyle::Decimal:
        return rstd::format("{}.", number);
    case ListStyle::UpperAlpha:
    case ListStyle::LowerAlpha: {
        if (number <= 0)
            return rstd::format("{}.", number);
        char reversed[16];
        const char first = style == ListStyle::UpperAlpha ? 'A' : 'a';
        unsigned len {};
        for (; number && len < sizeof(reversed); number /= 26) {
            --number;
            reversed[len++] = char(first + number % 26);
        }
        String result;
        while (len)
            result.push_ascii(reversed[--len]);
        result.push_ascii('.');
        return result;
    }
    case ListStyle::UpperRoman:
    case ListStyle::LowerRoman: {
        if (number <= 0 || number > 3999)
            return rstd::format("{}.", number);
        constexpr int values[] { 1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1 };
        constexpr ref<str> upper[] { "M"_str, "CM"_str, "D"_str, "CD"_str, "C"_str, "XC"_str, "L"_str, "XL"_str, "X"_str, "IX"_str, "V"_str, "IV"_str, "I"_str };
        constexpr ref<str> lower[] { "m"_str, "cm"_str, "d"_str, "cd"_str, "c"_str, "xc"_str, "l"_str, "xl"_str, "x"_str, "ix"_str, "v"_str, "iv"_str, "i"_str };
        String result;
        for (unsigned i {}; i < sizeof(values) / sizeof(*values); ++i) {
            while (number >= values[i]) {
                result.push_str(style == ListStyle::UpperRoman ? upper[i] : lower[i]);
                number -= values[i];
            }
        }
        result.push_ascii('.');
        return result;
    }
    }
    return String {};
}
} // namespace

auto DocumentLayout::block(NodeId id, Point origin, Scalar width, Link inherited_link, Index depth,
                           int list_number, Placement placement, BlockFlow *deferred) -> Result<Scalar, Error> {
    if (depth > max_depth)
        return Err(Error::Limit);
    const auto &node = document_.node(id);
    const auto &format = style(id);
    const auto link = link_for(id, inherited_link);
    auto margin = resolve_edges(format.margin, width, format.font_size);
    TableGrid table_data;
    if (format.is_table()) {
        auto prepared = table_grid(id, depth);
        if (!prepared)
            return Err(prepared.unwrap_err());
        table_data = prepared.unwrap();
    }
    const auto *shared = table_data.borders.active() ? &table_data.border : placement.shared_borders;
    const auto border = shared ? *shared : border_edges(format, width);
    const auto padding = padding_edges(format, width);
    const auto horizontal = border.horizontal() + padding.horizontal();
    const auto vertical = border.vertical() + padding.vertical();
    const bool force_width = placement.outer_width.is_some();
    const auto space_for_content = placement.outer_width.unwrap_or(width) - margin.horizontal() - horizontal;
    const auto available = max(0.0, space_for_content);
    auto content_width = force_width ? available : content_size(format.width, width, format.font_size, horizontal, format.border_box, available);
    const bool image = node.has_image();
    const bool frame = node.role == ContentRole::Frame;
    const bool embedded = frame || node.is_svg_viewport();
    const ImageSize image_size { image ? intrinsic_size(id) : ImageDimensions {}, format };
    const auto basis_height = placement.containing_height.unwrap_or(0.);
    Option<Scalar> definite_height;
    if (placement.outer_height)
        definite_height = Some(max(0., *placement.outer_height - margin.vertical() - vertical));
    else if (!placement.content_height && format.height.unit != LengthUnit::Auto && !format.height.is_intrinsic() &&
             (format.height.unit != LengthUnit::Percent || placement.containing_height))
        definite_height = Some(content_size(format.height, basis_height, format.font_size, vertical, format.border_box));
    const auto vertical_limits = height_limits(format, placement.containing_height, vertical);
    if (definite_height)
        *definite_height = vertical_limits.clamp(*definite_height);
    const bool preferred_ratio = format.aspect_ratio && !node.is_replaced() && !format.is_table() && !placement.table_cell;
    const bool ratio_border_box = format.border_box && !format.aspect_ratio_fallback;
    const auto ratio_x = ratio_border_box ? horizontal : 0.;
    const auto ratio_y = ratio_border_box ? vertical : 0.;
    const bool button = node.role == ContentRole::Normal && document_.control_kind(id) == ControlKind::Button;
    ControlMetrics control_size;
    if (node.is_replaced_control()) {
        const bool automatic = !force_width && (format.width.unit == LengthUnit::Auto || format.width.is_intrinsic());
        auto measured = control_metrics(id, automatic, true);
        if (!measured)
            return Err(measured.unwrap_err());
        control_size = measured.unwrap();
        if (automatic)
            content_width = control_size.width;
        if (!definite_height)
            definite_height = Some(vertical_limits.clamp(control_size.height));
    } else if (!force_width && (image || frame) && (format.width.unit == LengthUnit::Auto || format.width.is_intrinsic()))
        content_width = image_size.automatic_width(definite_height, vertical_limits, embedded ? 300.0 : format.font_size, available);
    else if (!force_width && preferred_ratio && format.width.unit == LengthUnit::Auto && definite_height)
        content_width = max(0., (*definite_height + ratio_y) * *format.aspect_ratio - ratio_x);
    else if (format.is_table()) {
        if (!force_width && (format.width.unit == LengthUnit::Auto || format.width.is_intrinsic())) {
            const auto natural = table_data.columns.maximum + table_data.horizontal_spacing();
            content_width = format.width.unit == LengthUnit::MaxContent ? natural : format.width.unit == LengthUnit::MinContent ? 0.
                                                                                                                                : min(available, natural);
        }
    } else if (!force_width && (format.width.is_intrinsic() || ((button || placement.fit_width) && format.width.unit == LengthUnit::Auto))) {
        const bool fit = format.width.unit == LengthUnit::FitContent || format.width.unit == LengthUnit::Auto;
        auto preferred = fit ? fit_content_width(id, width, depth, placement.containing_height, width)
                             : preferred_width(id, width, depth, placement.containing_height);
        if (!preferred)
            return Err(preferred.unwrap_err());
        content_width = max(0., *preferred - margin.horizontal() - horizontal);
    }
    const auto horizontal_limits = width_limits(format, width, horizontal);
    content_width = horizontal_limits.clamp(content_width);
    if (format.is_table())
        content_width = table_data.assign_columns(max(content_width, table_data.minimum(horizontal)));
    const bool isolated = result_.is_scroll_container(id, format) || format.layout_containment() ||
                          format.display == Display::TableCell || format.atomic_inline() || node.parent == document_.root();
    const bool avoid_floats = isolated || format.is_flex() || format.is_grid() || format.is_table() || node.is_replaced();
    Scalar alignment_width = space_for_content;
    const auto border_y = origin.y + margin.top;
    auto block_y = border_y;
    while (placement.floats && avoid_floats) {
        const auto row = placement.floats->row(origin.x, block_y, width);
        if (row.bottom <= block_y)
            break;
        const auto left = max(margin.left, row.left);
        const auto right = max(margin.right, row.right);
        const auto space = width - left - right - horizontal;
        const bool shrink = !force_width && format.width.unit == LengthUnit::Auto && !node.is_replaced() &&
                            !format.is_table() && !(preferred_ratio && definite_height);
        const auto fit = shrink ? horizontal_limits.clamp(max(0., space)) : content_width;
        if (fit <= space) {
            margin.left = left;
            alignment_width = space;
            content_width = fit;
            break;
        }
        block_y = row.bottom;
    }
    const auto clearance = block_y - border_y;
    const bool ratio_height = preferred_ratio && !definite_height && format.height.unit == LengthUnit::Auto;
    if (ratio_height) {
        const auto transferred = (content_width + ratio_x) / *format.aspect_ratio - ratio_y;
        definite_height = Some(vertical_limits.clamp(max(0., transferred)));
    }
    if (!valid_extent(content_width))
        return Err(Error::Limit);
    const bool auto_left = format.margin.left.unit == LengthUnit::Auto;
    const bool auto_right = format.margin.right.unit == LengthUnit::Auto;
    if (!placement.external_margins) {
        const auto free = alignment_width - content_width;
        if (placement.reverse_x && (!auto_right || free < 0))
            margin.left += free;
        else if (auto_left)
            margin.left += max(0.0, free) / (auto_right ? 2 : 1);
    }
    const auto box_width = content_width + horizontal;
    const auto relative = relative_offset(format, width, placement.containing_height);
    origin.x += relative.x;
    origin.y += relative.y + clearance;
    const auto x = origin.x + margin.left;
    auto y = origin.y + margin.top;
    Point content { x + border.left + padding.left, y + border.top + padding.top };
    const auto start = mark();
    const auto box = result_.boxes_.len();
    result_.boxes_.push({ id, {}, { border.left, border.top }, { border.right, border.bottom } });
    result_.boxes_[box].shared_borders = shared != nullptr;
    const auto first_draw = reserve_decoration(border, format, shared != nullptr);
    const auto contents = mark();
    const auto first_absolute = positioned_.len();
    const auto enclosing = current_context_;
    if (auto group = placement.paint_group ? placement.paint_group : paint_group(id)) {
        current_context_ = *group;
        contexts_[enclosing].children.push(usize(current_context_));
        contexts_[current_context_].begin = start;
        contexts_[current_context_].contents = contents;
        if (format.position == BoxPosition::Sticky && containing_box_)
            sticky_boxes_.push({ current_context_, *containing_box_ });
    }

    if (format.display == Display::ListItem && format.list_style != ListStyle::None) {
        Paragraph marker;
        auto label = marker_text(format.list_style, list_number);
        marker.add(label.as_str(), text_style(format), {});
        const auto marker_width = format.font_size * 2;
        auto painted = paragraph(marker, format, { content.x - marker_width, content.y }, marker_width);
        if (painted.is_err())
            return Err(painted.unwrap_err());
    }
    Option<Scalar> first_baseline, last_baseline;
    auto layout_content = [&]() -> Result<Scalar, Error> {
        if (image || frame)
            return Ok(Scalar(embedded ? 150.0 : format.font_size));
        if (node.is_replaced_control()) {
            if (control_size.baseline)
                last_baseline = Some(*control_size.baseline + (*definite_height - control_size.line_height) / 2);
            else if (node.role == ContentRole::TextInput)
                last_baseline = Some(*definite_height + padding.bottom + border.bottom);
            return control(id, content, content_width, *definite_height, control_size);
        }
        if (format.is_table()) {
            if (!table_data.captions.is_empty()) {
                auto captions = table_captions(table_data, { x, y }, box_width, link, depth);
                if (!captions)
                    return Err(captions.unwrap_err());
                content.y += table_data.caption_top;
            }
            return table(id, content, content_width, definite_height, link, depth, table_data);
        }
        if (format.is_flex())
            return flex(id, content, content_width, definite_height, vertical_limits, link, depth);
        if (format.is_grid())
            return grid(id, content, content_width, definite_height, link, depth, first_baseline);
        if (node.role != ContentRole::Normal || node.is_text()) {
            Paragraph inline_only;
            auto appended = inline_content(inline_only, id, content_width, link, depth, definite_height);
            if (appended.is_err())
                return Err(appended.unwrap_err());
            return paragraph(inline_only, format, content, content_width, id, &last_baseline);
        }
        auto *margins = isolated ? nullptr : placement.margins;
        if (margins) {
            margins->open_start = border.top + padding.top == 0;
            margins->open_end = !definite_height && border.bottom + padding.bottom == 0 && !format.clears_floats_after;
            margins->through = vertical == 0 && vertical_limits.lower == 0 && definite_height.unwrap_or(0.) == 0 &&
                               !format.clears_floats_after;
        }
        return flow(id, content, content_width, link, depth, definite_height, isolated ? nullptr : placement.floats, {}, &last_baseline, margins);
    };
    auto containing = rstd::exchange(containing_box_, Some(usize(box)));
    auto laid_out = layout_content();
    containing_box_ = rstd::move(containing);
    if (laid_out.is_err())
        return Err(laid_out.unwrap_err());
    if (placement.margins)
        y += placement.margins->shift;
    const auto natural_height = laid_out.unwrap();
    auto content_height = definite_height.unwrap_or(Scalar(natural_height));
    if (placement.table_cell ||
        (ratio_height && format.min_height.unit == LengthUnit::Auto && !scrollable(format.overflow_y)))
        content_height = max(content_height, natural_height);
    const bool center_button = button && !format.is_flex() && !format.is_grid() && !format.is_table();
    const auto grid_begin = table_data.captions.is_empty() ? contents : table_data.grid_begin;
    const BlockFlow flow { grid_begin, mark(), natural_height, center_button };
    if ((image || frame) && !definite_height)
        content_height = image_size.automatic_height(content_width, content_height);
    content_height = vertical_limits.clamp(content_height);
    if (format.is_table())
        content_height = max(content_height, natural_height);
    if (!valid_extent(content_height))
        return Err(Error::Limit);
    const auto grid_height = content_height + padding.vertical() + border.vertical();
    if (!table_data.captions.is_empty())
        translate(table_data.bottom_begin, grid_begin, { 0, grid_height });
    const auto height = grid_height + table_data.caption_top + table_data.caption_bottom;
    auto &outer = result_.boxes_[box];
    if (first_baseline)
        outer.first_baseline = Some(border.top + padding.top + *first_baseline);
    if (last_baseline)
        outer.last_baseline = Some(border.top + padding.top + *last_baseline);
    else if (button)
        outer.last_baseline = Some(border.top + padding.top + content_height);
    outer.bounds = { x, y, box_width, height };
    outer.content_size = { content_width, content_height };
    outer.content_offset = { padding.left, padding.top };
    if (format.is_table()) {
        // DOM geometry describes the borderless wrapper, including the caption.
        outer.border = outer.trailing = {};
        outer.content_offset = { padding.left + border.left, padding.top + border.top + table_data.caption_top };
    }
    if (image) {
        const Rect bounds { content.x, content.y, content_width, content_height };
        draw_image(outer, bounds, image_size.natural);
        if (link.id != no_node && !place_link(link_index(link.id), link.target, bounds))
            return Err(Error::Limit);
    }
    if (frame) {
        outer.hit_part = Layout::Box::HitPart::Frame;
        const Rect bounds { content.x, content.y, content_width, content_height };
        draw_frame(id, format, bounds, inner_radius(outer.bounds, bounds, corner_radius(outer.bounds, format)));
    }
    const Rect decorated { x, y + table_data.caption_top, box_width, grid_height };
    if (canvas_background_ && node.parent == document_.root())
        canvas_origin_ = Some(BackgroundBoxes { decorated, border, padding });
    update_decoration(first_draw, decorated, border, padding, format, outer.shared_borders);
    const bool root = node.parent == document_.root();
    const bool contains_fixed = format.establishes_containing_block(BoxPosition::Fixed, root);
    if (positioned_.len() > first_absolute && format.establishes_containing_block(BoxPosition::Absolute, root)) {
        auto placed = place_positioned(first_absolute, inset(result_.boxes_[box].bounds, border), contains_fixed ? ContainingBlock::Transformed : ContainingBlock::Positioned);
        if (!placed)
            return Err(placed.unwrap_err());
    }
    // Flex, grid and table parents may still change the reference box.
    if (deferred)
        *deferred = flow;
    else
        finish_block(start, mark(), flow, border, padding);
    if (current_context_ != enclosing) {
        auto &group = contexts_[current_context_];
        // A positioned cell without its own stacking context shares the table's background pass.
        if (placement.shared_borders && !group.isolated)
            group.begin.draws = contents.draws;
        foreground(group.begin);
        group.end = mark();
        current_context_ = enclosing;
    } else if (format.atomic_inline() || format.floating != FloatSide::None || image) {
        foreground(start);
    }
    return Ok(Scalar(clearance + height + margin.vertical()));
}

auto DocumentLayout::preferred_width(NodeId id, Scalar width, Index depth, Option<Scalar> height_basis,
                                     WidthMeasure measure, IntrinsicWidth mode, Option<slice<NodeId>> contents)
    -> Result<Scalar, Error> {
    if (depth > max_depth)
        return Err(Error::Limit);
    const auto &node = document_.node(id);
    const auto &format = style(id);
    const auto border = border_edges(format, width);
    const auto padding = padding_edges(format, width);
    const auto margin = resolve_edges(format.margin, width, format.font_size);
    const auto extra = border.horizontal() + padding.horizontal();
    const auto outer = contents ? 0. : extra + margin.horizontal();
    if (measure == WidthMeasure::MinimumContribution) {
        if ((format.width.unit == LengthUnit::Auto || format.width.unit == LengthUnit::Percent) &&
            (format.min_width.unit != LengthUnit::Auto || scrollable(format.overflow_x)))
            return Ok(content_size(format.min_width, 0, format.font_size, extra, format.border_box) + outer);
        measure = WidthMeasure::Contribution;
        mode = IntrinsicWidth::MinContent;
    }
    auto measured_width = [&](Scalar content) -> Result<Scalar, Error> {
        // A child's contribution includes definite limits. Its flex base size does not.
        if (measure == WidthMeasure::Contribution)
            content = size_limits(format, format.min_width, format.max_width, {}, extra).clamp(content);
        return Ok(content + outer);
    };
    // A percentage depending on the parent's intrinsic width cannot size the parent.
    const bool cyclic = measure == WidthMeasure::Contribution && format.width.unit == LengthUnit::Percent &&
                        (!node.is_replaced() || node.is_replaced_control());
    if (cyclic && node.is_replaced_control() && mode == IntrinsicWidth::MinContent)
        return measured_width(content_size(format.width, 0, format.font_size, extra, format.border_box));
    const bool specified = measure != WidthMeasure::Content && !cyclic && format.width.unit != LengthUnit::Auto && !format.width.is_intrinsic();
    if (measure == WidthMeasure::Contribution && format.width.unit == LengthUnit::MaxContent)
        mode = IntrinsicWidth::MaxContent;
    if (measure != WidthMeasure::Content && format.width.unit == LengthUnit::MinContent)
        mode = IntrinsicWidth::MinContent;
    if (!contents && format.is_table()) {
        auto grid = table_grid(id, depth);
        if (!grid)
            return Err(grid.unwrap_err());
        const auto insets = grid->borders.active() ? grid->border.horizontal() : extra;
        const auto minimum = grid->minimum(insets);
        auto preferred = mode == IntrinsicWidth::MinContent ? minimum : grid->columns.maximum + grid->horizontal_spacing();
        if (specified)
            preferred = content_size(format.width, width, format.font_size, insets, format.border_box);
        if (measure == WidthMeasure::Contribution)
            preferred = size_limits(format, format.min_width, format.max_width, {}, insets).clamp(preferred);
        preferred = max(minimum, preferred);
        if (grid->collapsed_columns)
            preferred = grid->assign_columns(preferred);
        nested_tables_.insert(NodeId(id), grid.unwrap());
        return Ok(preferred + insets + margin.horizontal());
    }
    if (specified)
        return measured_width(content_size(format.width, width, format.font_size, extra, format.border_box));
    if (node.has_image() || node.role == ContentRole::Frame)
        return Ok(Scalar(inline_replaced_size(id, format, width, height_basis).width));
    if (node.is_replaced_control()) {
        auto measured = control_metrics(id, true);
        if (!measured)
            return Err(measured.unwrap_err());
        return measured_width(measured->width);
    }
    const auto height = content_height_basis(format, height_basis, border.vertical() + padding.vertical(), margin.vertical(), false);
    Scalar maximum {};
    IntrinsicFloats floats;
    Paragraph source;
    auto flush = [&]() -> Result<empty, Error> {
        if (source.text.is_empty() && floats.widest == 0)
            return Ok(empty {});
        Scalar advance {};
        if (source.atomic_only && !source.images.is_empty()) {
            const bool wrap = format.white_space == WhiteSpace::Normal || format.white_space == WhiteSpace::PreWrap;
            const bool single = (mode == IntrinsicWidth::MinContent && wrap) || format.writing_mode != WritingMode::HorizontalTb;
            Scalar space {};
            if (!single) {
                auto metrics = atomic_metrics(source, format, false);
                if (!metrics)
                    return Err(metrics.unwrap_err());
                space = metrics->space;
            }
            for (usize i {}; i < source.images.len(); ++i) {
                const auto item = source.images[i].size.width;
                advance = single ? max(advance, item) : advance + item + (source.placements[i].space_before ? space : 0.);
            }
        } else if (!source.text.is_empty()) {
            auto measured = measure_paragraph(source, format, width, Some(IntrinsicWidth(mode)), id);
            if (!measured)
                return Err(measured.unwrap_err());
            advance = (*measured)->size.width;
            if (!valid_extent(advance))
                return Err(Error::Backend);
        }
        maximum = max(maximum, advance + floats.widest);
        floats = {};
        source = {};
        return Ok(empty {});
    };
    if (node.is_text() || node.role != ContentRole::Normal) {
        auto added = inline_content(source, id, width, {}, depth, height, Some(IntrinsicWidth(mode)));
        if (!added)
            return Err(added.unwrap_err());
    } else if (format.is_grid()) {
        const auto minimum = measure == WidthMeasure::Preferred ? width_limits(format, width, extra).lower
                                                                : size_limits(format, format.min_width, format.max_width, {}, extra).lower;
        auto tracks = prepare_grid(id, {}, height, depth, mode, minimum);
        if (!tracks)
            return Err(tracks.unwrap_err());
        maximum = tracks->width;
    } else if (format.is_flex()) {
        const bool row = format.flex.row();
        const bool single_line = row && !(format.flex.wrap && mode == IntrinsicWidth::MinContent);
        // Percentage gutters have no definite basis during intrinsic sizing.
        const auto gap = format.flex.column_gap.used(0, format.font_size);
        bool first = true;
        for (Vec<NodeId> flat; auto child : box_children(id, flat)) {
            if (item_kind(document_.node(child), style(child)) != ItemKind::Item)
                continue;
            const auto &child_style = style(child);
            const auto &flex = child_style.flex;
            Scalar contribution {};
            if (row && !flex.grow && !flex.shrink && flex.basis.unit == LengthUnit::Px) {
                const auto inset = border_edges(child_style, width).horizontal() +
                                   padding_edges(child_style, width).horizontal();
                const auto basis = content_size(flex.basis, width, child_style.font_size, inset, child_style.border_box);
                contribution = width_limits(child_style, width, inset).clamp(basis) + inset +
                               resolve_edges(child_style.margin, width, child_style.font_size).horizontal();
            } else if (row && height && !format.flex.wrap && document_.node(child).has_image() &&
                       child_style.height.unit == LengthUnit::Auto && flex_alignment(format.flex, child_style) == FlexAlign::Stretch) {
                contribution = inline_replaced_size(child, child_style, width, height, true).width;
            } else {
                auto item = preferred_width(child, width, depth + 1, height, WidthMeasure::Contribution, mode);
                if (!item)
                    return Err(item.unwrap_err());
                contribution = *item;
            }
            maximum = single_line ? maximum + (first ? 0 : gap) + contribution : max(maximum, contribution);
            first = false;
        }
    } else {
        if (!contents)
            source.generated(format.before, {}, width, height);
        auto items = flow_items(id, {}, depth, width, height, contents);
        if (!items)
            return Err(items.unwrap_err());
        for (const auto &item : *items) {
            const auto child = item.id;
            const auto &child_style = style(child);
            if (out_of_flow(child_style.position))
                continue;
            if (child_style.floating != FloatSide::None) {
                auto contribution = preferred_width(child, width, item.depth, height, WidthMeasure::Contribution, mode);
                if (!contribution)
                    return Err(contribution.unwrap_err());
                // Floats may stack at min-content, but share the unwrapped line at max-content.
                if (mode == IntrinsicWidth::MinContent)
                    maximum = max(maximum, *contribution);
                else
                    floats.add(child_style, *contribution);
                continue;
            }
            if (floats.widest > 0 && document_.node(child).role == ContentRole::LineBreak) {
                auto measured = flush();
                if (!measured)
                    return Err(measured.unwrap_err());
                continue;
            }
            if (child_style.display == Display::Inline || child_style.atomic_inline() || document_.node(child).is_text()) {
                auto added = inline_content(source, child, width, item.link, item.depth, height, Some(IntrinsicWidth(mode)));
                if (!added)
                    return Err(added.unwrap_err());
                continue;
            }
            auto measured = flush();
            if (!measured)
                return Err(measured.unwrap_err());
            auto child_width = preferred_width(child, width, item.depth, height, WidthMeasure::Contribution, mode);
            if (!child_width)
                return Err(child_width.unwrap_err());
            maximum = max(maximum, *child_width);
        }
        if (!contents)
            source.generated(format.after, {}, width, height);
    }
    auto measured = flush();
    if (!measured)
        return Err(measured.unwrap_err());
    return measured_width(maximum);
}

auto DocumentLayout::fit_content_width(NodeId id, Scalar width, Index depth, Option<Scalar> height, Scalar available)
    -> Result<Scalar, Error> {
    auto maximum = preferred_width(id, width, depth, height);
    if (!maximum || *maximum <= available)
        return maximum;
    auto minimum = preferred_width(id, width, depth, height, WidthMeasure::Preferred, IntrinsicWidth::MinContent);
    if (!minimum)
        return Err(minimum.unwrap_err());
    return Ok(min(*maximum, max(available, *minimum)));
}

auto DocumentLayout::place_positioned(usize first, Rect bounds, ContainingBlock kind) -> Result<empty, Error> {
    if (first == positioned_.len())
        return Ok(empty {});
    Vec<PositionedChild> children;
    auto keep = first;
    for (auto i = first; i < positioned_.len(); ++i) {
        const auto child = positioned_[i];
        const auto &format = child.generated ? *child.generated : style(child.id);
        if (format.position == BoxPosition::Fixed && kind == ContainingBlock::Positioned)
            positioned_[keep++] = child;
        else
            children.push(PositionedChild(child));
    }
    positioned_.truncate(keep);
    for (const auto &child : children) {
        const auto &format = child.generated ? *child.generated : style(child.id);
        auto containing = bounds;
        if (format.position == BoxPosition::Fixed && kind == ContainingBlock::Viewport) {
            if (result_.layout_on_scroll_) {
                containing.x = options_.scroll_x;
                containing.y = options_.scroll_y;
            } else {
                // Defer root scroll until stacking has resolved the final fragment order.
                contexts_[*child.paint_group].viewport_fixed = true;
                reorder_ = true;
            }
            result_.has_fixed_ = true;
        }
        const auto &offset = format.inset;
        const auto left = offset.left.used(containing.width, format.font_size);
        const auto top = offset.top.used(containing.height, format.font_size);
        const auto right = offset.right.used(containing.width, format.font_size);
        const auto bottom = offset.bottom.used(containing.height, format.font_size);
        const bool has_left = offset.left.unit != LengthUnit::Auto;
        const bool has_right = offset.right.unit != LengthUnit::Auto;
        const bool has_top = offset.top.unit != LengthUnit::Auto;
        const bool has_bottom = offset.bottom.unit != LengthUnit::Auto;
        Placement placement { .containing_height = Some(Scalar(containing.height)), .external_margins = true, .paint_group = child.paint_group };
        if (format.height.unit == LengthUnit::Auto && has_top && has_bottom && !format.is_table())
            placement.outer_height = Some(max(0., containing.height - top - bottom));
        const bool transfer = format.aspect_ratio && !format.is_table() &&
                              (placement.outer_height || (format.height.unit != LengthUnit::Auto && !format.height.is_intrinsic()));
        if (format.width.unit == LengthUnit::Auto && (child.generated || !document_.node(child.id).is_replaced())) {
            const auto available = max(0., containing.width - left - right);
            if (has_left && has_right && !format.is_table())
                placement.outer_width = Some(Scalar(available));
            else if (!child.generated && !transfer) {
                auto preferred = fit_content_width(child.id, containing.width, child.depth, placement.containing_height, available);
                if (!preferred)
                    return Err(preferred.unwrap_err());
                placement.outer_width = Some(preferred.unwrap());
            }
        }
        const auto start = mark();
        const auto margin = resolve_edges(format.margin, containing.width, format.font_size);
        Size extent;
        if (child.generated) {
            extent = generated_size(format, containing.width, placement.containing_height, placement.outer_width, placement.outer_height);
            if (!valid_extent(extent.width) || !valid_extent(extent.height))
                return Err(Error::Limit);
            const auto box = inset({ 0, 0, extent.width, extent.height }, margin);
            paint_generated(format, box, containing.width, child.paint_group);
        } else {
            auto placed = block(child.id, {}, containing.width, child.link, child.depth, 1, placement);
            if (!placed)
                return Err(placed.unwrap_err());
            extent = { result_.boxes_[start.boxes].bounds.width + margin.horizontal(), *placed };
        }
        const bool center = !child.generated && document_.node(child.id).top_layer != TopLayerKind::None;
        const auto auto_start = [](Length start, Length end, Scalar free) {
            if (start.unit != LengthUnit::Auto)
                return 0.;
            return end.unit == LengthUnit::Auto ? max(0., free) / 2 : free;
        };
        const auto dx = has_left && has_right ? auto_start(format.margin.left, format.margin.right, containing.width - left - right - extent.width) : 0;
        const auto dy = has_top && has_bottom ? auto_start(format.margin.top, format.margin.bottom, containing.height - top - bottom - extent.height) : 0;
        const auto x = has_left    ? containing.x + left + dx
                       : has_right ? containing.x + containing.width - right - extent.width
                       : center    ? containing.x + max(0., (containing.width - extent.width) / 2)
                                   : child.anchor.x - child.alignment.x * extent.width;
        const auto y = has_top      ? containing.y + top + dy
                       : has_bottom ? containing.y + containing.height - bottom - extent.height
                       : center     ? containing.y + max(0., (containing.height - extent.height) / 2)
                                    : child.anchor.y - child.alignment.y * extent.height;
        translate(start, mark(), { x, y });
        if (kind == ContainingBlock::Viewport && format.position != BoxPosition::Fixed && !center)
            result_.scroll_extent_ = scroll_extent(start, mark(), result_.scroll_extent_);
    }
    if (kind != ContainingBlock::Positioned && positioned_.len() > first)
        return place_positioned(first, bounds, kind);
    return Ok(empty {});
}
} // namespace veccss
