module veccss;
import rstd;
import :layout;
import :layout.geometry;
import :layout.document;

using namespace rstd::prelude;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss::layout_detail {
void MarginStrut::append(Scalar value) {
    positive = max(positive, value);
    negative = min(negative, value);
}

void MarginStrut::append(MarginStrut other) {
    positive = max(positive, other.positive);
    negative = min(negative, other.negative);
}

auto MarginAnchor::position(MarginStrut before) const -> Scalar {
    before.append(pending);
    return max(base + before.sum(), clearance);
}

void FloatContext::update_bottom(Exclusion &item) {
    auto &bottom = item.left ? left : right;
    bottom = max(bottom, item.bottom);
    item.prefix_bottom = max(left, right);
}

void FloatContext::translate(Mark start, Scalar dy, usize end) {
    left = start.left;
    right = start.right;
    for (auto i = start.count; i < exclusions.len(); ++i) {
        auto &item = exclusions[i];
        if (i < end) {
            item.top += dy;
            item.bottom += dy;
        }
        update_bottom(item);
    }
}

auto FloatContext::row(Scalar x, Scalar y, Scalar width) const -> Row {
    Row result;
    for (auto i = exclusions.len(); i > usize(0);) {
        const auto &item = exclusions[--i];
        if (item.prefix_bottom <= y)
            break;
        if (!item.occupies || item.bottom <= y)
            continue;
        const auto extent = item.left ? item.edge - x : x + width - item.edge;
        if (extent <= 0)
            continue;
        if (item.top > y) {
            result.upcoming = min(result.upcoming, item.top);
            continue;
        }
        auto &side = item.left ? result.left : result.right;
        side = max(side, extent);
        result.bottom = result.bottom <= y ? item.bottom : min(result.bottom, item.bottom);
    }
    return result;
}

auto FloatContext::line_bands(Point origin, Scalar width) const -> Vec<TextLineBand> {
    Vec<TextLineBand> bands;
    for (auto y = origin.y; y < max(left, right);) {
        const auto band = row(origin.x, y, width);
        const auto bottom = band.bottom > y ? min(band.bottom, band.upcoming) : band.upcoming;
        if (bottom <= y || (band.bottom <= y && bottom == max_extent))
            break;
        auto previous = bands.last_mut();
        if (previous && (*previous)->left == band.left && (*previous)->right == band.right)
            (*previous)->bottom = bottom - origin.y;
        else
            bands.push({ bottom - origin.y, band.left, band.right });
        y = bottom;
    }
    return bands;
}

auto FloatContext::place(bool to_left, Point origin, Scalar width, Scalar extent, Scalar height) -> Point {
    auto y = origin.y;
    if (!exclusions.is_empty())
        y = max(y, exclusions[exclusions.len() - usize(1)].top);
    auto band = row(origin.x, y, width);
    while (band.bottom > y && band.left + band.right + extent > width + 1e-7) {
        y = band.bottom;
        band = row(origin.x, y, width);
    }
    const auto x = origin.x + (to_left ? band.left : width - band.right - extent);
    Exclusion item { to_left, extent > 0 && height > 0, to_left ? x + extent : x, y, y + height, 0 };
    update_bottom(item);
    exclusions.push(rstd::move(item));
    return { x, y };
}

auto FloatContext::clearance(ClearSide side, Direction direction) const -> Scalar {
    const auto clear = cleared_sides(side, direction);
    return max(clear.left ? left : -max_extent, clear.right ? right : -max_extent);
}
} // namespace veccss::layout_detail

namespace veccss {
using namespace layout_detail;

namespace {
struct InflowMargins {
    BlockMargins *parent;
    MarginStrut pending;
    bool at_start, cleared {};

    explicit InflowMargins(BlockMargins *margins) : parent(margins), at_start(parent && parent->open_start) {}

    void line() {
        at_start = cleared = false;
        pending = {};
    }

    auto anchor(Scalar y, Scalar clearance) const -> MarginAnchor {
        if (at_start && clearance <= y) {
            auto start = parent->anchor;
            start.pending.append(parent->before);
            start.joins_start = true;
            return start;
        }
        return { y - pending.sum(), clearance, pending };
    }

