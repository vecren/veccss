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

auto DocumentLayout::mark() const -> FragmentMark {
    return { result_.draws_.len(), result_.boxes_.len(), result_.links_.len(), positioned_.len() };
}

void DocumentLayout::foreground(FragmentMark first) {
    for (auto i = first.draws; i < result_.draws_.len(); ++i)
        result_.draws_[i].foreground = true;
    for (auto i = first.boxes; i < result_.boxes_.len(); ++i)
        if (result_.boxes_[i].hit_group == no_node)
            result_.boxes_[i].hit_part = Layout::Box::HitPart::Foreground;
}

auto DocumentLayout::paint_group(NodeId id, const ComputedStyle *generated) -> Option<usize> {
    const auto &format = generated ? *generated : style(id);
    const auto parent = generated ? no_node : document_.node(id).parent;
    const bool root = !generated && (parent == document_.root() || document_.node(id).top_layer != TopLayerKind::None);
    const bool positioned = format.position != BoxPosition::Static;
    const bool indexed = !format.z_auto && (positioned || (parent != no_node &&
                                                           (style(parent).is_flex() || style(parent).is_grid())));
    const bool isolated = root || indexed || format.position == BoxPosition::Fixed || format.position == BoxPosition::Sticky ||
                          format.has_transform() || format.backdrop_blur || format.opacity < 1 || format.has_mask();
    if (!isolated && !positioned)
        return None();
    const auto index = contexts_.len();
    PaintGroup group {};
    group.masked = format.has_mask() && format.visibility == Visibility::Visible;
    if (!generated)
        group.opacity = format.opacity;
    reorder_ |= group.masked || group.opacity < 1;
    group.isolated = isolated;
    if (!root) {
        group.level = Some(indexed ? int(format.z_index) : 0);
        contexts_[current_context_].layers.push(usize(index));
        reorder_ = true;
    }
    contexts_.push(rstd::move(group));
    return Some(usize(index));
}

void DocumentLayout::defer_positioned(PositionedChild child) {
    // The containing block resolves geometry later, but the stacking parent is known now.
    if (!child.paint_group)
        child.paint_group = paint_group(child.id, child.generated);
    positioned_.push(rstd::move(child));
}

auto DocumentLayout::sticky_limits(const StickyBox &item, Rect port, Option<usize> scroller) const -> Layout::StickyPosition {
    const auto &box = result_.boxes_[contexts_[item.context].begin.boxes];
    const auto &format = style(box.id);
    const auto &parent = result_.boxes_[item.containing];
    auto area = parent.geometry().content_box();
    if (scroller && *scroller == item.containing) {
        area.x -= parent.scroll_left;
        area.y -= parent.scroll_top;
        area.width += parent.scroll_width - port.width;
        area.height += parent.scroll_height - port.height;
    }
    if (scroller)
        port = result_.boxes_[*scroller].geometry().content_box();
    const auto bounds = box.visual_bounds();
    const auto margin = resolve_edges(format.margin, parent.content_size.width, format.font_size);
    const auto &inset = format.inset;
    auto axis = [&](Scalar position, Scalar size, Scalar origin, Scalar extent, Scalar low, Scalar length, Scalar before, Scalar after, Length start, Length end, bool reverse) {
        auto a = start.used(extent, format.font_size);
        auto b = end.used(extent, format.font_size);
        if (reverse)
            a = min(a, extent - b - size);
        else
            b = min(b, extent - a - size);
        return Layout::StickyPosition::Axis { origin + a - position, origin + extent - b - size - position, min(0., low + before - position), max(0., low + length - after - size - position), start.unit != LengthUnit::Auto, end.unit != LengthUnit::Auto };
    };
    return { axis(bounds.x, bounds.width, port.x, port.width, area.x, area.width, margin.left, margin.right, inset.left, inset.right, format.direction == Direction::Rtl),
             axis(bounds.y, bounds.height, port.y, port.height, area.y, area.height, margin.top, margin.bottom, inset.top, inset.bottom, false) };
}

