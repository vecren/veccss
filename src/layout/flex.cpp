module veccss;
import rstd;
import :layout;
import :layout.geometry;
import :layout.document;

using namespace rstd::prelude;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss {
using namespace layout_detail;

namespace {
struct FlexItem {
    NodeId id;
    Scalar extras {}, basis {}, target {}, cross {};
    Scalar minimum_cap {}, transferred {};
    SizeLimits limits;
    FlexAlign align { FlexAlign::Stretch };
    Scalar grow {}, shrink {};
    bool frozen {}, definite {};
    int violation {};
    Placement placement;
    FragmentMark begin {}, end {};
    BlockFlow flow;
};

struct FlexLine {
    usize first, end;
    Scalar cross {}, occupied {};
};

void distribute(Vec<FlexItem> &items, FlexLine &line, Scalar available, Scalar gap) {
    const auto gaps = gap * Scalar((line.end - line.first - usize(1)).to_primitive());
    const bool grow = line.occupied < available;
    for (auto i = line.first; i < line.end; ++i) {
        auto &item = items[i];
        item.frozen = grow ? item.grow == 0 || item.basis > item.target : item.shrink == 0 || item.basis < item.target;
    }
    // Opposing min and max violations can cancel. Freeze only the side that needs redistribution.
    Option<Scalar> initial_free;
    for (;;) {
        Scalar free = available - gaps, factors {}, scaled {};
        for (auto i = line.first; i < line.end; ++i) {
            const auto &item = items[i];
            free -= item.extras + (item.frozen ? item.target : item.basis);
            if (!item.frozen) {
                factors += grow ? item.grow : item.shrink;
                scaled += grow ? item.grow : item.shrink * item.basis;
            }
        }
        if (!initial_free)
            initial_free = Some(Scalar(free));
        if (factors < 1)
            free = grow ? min(free, *initial_free * factors) : max(free, *initial_free * factors);
        Scalar total_violation {};
        for (auto i = line.first; i < line.end; ++i) {
            auto &item = items[i];
            if (item.frozen)
                continue;
            const auto factor = grow ? item.grow : item.shrink * item.basis;
            const auto target = item.basis + (scaled == 0 ? 0 : free * factor / scaled);
            item.target = item.limits.clamp(target);
            const auto violation = item.target - target;
            item.violation = (violation > 0) - (violation < 0);
            total_violation += violation;
        }
        if (total_violation == 0)
            break;
        const auto freeze = total_violation > 0 ? 1 : -1;
        for (auto i = line.first; i < line.end; ++i)
            if (items[i].violation == freeze)
                items[i].frozen = true;
    }
    line.occupied = gaps;
    for (auto i = line.first; i < line.end; ++i)
        line.occupied += items[i].target + items[i].extras;
}
} // namespace

auto DocumentLayout::flex(NodeId id, Point origin, Scalar width, Option<Scalar> height, SizeLimits limits, Link link, Index depth)
    -> Result<Scalar, Error> {
    const auto &container = style(id);
    const auto &flex = container.flex;
    const bool row = flex.row();
    const bool rtl = container.direction == Direction::Rtl;
    const bool reverse_main = flex.reversed() != (row && rtl);
    const bool reverse_cross = flex.wrap_reverse != (!row && rtl);
    auto main = row ? width : height.unwrap_or(limits.clamp(max_extent));
    const auto row_gap = max(0., flex.row_gap.used(height.unwrap_or(0.), container.font_size));
    const auto column_gap = max(0., flex.column_gap.used(width, container.font_size));
    const auto main_gap = row ? column_gap : row_gap;
    const auto cross_gap = row ? row_gap : column_gap;
    // Stretch can change a nested container's alignment and the basis of percentage descendants.
    // Keep speculative fragments out of the paint and hit-test lists.
    Option<Box<DocumentLayout>> probe;
    if (!measuring_flex_ && (!row || !height || flex.wrap)) {
        auto walk = document_.shadow_including_subtree(id);
        while (auto descendant = walk.next()) {
            const auto parent = document_.node(*descendant).parent;
            if (*descendant == id || parent == no_node)
                continue;
            const auto &child = style(*descendant);
            if (parent == id) {
                if ((!child.is_flex() && !child.is_grid()) || item_kind(document_.node(*descendant), child) != ItemKind::Item)
                    continue;
                if (row) {
                    if (child.height.unit != LengthUnit::Auto || flex_alignment(flex, child) != FlexAlign::Stretch)
                        continue;
                } else if (!child.flex.grow && !child.flex.shrink)
                    continue;
            } else {
                const bool column_basis = child.flex.basis.unit == LengthUnit::Percent &&
                                          style(parent).is_flex() && !style(parent).flex.row();
                if (!column_basis && child.height.unit != LengthUnit::Percent && child.min_height.unit != LengthUnit::Percent &&
                    (!child.max_height || child.max_height->unit != LengthUnit::Percent))
                    continue;
            }
            probe = Some(Box<DocumentLayout>::make(DocumentLayout(document_, styles_, text_, options_)));
            (*probe)->measuring_flex_ = true;
            (*probe)->contexts_.push({ {}, {} });
            (*probe)->image_sizes_ = rstd::move(image_sizes_);
            break;
        }
    }
    auto &measurement = probe ? **probe : *this;
    Vec<FlexItem> items;
    struct Pending {
        usize before_item;
        PositionedChild child;
    };
    Vec<Pending> positioned;
    auto pseudo = [&](const Option<Box<GeneratedText>> &content) {
        if (content && (*content)->is_box() && out_of_flow((*content)->style.position))
            positioned.push({ items.len(), { no_node, {}, link, depth + 1, {}, {}, &(*content)->style } });
    };
    // Reserve stacking order alongside real items. Static positions need the final cross size.
    usize next_positioned {};
    auto before_item = [&](usize index) {
        while (next_positioned < positioned.len() && positioned[next_positioned].before_item == index) {
            auto &child = positioned[next_positioned++].child;
            child.paint_group = paint_group(child.id, child.generated);
        }
    };
    pseudo(container.before);
    Scalar occupied {};
    bool minimum_can_grow {};
    Vec<NodeId> ordered;
    for (auto child : ordered_children(id, ordered)) {
        const auto &node = document_.node(child);
        const auto &format = style(child);
        switch (item_kind(node, format)) {
        case ItemKind::Skip:
            continue;
        case ItemKind::Positioned:
            positioned.push({ items.len(), { child, {}, link, depth + 1 } });
            continue;
        case ItemKind::Item:
            break;
        }
        const auto margin = resolve_edges(format.margin, width, format.font_size);
        const auto padding = padding_edges(format, width);
        const auto border = border_edges(format, width);
        const auto horizontal = border.horizontal() + padding.horizontal();
        const auto vertical = border.vertical() + padding.vertical();
        FlexItem item { child };
        item.align = self_alignment(flex_alignment(flex, format), format, !row, reverse_cross);
        item.extras = row ? horizontal + margin.horizontal() : vertical + margin.vertical();
        item.grow = format.flex.grow;
        item.shrink = format.flex.shrink;
        auto basis = format.flex.basis;
        if (basis.unit == LengthUnit::Auto && !format.flex.content_basis)
            basis = row ? format.width : format.height;
        const bool definite = basis.unit != LengthUnit::Auto && !basis.is_intrinsic() &&
                              (row || height || basis.unit != LengthUnit::Percent);
        item.definite = definite;
        if (definite)
            item.basis = content_size(basis, main, format.font_size, row ? horizontal : vertical, format.border_box);
        item.limits = row ? width_limits(format, width, horizontal) : height_limits(format, height, vertical);
        const bool fit_cross = !row && format.width.unit == LengthUnit::Auto && (item.align != FlexAlign::Stretch || flex.wrap);
        const ImageSize image { row && node.has_image() ? measurement.intrinsic_size(child) : ImageDimensions {}, format };
        if (row && node.has_image() && image.ratio > 0) {
            const auto cross = content_height_basis(format, height, vertical, margin.vertical(), !flex.wrap && item.align == FlexAlign::Stretch);
            const auto vertical_limits = height_limits(format, height, vertical);
            const auto automatic = image.automatic_width(cross, vertical_limits, format.font_size, width - item.extras);
            if (!definite)
                item.basis = automatic;
            if (format.min_width.unit == LengthUnit::Auto && !scrollable(format.overflow_x) && image.natural) {
                auto minimum = automatic;
                if (format.width.unit != LengthUnit::Auto && !format.width.is_intrinsic())
                    minimum = min(minimum, content_size(format.width, width, format.font_size, horizontal, format.border_box));
                item.limits.lower = min(item.limits.upper, minimum);
            }
        } else if ((row && !definite) || fit_cross) {
            auto preferred = measurement.preferred_width(child, width, depth + 1, height);
            if (!preferred)
                return Err(preferred.unwrap_err());
            if (row)
                item.basis = max(0., *preferred - item.extras);
            else
                item.cross = min(width, *preferred);
        }
        if (!row) {
            auto &placement = item.placement;
            placement.containing_height = height;
            placement.external_margins = true;
            placement.content_height = format.flex.content_basis || (!definite && basis.unit == LengthUnit::Percent);
            if (fit_cross)
                placement.outer_width = Some(Scalar(item.cross));
            else if (node.is_replaced_control() && format.width.unit == LengthUnit::Auto)
                placement.outer_width = Some(Scalar(width));
            if (definite)
                placement.outer_height = Some(item.limits.clamp(item.basis) + item.extras);
            if (!probe)
                before_item(items.len());
            item.begin = measurement.mark();
            auto measured = measurement.block(child, {}, width, link, depth + 1, 1, placement, &item.flow);
            if (!measured)
                return Err(measured.unwrap_err());
            item.end = measurement.mark();
            item.cross = measurement.result_.boxes_[item.begin.boxes].bounds.width + margin.horizontal();
            if (!definite)
                item.basis = max(0., *measured - item.extras);
            if (!node.is_replaced() && format.min_height.unit == LengthUnit::Auto && !scrollable(format.overflow_y)) {
                auto cap = item.limits.upper;
                if (format.height.unit != LengthUnit::Auto && !format.height.is_intrinsic() &&
                    (height || format.height.unit != LengthUnit::Percent))
                    cap = min(cap, content_size(format.height, height.unwrap_or(0.), format.font_size, vertical, format.border_box));
                item.limits.lower = min(cap, item.flow.height);
            }
        }
        if (!valid_extent(item.basis))
            return Err(Error::Limit);
        item.target = item.limits.clamp(item.basis);
        if (row && !node.is_replaced() && format.min_width.unit == LengthUnit::Auto && !scrollable(format.overflow_x)) {
            item.minimum_cap = item.limits.upper;
            if (format.width.unit != LengthUnit::Auto && !format.width.is_intrinsic())
                item.minimum_cap = min(item.minimum_cap, content_size(format.width, width, format.font_size, horizontal, format.border_box));
            if (format.aspect_ratio && format.height.unit != LengthUnit::Auto &&
                (format.height.unit != LengthUnit::Percent || height)) {
                auto cross = content_size(format.height, height.unwrap_or(0.), format.font_size, vertical, format.border_box);
                cross = height_limits(format, height, vertical).clamp(cross);
                const bool outer = format.border_box && !format.aspect_ratio_fallback;
                item.transferred = max(0., (cross + (outer ? vertical : 0.)) * *format.aspect_ratio - (outer ? horizontal : 0.));
            }
            minimum_can_grow |= item.minimum_cap > item.target && (definite || item.transferred > item.target);
        }
        occupied += item.target + item.extras + (items.is_empty() ? 0. : main_gap);
        items.push(rstd::move(item));
    }
    pseudo(container.after);
    auto place_absolute = [&](Scalar natural_height) {
        // The flex container supplies the static position, even when another box establishes the containing block.
        for (auto &pending : positioned) {
            auto &child = pending.child;
            const auto &self = (child.generated ? *child.generated : style(child.id)).flex.align_self;
            const auto alignment = self ? *self : flex.align;
            auto a = spacing(flex.justify, 1, usize(1)).offset;
            auto b = spacing(alignment, 1, usize(1)).offset;
            if (reverse_main)
                a = 1 - a;
            if (reverse_cross)
                b = 1 - b;
            const Point fraction = row ? Point { a, b } : Point { b, a };
            child.alignment = fraction;
            child.anchor = { origin.x + width * fraction.x, origin.y + height.unwrap_or(natural_height) * fraction.y };
            defer_positioned(rstd::move(child));
        }
        return Ok(Scalar(natural_height));
    };
    if (items.is_empty()) {
        if (probe)
            image_sizes_ = rstd::move(measurement.image_sizes_);
        return place_absolute(limits.clamp(0));
    }

    // An auto basis already fits its min-content width. A smaller explicit basis can change line breaks.
    if (row && (occupied > main || minimum_can_grow)) {
        for (auto &item : items) {
            if (item.minimum_cap <= 0 || (!item.shrink && item.minimum_cap <= item.target))
                continue;
            auto min_content = measurement.preferred_width(item.id, width, depth + 1, height, WidthMeasure::Content, IntrinsicWidth::MinContent);
            if (!min_content)
                return Err(min_content.unwrap_err());
            const auto minimum = max(item.transferred, *min_content - item.extras);
            item.limits.lower = min(item.minimum_cap, minimum);
            item.target = item.limits.clamp(item.basis);
        }
    }
    Vec<FlexLine> lines;
    FlexLine line {};
    for (usize i {}; i < items.len(); ++i) {
        const auto extent = items[i].target + items[i].extras;
        if (flex.wrap && line.first != i && line.occupied + main_gap + extent > main) {
            lines.push(FlexLine(line));
            line = { i, i };
        }
        line.occupied += extent + (line.first != i ? main_gap : 0);
        ++line.end;
    }
    lines.push(rstd::move(line));
    if (!row && !height) {
        main = 0;
        for (const auto &current : lines)
            main = max(main, current.occupied);
        main = limits.clamp(main);
    }
    auto total = cross_gap * Scalar((lines.len() - usize(1)).to_primitive());
    for (auto &current : lines) {
        distribute(items, current, main, main_gap);
        for (auto i = current.first; i < current.end; ++i) {
            auto &item = items[i];
            if (row) {
                if (!probe)
                    before_item(i);
                item.begin = measurement.mark();
                auto &placement = item.placement;
                placement.outer_width = Some(item.target + item.extras);
                placement.containing_height = height;
                placement.external_margins = true;
                if (!flex.wrap && item.align == FlexAlign::Stretch && style(item.id).height.unit == LengthUnit::Auto)
                    placement.outer_height = height;
                auto measured = measurement.block(item.id, {}, width, link, depth + 1, 1, placement, &item.flow);
                if (!measured)
                    return Err(measured.unwrap_err());
                item.cross = *measured;
                item.end = measurement.mark();
            }
            current.cross = max(current.cross, item.cross);
        }
        total += current.cross;
    }
    if (probe) {
        image_sizes_ = rstd::move(measurement.image_sizes_);
        result_.text_layouts_ += measurement.result_.text_layouts_;
        result_.paragraph_cache_hits_ += measurement.result_.paragraph_cache_hits_;
    }
    const auto cross_size = row ? height.unwrap_or(limits.clamp(total)) : width;
    const auto extra = flex.align_content == FlexAlign::Stretch ? max(0., cross_size - total) / Scalar(lines.len().to_primitive()) : 0;
    const auto distribution = flex.wrap ? spacing(flex.align_content, cross_size - total, lines.len()) : Spacing {};
    auto cross = distribution.offset;
    for (const auto &current : lines) {
        const auto used_cross = flex.wrap ? current.cross + extra : cross_size;
        const auto free = main - current.occupied;
        unsigned auto_margins {};
        if (free > 0)
            for (auto i = current.first; i < current.end; ++i) {
                const auto &margin = style(items[i].id).margin;
                auto_margins += (row ? margin.left : margin.top).unit == LengthUnit::Auto;
                auto_margins += (row ? margin.right : margin.bottom).unit == LengthUnit::Auto;
            }
        const auto share = auto_margins ? free / auto_margins : 0;
        const auto gaps = spacing(flex.justify, auto_margins ? 0 : free, current.end - current.first);
        auto offset = gaps.offset;
        for (auto i = current.first; i < current.end; ++i) {
            auto &item = items[i];
            const auto &format = style(item.id);
            const auto &m = format.margin;
            const bool before = (row ? m.left : m.top).unit == LengthUnit::Auto;
            const bool after = (row ? m.right : m.bottom).unit == LengthUnit::Auto;
            if (reverse_main ? after : before)
                offset += share;

            const auto remaining = used_cross - item.cross;
            const bool low = (row ? m.top : m.left).unit == LengthUnit::Auto;
            const bool high = (row ? m.bottom : m.right).unit == LengthUnit::Auto;
            const bool stretch = item.align == FlexAlign::Stretch && (row ? format.height : format.width).unit == LengthUnit::Auto;
            auto align = spacing(item.align, remaining, usize(1)).offset;
            if (reverse_cross && !stretch)
                align = remaining - align;
            if (low || high)
                align = low ? max(0., remaining) / (high ? 2 : 1) : 0;
            const auto cross_pos = (reverse_cross ? cross_size - cross - used_cross : cross) + align;
            const auto main_pos = reverse_main ? main - offset - item.target - item.extras : offset;
            if (probe) {
                before_item(i);
                auto placement = item.placement;
                if (!row && (height || item.definite || item.target != item.basis))
                    placement.outer_height = Some(item.target + item.extras);
                if (stretch)
                    (row ? placement.outer_height : placement.outer_width) = Some(Scalar(used_cross));
                item.begin = mark();
                auto laid_out = block(item.id, {}, width, link, depth + 1, 1, placement, &item.flow);
                if (!laid_out)
                    return Err(laid_out.unwrap_err());
                item.end = mark();
            }
            auto &box = result_.boxes_[item.begin.boxes];
            const auto previous = box.bounds;
            if (row && stretch && !probe)
                box.bounds.height += remaining;
            else if (!row && !probe) {
                box.bounds.height = item.target + item.extras - resolve_edges(format.margin, width, format.font_size).vertical();
                if (stretch)
                    box.bounds.width += remaining;
            }
            box.content_size.width += box.bounds.width - previous.width;
            box.content_size.height += box.bounds.height - previous.height;
            const auto border = border_edges(format, width), padding = padding_edges(format, width);
            update_decoration(item.begin.draws, box.bounds, border, padding, format, box.shared_borders);
            finish_block(item.begin, item.end, item.flow, border, padding);
            translate(item.begin, item.end, { origin.x + (row ? main_pos : cross_pos), origin.y + (row ? cross_pos : main_pos) });
            offset += item.target + item.extras + main_gap + gaps.extra;
            if (reverse_main ? before : after)
                offset += share;
        }
        cross += used_cross + cross_gap + distribution.extra;
    }
    return place_absolute(row ? cross_size : main);
}
} // namespace veccss
