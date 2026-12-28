module veccss;
import rstd;
import :layout;
import :layout.geometry;

using namespace rstd::prelude;
using rstd::cmp::max;
using rstd::cmp::min;

namespace veccss {
using namespace layout_detail;

auto BoxTransform::inverse() const -> BoxTransform {
    const auto det = linear.determinant();
    if (!invertible())
        return { {}, { 0, 0, 0, 0 } };
    const LinearTransform inverse { linear.d / det, -linear.b / det, -linear.c / det, linear.a / det };
    return { inverse.map({ -offset.x, -offset.y }), inverse };
}

auto BoxTransform::map_rect(Rect rect) const -> Rect {
    const auto origin = map({ rect.x, rect.y });
    const auto x = linear.map({ rect.width, 0 });
    const auto y = linear.map({ 0, rect.height });
    const auto left = min(0., x.x) + min(0., y.x);
    const auto top = min(0., x.y) + min(0., y.y);
    return { origin.x + left, origin.y + top, max(0., x.x) + max(0., y.x) - left, max(0., x.y) + max(0., y.y) - top };
}

void Layout::ScrollPosition::apply(auto &position, Option<Rect> &rect, Point scroll) const {
    position.x = origin.x + scroll.x;
    position.y = origin.y + scroll.y;
    if (rect) {
        rect->x = clip.x + scroll.x;
        rect->y = clip.y + scroll.y;
    }
}

auto CornerRadii::normalized(Rect bounds) const -> CornerRadii {
    const auto horizontal = max(top_left.x + top_right.x, bottom_left.x + bottom_right.x);
    const auto vertical = max(top_left.y + bottom_left.y, top_right.y + bottom_right.y);
    Scalar factor = 1;
    if (horizontal > bounds.width && horizontal > 0)
        factor = max(0., bounds.width) / horizontal;
    if (vertical > bounds.height && vertical > 0)
        factor = min(factor, max(0., bounds.height) / vertical);
    return scaled(factor);
}

auto CornerRadii::spread(Size size, Scalar left, Scalar top, Scalar right, Scalar bottom) const -> CornerRadii {
    const auto axis = [](Scalar radius, Scalar amount, Scalar coverage) {
        auto value = radius + amount;
        if (amount > radius && coverage < 1) {
            const auto fraction = 1 - radius / amount;
            value -= amount * fraction * fraction * fraction * (1 - coverage * coverage * coverage);
        }
        return max(0., value);
    };
    const auto extend = [&](CornerRadius r, Scalar x, Scalar y) {
        const auto coverage = size.width > 0 && size.height > 0 ? 2 * min(r.x / size.width, r.y / size.height) : 0.;
        return CornerRadius { axis(r.x, x, coverage), axis(r.y, y, coverage) };
    };
    return { extend(top_left, left, top), extend(top_right, right, top), extend(bottom_right, right, bottom), extend(bottom_left, left, bottom) };
}

auto CornerRadii::inner(Rect box, Rect inside) const -> CornerRadii {
    const auto left = box.x - inside.x, top = box.y - inside.y;
    return spread({ box.width, box.height }, left, top, inside.width - box.width - left, inside.height - box.height - top).normalized(inside);
}

auto RoundedClip::contains(Point point) const -> bool {
    if (!mapping.invertible())
        return false;
    if (!mapping.identity())
        point = mapping.unmap(point);
    if (!bounds.contains(point))
        return false;
    if (!radius)
        return true;
    const auto x = point.x - bounds.x, y = point.y - bounds.y;
    const auto inside = [](Scalar dx, Scalar dy, CornerRadius r) {
        if (dx >= r.x || dy >= r.y)
            return true;
        const auto u = 1 - dx / r.x, v = 1 - dy / r.y;
        return u * u + v * v <= 1;
    };
    return inside(x, y, radius.top_left) && inside(bounds.width - x, y, radius.top_right) &&
           inside(bounds.width - x, bounds.height - y, radius.bottom_right) &&
           inside(x, bounds.height - y, radius.bottom_left);
}

auto Layout::StickyPosition::Axis::offset(Scalar scroll, Scalar inherited) const -> Scalar {
    Scalar local {};
    if (has_start)
        local = max(local, min(maximum, scroll + start - inherited));
    if (has_end)
        local = min(local, max(minimum, scroll + end - inherited));
    return inherited + local;
}

auto clamp_scroll_offset(Point offset, Size content, Size port) -> Point {
    return { max(0., min(offset.x, content.width - port.width)),
             max(0., min(offset.y, content.height - port.height)) };
}

auto clamp_scroll_offset(Point offset, Size content, Size port, const ComputedStyle &style) -> Point {
    auto clamp = [&](Scalar value, Scalar range, Overflow overflow, bool horizontal) -> Scalar {
        if (!scrollable(overflow) || range <= 0)
            return 0;
        return style.overflow_reversed(horizontal) ? min(0., max(value, -range)) : max(0., min(value, range));
    };
    return { clamp(offset.x, content.width - port.width, style.overflow_x, true),
             clamp(offset.y, content.height - port.height, style.overflow_y, false) };
}

auto Layout::scroll_into_view(const Document &document, slice<ComputedStyle> styles, NodeId target,
                              Size viewport, ScrollIntoView options) const -> Vec<ScrollOffset> {
    Vec<ScrollOffset> changes;
    auto rect = bounds(target);
    if (!rect || styles.len() != document.nodes().len() || !document.contains(target))
        return changes;
    const auto &style = styles[usize(target)];
    const auto &margin = style.scroll_edges().margin;
    auto adjust = [&](NodeId id, const ComputedStyle &container, BoxTransform transform, Point offset, Size content, Size port) {
        const auto local = transform.unmap_rect(*rect);
        const auto &padding = container.scroll_edges().padding;
        auto align = [&](ScrollAlign mode, Scalar origin, Scalar size, Scalar length, const Length &before, const Length &after, const Length &leading, const Length &trailing, bool reverse) {
            const auto first = max(0., before.used(length, container.font_size));
            const auto last = length - max(0., after.used(length, container.font_size));
            const auto start = origin - first - leading.used(0, style.font_size);
            const auto end = origin + size - last + trailing.used(0, style.font_size);
            if (mode == ScrollAlign::CenterIfNeeded) {
                // A partially visible target needs only its nearest edge revealed.
                mode = origin < last && origin + size > first ? ScrollAlign::Nearest : ScrollAlign::Center;
            }
            if (mode == ScrollAlign::Nearest)
                return start > 0 && end > 0 ? min(start, end) : start < 0 && end < 0 ? max(start, end)
                                                                                     : 0.;
            if (mode == ScrollAlign::Center)
                return (start + end) / 2;
            return (mode == ScrollAlign::Start) != reverse ? start : end;
        };
        const auto axes = container.writing_direction();
        const auto dx = align(axes.vertical() ? options.block : options.inline_axis, local.x, local.width, port.width, padding.left, padding.right, margin.left, margin.right, axes.reversed(true));
        const auto dy = align(axes.vertical() ? options.inline_axis : options.block, local.y, local.height, port.height, padding.top, padding.bottom, margin.top, margin.bottom, axes.reversed(false));
        const Point proposed { offset.x + dx, offset.y + dy };
        const auto next = id == document.root() ? clamp_scroll_offset(proposed, content, port)
                                                : clamp_scroll_offset(proposed, content, port, container);
        if (next.x != offset.x || next.y != offset.y) {
            changes.push({ document.handle(id), next.y, next.x });
            // Use the actual inner scroll distance when aligning the same target in the next port.
            const auto delta = transform.linear.map({ next.x - offset.x, next.y - offset.y });
            rect->x -= delta.x;
            rect->y -= delta.y;
        }
    };
    auto position = style.position;
    for (auto id = target; id != no_node && id != document.root();) {
        const auto parent = document.layout_parent(id);
        if (parent == document.root()) {
            if (position != BoxPosition::Fixed)
                adjust(parent, styles[usize(id)], { root_scroll_ }, root_scroll_, { scroll_width(), scroll_height() }, viewport);
            break;
        }
        if (parent == no_node)
            break;
        id = parent;
        const auto &ancestor = styles[usize(id)];
        if (!ancestor.establishes_containing_block(position))
            continue;
        position = ancestor.position;
        if (document.layout_parent(id) == document.root() || !is_scroll_container(id, ancestor))
            continue;
        const auto box = geometry(id);
        if (!box || !box->padding_transform().invertible())
            continue;
        adjust(id, ancestor, box->padding_transform(), { box->scroll_left, box->scroll_top }, { box->scroll_width, box->scroll_height }, box->padding_size);
        if (options.nearest_container)
            break;
    }
    return changes;
}

auto Layout::set_root_scroll(Point offset) -> bool {
    if (!f64(offset.x).is_finite() || !f64(offset.y).is_finite())
        return false;
    if (offset.x == root_scroll_.x && offset.y == root_scroll_.y && (sticky_positions_.is_empty() || layout_on_scroll_))
        return true;
    if (layout_on_scroll_)
        return false;
    root_scroll_ = offset;
    for (auto &sticky : sticky_positions_) {
        const auto inherited = sticky.parent == no_node ? Point {} : sticky_positions_[usize(sticky.parent)].translation;
        sticky.translation = sticky.offset(offset, inherited);
    }
    auto translation = [&](const ScrollPosition &position) {
        return position.sticky == no_node ? offset : sticky_positions_[usize(position.sticky)].translation;
    };
    for (const auto &position : scrolling_boxes_) {
        auto &box = boxes_[position.index];
        position.apply(box.transform.offset, box.clip, translation(position));
        if (box.overflow_clip != no_node)
            rounded_clips_[usize(box.overflow_clip)].shape.mapping = box.geometry().padding_transform();
    }
    auto move = [&](auto &item, const ScrollPosition &position) {
        const auto previous = item.bounds;
        position.apply(item.bounds, item.clip, translation(position));
        if (item.transformed)
            (*item.transformed)->translate({ item.bounds.x - previous.x, item.bounds.y - previous.y });
    };
    for (const auto &position : scrolling_draws_) {
        auto &draw = draws_[position.index];
        move(draw, position);
    }
    for (const auto &position : scrolling_links_) {
        auto &link = links_[position.index];
        move(link, position);
    }
    return true;
}

auto Layout::inside_clips(Index clip, Point point) const -> bool {
    while (clip != no_node) {
        const auto &node = rounded_clips_[usize(clip)];
        if (!node.shape.contains(point))
            return false;
        clip = node.parent;
    }
    return true;
}

auto Layout::link_at(Point point) const -> Option<ref<str>> {
    for (auto i = links_.len(); i > modal_links_;) {
        const auto &link = links_[--i];
        if (link.pointer_events && link.bounds.contains(point) && (!link.clip || link.clip->contains(point)) &&
            (!link.transformed || ((*link.transformed)->mapping.invertible() && (*link.transformed)->local.contains((*link.transformed)->mapping.unmap(point)))) &&
            inside_clips(link.rounded_clip, point))
            return Some(link.target.as_str());
    }
    return None();
}

void Layout::index_bounds(usize first) {
    for (auto i = first; i < boxes_.len(); ++i) {
        const auto &box = boxes_[i];
        if (usize(box.id) >= bounds_.len())
            continue;
        auto &result = bounds_[usize(box.id)];
        if (!result) {
            result = Some(NodeBounds { box.bounds, i });
            continue;
        }
        auto &bounds = result->layout;
        const auto right = max(bounds.x + bounds.width, box.bounds.x + box.bounds.width);
        const auto bottom = max(bounds.y + bounds.height, box.bounds.y + box.bounds.height);
        bounds.x = min(bounds.x, box.bounds.x);
        bounds.y = min(bounds.y, box.bounds.y);
        bounds.width = right - bounds.x;
        bounds.height = bottom - bounds.y;
    }
}

auto Layout::bounds(NodeId id) const -> Option<Rect> {
    if (usize(id) >= bounds_.len() || !bounds_[usize(id)])
        return None();
    const auto &node = *bounds_[usize(id)];
    return Some(boxes_[node.first].transform.map_rect(node.layout));
}

auto Layout::fragments(NodeId id) const -> Vec<Rect> {
    Vec<Rect> rects;
    for (const auto &box : boxes_)
        if (box.id == id)
            rects.push(box.visual_bounds());
    return rects;
}

auto Layout::padding_origin(NodeId id) const -> Option<Point> {
    if (auto box = geometry(id))
        return Some(Point { box->padding_box.x, box->padding_box.y });
    return None();
}

auto Layout::Box::geometry() const -> BoxGeometry {
    const auto padding = inset(bounds, { border.y, trailing.x, trailing.y, border.x });
    return { transform.map_rect(padding), { bounds.x, bounds.y }, max(padding.height, scroll_height), scroll_top, content_size, content_offset, { bounds.width, bounds.height }, { padding.width, padding.height }, border, transform.compose({ { padding.x, padding.y } }), max(padding.width, scroll_width), scroll_left };
}

auto Layout::overflow_clip_bounds(NodeId id) const -> Option<Rect> {
    if (usize(id) >= bounds_.len() || !bounds_[usize(id)])
        return None();
    const auto index = boxes_[bounds_[usize(id)]->first].overflow_clip;
    if (index == no_node)
        return None();
    const auto &shape = rounded_clips_[usize(index)].shape;
    return Some(shape.mapping.map_rect(shape.bounds));
}

auto Layout::geometry(NodeId id) const -> Option<BoxGeometry> {
    if (usize(id) >= bounds_.len() || !bounds_[usize(id)])
        return None();
    const auto &node = *bounds_[usize(id)];
    const auto &box = boxes_[node.first];
    auto result = box.geometry();
    if (box.viewport_fixed) {
        result.layout_origin.x += root_scroll_.x;
        result.layout_origin.y += root_scroll_.y;
    } else if (box.sticky != no_node) {
        const auto shift = sticky_positions_[usize(box.sticky)].translation;
        result.layout_origin.x += shift.x;
        result.layout_origin.y += shift.y;
    }
    result.border_size = { node.layout.width, node.layout.height };
    return Some(result);
}

auto Layout::collect_hits(Point point, Vec<NodeId> *all) const -> Option<NodeId> {
    auto end = boxes_.len();
    while (end > modal_boxes_) {
        auto first = end - usize(1);
        const auto group = boxes_[first].hit_group;
        if (group != no_node)
            while (first > modal_boxes_ && boxes_[first - usize(1)].hit_group == group)
                --first;
        // A block iframe's content can cover later backgrounds while its padding stays behind them.
        for (int pass = group == no_node ? 0 : 1; pass >= 0; --pass) {
            for (auto i = end; i > first;) {
                const auto &box = boxes_[--i];
                if (!box.pointer_events || !RoundedClip { box.bounds, box.radius, box.transform }.contains(point) ||
                    (box.clip && !box.clip->contains(point)) || !inside_clips(box.rounded_clip, point))
                    continue;
                if (group != no_node) {
                    const auto in_frame = [&] {
                        const auto geometry = box.geometry();
                        return Rect { 0, 0, geometry.content_size.width, geometry.content_size.height }
                            .contains(geometry.content_transform().unmap(point));
                    };
                    const bool foreground = box.hit_part == Box::HitPart::Foreground ||
                                            (box.hit_part == Box::HitPart::Frame && in_frame());
                    if (foreground != (pass == 1))
                        continue;
                }
                if (!all)
                    return Some(NodeId(box.id));
                all->push(NodeId(box.id));
            }
        }
        end = first;
    }
    if (modal_ != no_node && (!all || all->is_empty())) {
        if (!all)
            return Some(NodeId(modal_));
        all->push(NodeId(modal_));
    }
    return None();
}

auto Layout::hit_test(Point point) const -> Option<NodeId> {
    return collect_hits(point, nullptr);
}

auto Layout::hits_default_summary(NodeId id, Point point) const -> bool {
    const auto bounds = geometry(id);
    if (!bounds)
        return false;
    const auto &box = boxes_[bounds_[usize(id)]->first];
    return box.summary_height > 0 && bounds->content_transform().invertible() &&
           Rect { -bounds->scroll_left, -bounds->scroll_top, bounds->content_size.width, box.summary_height }
               .contains(bounds->content_transform().unmap(point));
}

auto Layout::hit_test_all(Point point) const -> Vec<NodeId> {
    Vec<NodeId> hits;
    collect_hits(point, &hits);
    return hits;
}

} // namespace veccss