void DocumentLayout::stack(Scalar width, Scalar height) {
    if (!reorder_)
        return;
    for (const auto &item : sticky_boxes_) {
        contexts_[item.context].sticky = Index(result_.sticky_positions_.len().to_primitive());
        result_.sticky_positions_.push(sticky_limits(item, { 0, 0, width, height }, None()));
    }
    sticky_boxes_.clear();
    contexts_[usize()].end = mark();
    Vec<Layout::Draw> draws;
    Vec<Layout::Box> boxes;
    Vec<LinkBox> links;
    Vec<Index> link_order;
    link_order.resize(result_.links_.len(), Index {});
    draws.reserve(result_.draws_.len());
    boxes.reserve(result_.boxes_.len());
    links.reserve(result_.links_.len());
#if LITO_FEAT_INTERACTIVE_CONTROLS
    const auto caret = result_.caret_draw_;
#endif
    auto append = [&](FragmentMark begin, FragmentMark end, bool fixed, Index sticky, Scalar opacity) {
        for (auto i = begin.draws; i < end.draws; ++i) {
#if LITO_FEAT_INTERACTIVE_CONTROLS
            if (caret && *caret == i)
                result_.caret_draw_ = Some(draws.len());
#endif
            auto &draw = result_.draws_[i];
            if (draw.kind != Layout::Kind::Mask)
                draw.opacity *= opacity;
            if (fixed || sticky != no_node)
                result_.scrolling_draws_.push({ draws.len(), draw.bounds, draw.clip, sticky });
            draws.push(rstd::move(draw));
        }
        for (auto i = begin.boxes; i < end.boxes; ++i) {
            auto &box = result_.boxes_[i];
            if (fixed || sticky != no_node) {
                box.viewport_fixed = fixed;
                box.sticky = sticky;
                result_.scrolling_boxes_.push({ boxes.len(), box.transform.offset, box.clip, sticky });
            }
            boxes.push(rstd::move(box));
        }
        for (auto i = begin.links; i < end.links; ++i) {
            link_order[i] = static_cast<Index>(links.len().to_primitive());
            auto &link = result_.links_[i];
            if (fixed || sticky != no_node)
                result_.scrolling_links_.push({ links.len(), link.bounds, link.clip, sticky });
            links.push(rstd::move(link));
        }
    };
    // Deferred layout may create descendants after later siblings. Collect layers in tree order.
    auto collect_layers = [&](auto &&self, const PaintGroup &parent, Vec<usize> &layers) -> void {
        for (auto i : parent.layers) {
            layers.push(usize(i));
            if (!contexts_[i].isolated)
                self(self, contexts_[i], layers);
        }
    };
    // Keep the same fragment order for painting and reverse-order hit testing.
    auto visit = [&](auto &&self, PaintGroup &context, bool parent_fixed, Index sticky, Scalar parent_opacity) -> void {
        const bool fixed = parent_fixed || context.viewport_fixed;
        const auto opacity = parent_opacity * context.opacity;
        if (fixed)
            sticky = no_node;
        else if (context.sticky != no_node) {
            result_.sticky_positions_[usize(context.sticky)].parent = sticky;
            sticky = context.sticky;
        }
        const auto first_draw = draws.len();
        append(context.begin, context.contents, fixed, sticky, opacity);
        Vec<usize> layers;
        if (context.isolated || !context.level)
            collect_layers(collect_layers, context, layers);
        rstd::slice_::sort_by_key(layers.as_mut_slice().as_mut_ref(), [&](usize i) {
            return i32(*contexts_[i].level);
        });
        for (auto i : layers)
            if (*contexts_[i].level < 0)
                self(self, contexts_[i], fixed, sticky, opacity);
        auto cursor = context.contents;
        for (auto i : context.children) {
            auto &child = contexts_[i];
            append(cursor, child.begin, fixed, sticky, opacity);
            if (!child.level)
                self(self, child, fixed, sticky, opacity);
            cursor = child.end;
        }
        append(cursor, context.end, fixed, sticky, opacity);
        for (auto i : layers)
            if (*contexts_[i].level >= 0)
                self(self, contexts_[i], fixed, sticky, opacity);
        if (context.masked && first_draw < draws.len())
            draws[first_draw].masked_draws = draws.len() - first_draw - usize(1);
    };
    visit(visit, contexts_[usize()], false, no_node, 1);
    for (auto &link : result_.link_occurrences_)
        for (auto &i : link.boxes)
            i = link_order[usize(i)];
    result_.draws_ = rstd::move(draws);
    result_.boxes_ = rstd::move(boxes);
    result_.links_ = rstd::move(links);
}