    auto place(Scalar &y, const BlockMargins &child, Scalar height) -> Scalar {
        const auto top = child.anchor.joins_start ? y : child.anchor.position(child.before);
        if (child.anchor.joins_start) {
            parent->before.append(child.before);
            if (child.through) {
                parent->before.append(child.after);
                return top;
            }
        }
        if (child.through) {
            auto combined = pending;
            combined.append(child.before);
            const bool separated = at_start || y - pending.sum() + combined.sum() < child.anchor.clearance;
            // Clearance separates preceding margins, but the cleared box still
            // shares its margins with any adjoining siblings that follow it.
            cleared |= separated;
            pending = separated ? child.before : combined;
            y = top - pending.sum();
            pending.append(child.after);
        } else {
            cleared = false;
            y = top + height;
            pending = child.after;
        }
        at_start = false;
        y += pending.sum();
        return top;
    }

    auto finish(Scalar y) -> Scalar {
        if (!parent)
            return y;
        parent->through &= at_start;
        if (!parent->open_end || cleared)
            return y;
        parent->after.append(pending);
        return y - pending.sum();
    }
};
} // namespace

auto DocumentLayout::flow_items(NodeId id, Link link, Index depth, Scalar width, Option<Scalar> height, Option<slice<NodeId>> contents)
    -> Result<Vec<FlowItem>, Error> {
    Vec<FlowItem> items;
    for (Vec<NodeId> flat; auto child : contents ? *contents : box_children(id, flat)) {
        auto added = append_flow_item(items, { child, link, depth + 1, {} }, width, height);
        if (!added)
            return Err(added.unwrap_err());
    }
    return Ok(rstd::move(items));
}

auto DocumentLayout::append_flow_item(Vec<FlowItem> &items, FlowItem item, Scalar width, Option<Scalar> height) -> Result<bool, Error> {
    if (item.depth > max_depth)
        return Err(Error::Limit);
    const auto &node = document_.node(item.id);
    const auto &format = style(item.id);
    if (!participates(node) || format.display == Display::None || node.top_layer != TopLayerKind::None ||
        format.display == Display::TableColumn || format.display == Display::TableColumnGroup)
        return Ok(false);
    if (out_of_flow(format.position) || (!node.is_text() && format.display != Display::Inline)) {
        items.push(rstd::move(item));
        return Ok(!out_of_flow(format.position) && !format.atomic_inline());
    }
    if (node.kind == NodeKind::Element && node.role == ContentRole::Normal && !node.is_replaced()) {
        const auto start = items.len();
        const auto link = link_for(item.id, item.link);
        const auto relative = relative_offset(format, width, height);
        const Point shift { item.shift.x + relative.x, item.shift.y + relative.y };
        bool split {};
        for (Vec<NodeId> flat; auto child : box_children(item.id, flat)) {
            auto nested = append_flow_item(items, { child, link, item.depth + 1, shift }, width, height);
            if (!nested)
                return Err(nested.unwrap_err());
            split |= *nested;
        }
        // Preserve an uninterrupted inline subtree as a single paragraph input.
        if (split)
            return Ok(true);
        items.truncate(start);
    }
    items.push(rstd::move(item));
    return Ok(false);
}

auto DocumentLayout::flow(NodeId id, Point origin, Scalar width, Link link, Index depth, Option<Scalar> height,
                          FloatContext *inherited, Option<slice<NodeId>> contents,
                          Option<Scalar> *last_baseline, BlockMargins *margins) -> Result<Scalar, Error> {
    const auto &parent = document_.node(id);
    const auto &format = style(id);
    const auto first_context = contexts_.len();
    const auto flow_start = mark();
    Option<FragmentMark> paint_start;
    bool overlap = false;
    FloatContext local;
    auto &floats = inherited ? *inherited : local;
    const auto float_start = floats.mark();
    Paragraph text;
    auto y = origin.y;
    auto list_number = parent.list_start;
    InflowMargins inflow(margins);
    if (!contents && parent.is_details() && document_.main_summary(id) == no_node) {
        const bool open = document_.unqualified_attribute(id, "open"_str).is_some();
        Paragraph label;
        label.add(open ? "▾ Details"_str : "▸ Details"_str, text_style(format), {});
        auto extent = paragraph(label, format, origin, width, id, last_baseline);
        if (!extent)
            return Err(extent.unwrap_err());
        if (containing_box_ && result_.boxes_[*containing_box_].id == id)
            result_.boxes_[*containing_box_].summary_height = *extent;
        y += *extent;
        inflow.line();
    }
    auto generated_float = [&](const Option<Box<GeneratedFloat>> &item) {
        if (contents || !item)
            return;
        const auto &box = **item;
        const auto margin = resolve_edges(box.margin, width, format.font_size);
        const auto padding = padding_edges(box.padding, width, format.font_size);
        const auto extent = content_size(box.width, width, format.font_size, padding.horizontal(), box.border_box) +
                            padding.horizontal() + margin.horizontal();
        const auto size = content_size(box.height, height.unwrap_or(0.), format.font_size, padding.vertical(), box.border_box) +
                          padding.vertical() + margin.vertical();
        floats.place(box.side == FloatSide::Left, { origin.x, y }, width, extent, size);
    };
    auto flush = [&]() -> Result<empty, Error> {
        const bool empty_line = text.text.is_empty();
        if (empty_line && text.inlines.is_empty())
            return Ok(empty {});
        const auto bands = floats.line_bands({ origin.x, y }, width);
        Option<Scalar> baseline;
        auto laid_out = paragraph(text, format, { origin.x, y }, width, contents ? no_node : id, &baseline, bands.as_slice());
        if (laid_out.is_err())
            return Err(laid_out.unwrap_err());
        if (last_baseline && baseline)
            *last_baseline = Some(y - origin.y + *baseline);
        y += laid_out.unwrap();
        text = Paragraph {};
        if (!empty_line)
            inflow.line();
        return Ok(empty {});
    };
    auto generated = [&](const Option<Box<GeneratedText>> &item) -> Result<empty, Error> {
        if (contents || !item)
            return Ok(empty {});
        if (!(*item)->is_flow_block()) {
            text.generated(item, link, width, height);
            return Ok(empty {});
        }
        auto flushed = flush();
        if (!flushed)
            return Err(flushed.unwrap_err());
        const auto &box = (*item)->style;
        const auto margin = resolve_edges(box.margin, width, box.font_size);
        const auto outer = box.width.unit == LengthUnit::Auto && !box.is_table() ? Some(Scalar(width)) : None<Scalar>();
        const auto size = generated_size(box, width, height, outer);
        const auto w = max(0., size.width - margin.horizontal());
        const auto h = max(0., size.height - margin.vertical());
        if (!valid_extent(w) || !valid_extent(h))
            return Err(Error::Limit);
        BlockMargins edges;
        edges.before.append(margin.top);
        edges.after.append(margin.bottom);
        edges.anchor = inflow.anchor(y, floats.clearance(box.clear, box.direction));
        edges.through = !h && box.display == Display::Block;
        const auto top = inflow.place(y, edges, h);
        const auto shift = relative_offset(box, width, height);
        auto left = origin.x + margin.left + shift.x;
        if (box.margin.left.unit == LengthUnit::Auto)
            left += max(0., width - size.width) / (box.margin.right.unit == LengthUnit::Auto ? 2 : 1);
        paint_generated(box, { left, top + shift.y, w, h }, width);
        return Ok(empty {});
    };
    generated_float(format.before_float);
    auto before = generated(format.before);
    if (!before)
        return Err(before.unwrap_err());
    auto items = flow_items(id, link, depth, width, height, contents);
    if (!items)
        return Err(items.unwrap_err());
    for (const auto &item : *items) {
        const auto child = item.id;
        const auto &child_style = style(child);
        if (out_of_flow(child_style.position)) {
            if (text.line_start && !text.text.is_empty())
                text.position({ child, item.shift, item.link, item.depth });
            else
                defer_positioned({ child, { origin.x + item.shift.x, y + item.shift.y }, item.link, item.depth });
            continue;
        }
        if (child_style.display == Display::Inline || child_style.atomic_inline() || document_.node(child).is_text()) {
            auto appended = inline_content(text, child, width, item.link, item.depth, height);
            if (appended.is_err())
                return Err(appended.unwrap_err());
            continue;
        }
        auto flushed = flush();
        if (flushed.is_err())
            return Err(flushed.unwrap_err());
        const auto margin = resolve_edges(child_style.margin, width, child_style.font_size);
        const auto clearance = floats.clearance(child_style.clear, child_style.direction);
        if (child_style.floating != FloatSide::None) {
            const auto first = mark();
            Placement placement { .containing_height = height };
            if (child_style.width.unit == LengthUnit::Auto && !document_.node(child).is_replaced()) {
                auto preferred = fit_content_width(child, width, item.depth, height, width);
                if (!preferred)
                    return Err(preferred.unwrap_err());
                placement.outer_width = Some(preferred.unwrap());
            }
            auto placed = block(child, origin, width, item.link, item.depth, list_number, placement);
            if (!placed)
                return Err(placed.unwrap_err());
            if (!paint_start)
                paint_start = Some(FragmentMark(first));
            const auto extent = result_.boxes_[first.boxes].bounds.width + margin.horizontal();
            const auto position = floats.place(child_style.floating == FloatSide::Left, { origin.x, max(y, clearance) }, width, extent, *placed);
            translate(first, mark(), { position.x - origin.x + item.shift.x, position.y - origin.y + item.shift.y });
            continue;
        }
        BlockMargins child_margins;
        child_margins.before.append(margin.top);
        child_margins.after.append(margin.bottom);
        child_margins.anchor = inflow.anchor(y, clearance);
        const auto &anchor = child_margins.anchor;
        const auto estimate = anchor.joins_start && float_start.count == usize() ? y : anchor.position(child_margins.before);
        // Test inherited float exclusions at the collapsed border edge. Earlier
        // floats in this block move with that edge, unlike external floats.
        const auto first_float = floats.mark();
        auto resolve_start = [&](Scalar top, FragmentMark end) {
            if (!anchor.joins_start || float_start.count == usize() || top == y)
                return;
            const auto delta = top - y;
            translate(flow_start, end, { 0, delta });
            floats.translate(float_start, delta, first_float.count);
            margins->shift += delta;
            origin.y += delta;
            y = top;
        };
        resolve_start(estimate, mark());
        const auto list_item = child_style.display == Display::ListItem;
        if (list_item && document_.node(child).list_value)
            list_number = *document_.node(child).list_value;
        const auto start = mark();
        auto laid_out = block(child, { origin.x, estimate - margin.top }, width, item.link, item.depth, list_number, { .containing_height = height, .floats = &floats, .margins = &child_margins, .reverse_x = format.writing_direction().reversed(true) });
        if (laid_out.is_err())
            return Err(laid_out.unwrap_err());
        resolve_start(anchor.position(child_margins.before), start);
        const auto top = inflow.place(y, child_margins, *laid_out - margin.vertical());
        const auto dy = top - estimate - child_margins.shift;
        if (dy)
            floats.translate(first_float, dy, floats.exclusions.len());
        if (item.shift.x || item.shift.y || dy)
            translate(start, mark(), { item.shift.x, item.shift.y + dy });
        const auto &box = result_.boxes_[start.boxes];
        overlap |= margin.top < 0 || margin.bottom < 0 || child_margins.overlap;
        if (!paint_start && box.hit_part == Layout::Box::HitPart::Frame)
            paint_start = Some(FragmentMark(start));
        if (last_baseline && box.last_baseline) {
            const auto relative = relative_offset(child_style, width, height);
            *last_baseline = Some(box.bounds.y - item.shift.y - relative.y - origin.y + *box.last_baseline);
        }
        if (list_item && list_number < 2147483647)
            ++list_number;
    }
    auto after = generated(format.after);
    if (!after)
        return Err(after.unwrap_err());
    auto flushed = flush();
    if (flushed.is_err())
        return Err(flushed.unwrap_err());
    if (overlap) {
        if (margins && format.position == BoxPosition::Static && !format.has_transform() && !format.has_filter_effect() && format.opacity == 1)
            margins->overlap = true;
        else
            paint_start = Some(FragmentMark(flow_start));
    }
    if (paint_start) {
        order_foreground(paint_start->draws, first_context);
        const auto group = result_.boxes_[paint_start->boxes].id;
        for (auto i = paint_start->boxes; i < result_.boxes_.len(); ++i)
            if (result_.boxes_[i].hit_group == no_node)
                result_.boxes_[i].hit_group = group;
    }
    generated_float(format.after_float);
    y = inflow.finish(y);
    if (format.clears_floats_after || !inherited)
        y = max(y, max(floats.left, floats.right));
    const auto extent = max(0.0, y - origin.y);
    if (height && format.writing_direction().reversed(false)) {
        auto end = y;
        for (auto i = float_start.count; i < floats.exclusions.len(); ++i)
            end = max(end, floats.exclusions[i].bottom);
        const auto shift = *height - max(0., end - origin.y);
        if (shift) {
            translate(flow_start, mark(), { 0, shift });
            floats.translate(float_start, shift, floats.exclusions.len());
        }
    }
    return Ok(Scalar(extent));
}
} // namespace veccss