void DocumentLayout::map_fragments(FragmentMark first, FragmentMark end, BoxTransform mapping, Mapping reason) {
    auto map_clip = [&](auto &item) {
        if (item.clip)
            *item.clip = mapping.map_rect(*item.clip);
    };
    auto map_bounds = [&](auto &item) {
        if (item.transformed) {
            auto &rect = **item.transformed;
            rect.mapping = mapping.compose(rect.mapping);
            item.bounds = rect.mapping.map_rect(rect.local);
        } else {
            if (!mapping.linear.uniform())
                item.transformed = Some(Box<TransformedRect>::make(TransformedRect { item.bounds, mapping }));
            item.bounds = mapping.map_rect(item.bounds);
        }
        map_clip(item);
    };
    for (auto i = first.draws; i < end.draws; ++i) {
        auto &draw = result_.draws_[i];
        map_bounds(draw);
        if (!draw.transformed)
            draw.scale *= mapping.linear.a;
        if (reason == Mapping::Transform && draw.kind == Layout::Kind::Background)
            draw.kind = Layout::Kind::Fill;
    }
    for (auto i = first.boxes; i < end.boxes; ++i) {
        auto &box = result_.boxes_[i];
        if (reason == Mapping::Placement) {
            // Relocating a subtree moves its transform origins by the same amount.
            box.bounds = mapping.map_rect(box.bounds);
            const auto delta = box.transform.linear.map(mapping.offset);
            box.transform.offset.x += mapping.offset.x - delta.x;
            box.transform.offset.y += mapping.offset.y - delta.y;
        } else
            box.transform = mapping.compose(box.transform);
        map_clip(box);
    }
    for (auto i = first.links; i < end.links; ++i)
        map_bounds(result_.links_[i]);
    for (auto i = first.positioned; i < end.positioned; ++i)
        positioned_[i].anchor = mapping.map(positioned_[i].anchor);
}

void DocumentLayout::translate(FragmentMark first, FragmentMark end, Point delta) {
    map_fragments(first, end, { delta }, Mapping::Placement);
}

void DocumentLayout::apply_transform(FragmentMark start, FragmentMark end, const ComputedStyle &format, Rect box) {
    if (format.has_transform()) {
        const Size size { box.width, box.height };
        auto origin = format.transform_origin(size);
        origin.x += box.x;
        origin.y += box.y;
        const auto linear = format.transform_linear();
        const auto mapped = linear.map(origin);
        auto offset = format.translation(size);
        offset.x += origin.x - mapped.x;
        offset.y += origin.y - mapped.y;
        map_fragments(start, end, { offset, linear }, Mapping::Transform);
    }
}

void DocumentLayout::apply_object_effects(FragmentMark start, FragmentMark end, const ComputedStyle &format, Rect box) {
    apply_transform(start, end, format, box);
    if (format.visibility == Visibility::Visible && format.has_mask() && start.draws < end.draws)
        result_.draws_[start.draws].masked_draws = end.draws - start.draws - usize(1);
    if (format.opacity < 1)
        for (auto i = start.draws; i < end.draws; ++i)
            if (result_.draws_[i].kind != Layout::Kind::Mask)
                result_.draws_[i].opacity *= format.opacity;
}

auto DocumentLayout::scroll_extent(FragmentMark first, FragmentMark end, Point edge) const -> Point {
    for (auto i = first.boxes; i < end.boxes; ++i) {
        const auto &box = result_.boxes_[i];
        const auto visual = box.visual_bounds();
        const auto rect = box.clip ? clipped(visual, *box.clip) : visual;
        if (rect.width > 0)
            edge.x = max(edge.x, rect.x + rect.width);
        if (rect.height > 0)
            edge.y = max(edge.y, rect.y + rect.height);
        if (!box.clip && !box.transform.linear.identity()) {
            edge.x = max(edge.x, box.bounds.x + box.bounds.width);
            edge.y = max(edge.y, box.bounds.y + box.bounds.height);
        }
    }
    for (auto i = first.draws; i < end.draws; ++i) {
        const auto &draw = result_.draws_[i];
        if (draw.kind != Layout::Kind::Text)
            continue;
        const auto rect = draw.clip ? clipped(draw.bounds, *draw.clip) : draw.bounds;
        if (rect.width > 0)
            edge.x = max(edge.x, rect.x + rect.width);
    }
    return edge;
}

auto DocumentLayout::scroll_offset(NodeId id) const -> Point {
    if (id != no_node)
        for (const auto &entry : options_.scroll_offsets)
            if (entry.node == document_.handle(id))
                return { entry.left, entry.top };
    return {};
}

void DocumentLayout::apply_overflow(NodeId id, Rect port, FragmentMark contents, FragmentMark end, Scalar extent) {
    auto &owner = result_.boxes_[contents.boxes - usize(1)];
    const auto edge = scroll_extent(contents, end, { port.x + port.width, port.y + max(port.height, extent) });
    owner.scroll_width = edge.x - port.x;
    owner.scroll_height = edge.y - port.y;
    const auto offset = scroll_offset(id);
    owner.scroll_left = max(0., min(offset.x, owner.scroll_width - port.width));
    owner.scroll_top = max(0., min(offset.y, owner.scroll_height - port.height));
    if (owner.scroll_top || owner.scroll_left)
        map_fragments(contents, end, { { -owner.scroll_left, -owner.scroll_top } }, Mapping::Scroll);
    // An inner scrollport consumes its sticky descendants before clipping.
    // The root keeps the remaining constraints for scroll-only updates.
    if (!sticky_boxes_.is_empty())
        sticky_boxes_.retain([&](const StickyBox &item) {
            const auto &group = contexts_[item.context];
            if (group.begin.boxes < contents.boxes || group.begin.boxes >= end.boxes)
                return true;
            const auto position = sticky_limits(item, port, Some(contents.boxes - usize(1)));
            translate(group.begin, group.end, position.offset({}));
            return false;
        });
    clip_overflow(owner, contents, end, port);
}

void DocumentLayout::clip_overflow(Layout::Box &owner, FragmentMark contents, FragmentMark end, Rect port) {
    const auto &format = style(owner.id);
    if (format.overflow_x == Overflow::Visible) {
        port.x = -max_extent;
        port.width = max_extent * 2;
    } else if (format.overflow_y == Overflow::Visible) {
        port.y = -max_extent;
        port.height = max_extent * 2;
    }
    const auto radius = format.overflow_x == Overflow::Visible || format.overflow_y == Overflow::Visible
                            ? CornerRadii {}
                            : inner_radius(owner.bounds, port, corner_radius(owner.bounds, format));
    const auto needs_shape = [&] {
        if (format.overflow_x == Overflow::Visible || format.overflow_y == Overflow::Visible)
            return false;
        for (auto id = owner.id; id != no_node && id != document_.root(); id = document_.layout_parent(id)) {
            const auto linear = style(id).transform_linear();
            if (linear.b || linear.c)
                return true;
        }
        return false;
    };
    if (radius || needs_shape()) {
        owner.overflow_clip = Index(result_.rounded_clips_.len().to_primitive());
        result_.rounded_clips_.push({ { {}, radius } });
    }
    clip_fragments(contents, end, port, owner.overflow_clip);
}

void DocumentLayout::clip_fragments(FragmentMark contents, FragmentMark end, Rect port, Index rounded) {
    auto clip = [&](auto &item) {
        item.clip = Some(item.clip ? clipped(*item.clip, port) : Rect(port));
        if (item.rounded_clip == no_node)
            item.rounded_clip = rounded;
    };
    for (auto i = contents.draws; i < end.draws; ++i)
        clip(result_.draws_[i]);
    for (auto i = contents.boxes; i < end.boxes; ++i)
        clip(result_.boxes_[i]);
    for (auto i = contents.links; i < end.links; ++i)
        clip(result_.links_[i]);
}

void DocumentLayout::finish_block(FragmentMark start, FragmentMark end, const BlockFlow &flow, BoxEdges border, BoxEdges padding) {
    auto &box = result_.boxes_[start.boxes];
    const auto &format = style(box.id);
    const auto spare = max(0., box.content_size.height - flow.height);
    const auto alignment = format.display == Display::TableCell ? format.vertical_align
                           : flow.center_button                 ? VerticalAlign::Middle
                                                                : VerticalAlign::Baseline;
    const auto shift = alignment == VerticalAlign::Middle   ? spare / 2
                       : alignment == VerticalAlign::Bottom ? spare
                                                            : 0.;
    if (shift > 0) {
        auto in_flow = flow.end;
        in_flow.positioned = min(in_flow.positioned, end.positioned);
        translate(flow.begin, in_flow, { 0, shift });
        if (box.first_baseline)
            *box.first_baseline += shift;
        if (box.last_baseline && flow.height > 0)
            *box.last_baseline += shift;
    }
    if (result_.is_scroll_container(box.id, format))
        apply_overflow(box.id, inset(box.bounds, border), flow.begin, end, flow.height + padding.vertical());
    else if (box.id != result_.viewport_overflow_ && (format.overflow_x == Overflow::Clip || format.overflow_y == Overflow::Clip))
        clip_overflow(box, flow.begin, end, inset(box.bounds, border));
    apply_transform(start, end, format, box.bounds);
}

void DocumentLayout::order_foreground(usize first, usize first_context) {
    // Block backgrounds and collapsed borders precede replaced and inline content.
    auto &draws = result_.draws_;
    while (first < draws.len() && !draws[first].foreground)
        ++first;
    if (first == draws.len())
        return;
#if LITO_FEAT_INTERACTIVE_CONTROLS
    const auto caret = result_.caret_draw_;
    const bool remap = first_context < contexts_.len() || (caret && *caret >= first);
#else
    const bool remap = first_context < contexts_.len();
#endif
    Vec<usize> offsets;
    Vec<Layout::Draw> content;
    auto write = first;
    for (auto i = first; i < draws.len(); ++i) {
        if (remap)
            offsets.push(content.len());
        if (draws[i].foreground)
            content.push(rstd::move(draws[i]));
        else
            draws[write++] = rstd::move(draws[i]);
    }
    if (remap) {
        offsets.push(content.len());
        auto translate_index = [&](usize &index) {
            if (index >= first)
                index = write + offsets[index - first];
        };
#if LITO_FEAT_INTERACTIVE_CONTROLS
        if (caret && *caret >= first)
            translate_index(*result_.caret_draw_);
#endif
        for (auto i = first_context; i < contexts_.len(); ++i) {
            auto &context = contexts_[i];
            translate_index(context.begin.draws);
            translate_index(context.contents.draws);
            translate_index(context.end.draws);
        }
    }
    for (auto &draw : content)
        draws[write++] = rstd::move(draw);
}
} // namespace veccss
