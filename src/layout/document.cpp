module veccss;
import rstd;
import :layout;
import :ascii;
import :layout.geometry;
import :layout.document;

using namespace rstd::prelude;
using rstd::cmp::max;

namespace veccss::layout_detail {
auto item_kind(const Node &node, const ComputedStyle &format) -> ItemKind {
    if (!participates(node) || format.display == Display::None || node.top_layer != TopLayerKind::None)
        return ItemKind::Skip;
    if (out_of_flow(format.position))
        return ItemKind::Positioned;
    if (node.is_text()) {
        for (auto byte : node.text.as_str()->as_bytes())
            if (!ascii::space(byte))
                return ItemKind::Item;
        return ItemKind::Skip;
    }
    return ItemKind::Item;
}
} // namespace veccss::layout_detail

namespace veccss {
using namespace layout_detail;

auto DocumentLayout::box_children(NodeId id, Vec<NodeId> &buffer) const -> slice<NodeId> {
    const auto children = document_.layout_children(id);
    usize first {};
    while (first < children.len() && style(children[first]).display != Display::Contents)
        ++first;
    if (first == children.len())
        return children;

    // Only the box tree skips display:contents. Inheritance and event targets still use the DOM.
    buffer.reserve(children.len());
    for (usize i {}; i < first; ++i)
        buffer.push(NodeId(children[i]));
    struct Cursor {
        slice<NodeId> nodes;
        usize next;
    };
    Vec<Cursor> pending;
    pending.push({ children, first });
    while (!pending.is_empty()) {
        auto &cursor = pending[pending.len() - usize(1)];
        if (cursor.next == cursor.nodes.len()) {
            pending.pop();
            continue;
        }
        const auto child = cursor.nodes[cursor.next++];
        if (style(child).display == Display::Contents)
            pending.push({ document_.layout_children(child), {} });
        else
            buffer.push(NodeId(child));
    }
    return buffer.as_slice();
}

auto DocumentLayout::link_for(NodeId id, Link inherited) const -> Link {
    while (id != no_node) {
        const auto &node = document_.node(id);
        if (!node.link.is_empty())
            return { id, node.link.as_str() };
        id = document_.layout_parent(id);
        if (id == no_node || style(id).display != Display::Contents)
            break;
    }
    return inherited;
}

auto DocumentLayout::ordered_children(NodeId id, Vec<NodeId> &buffer) const -> slice<NodeId> {
    auto children = box_children(id, buffer);
    const auto order = [&](NodeId child) {
        const auto &format = style(child);
        return i32(out_of_flow(format.position) ? 0 : format.order);
    };
    for (usize i { 1 }; i < children.len(); ++i) {
        if (order(children[i]) >= order(children[i - usize(1)]))
            continue;
        if (buffer.is_empty()) {
            buffer.reserve(children.len());
            for (auto child : children)
                buffer.push(NodeId(child));
        }
        rstd::slice_::sort_by_key(buffer.as_mut_slice().as_mut_ref(), order);
        return buffer.as_slice();
    }
    return children;
}

DocumentLayout::DocumentLayout(const Document &document, slice<ComputedStyle> styles, ref<dyn<TextBackend>> text, LayoutOptions options)
    : document_(document), styles_(styles), text_(text), options_(options) {}

auto DocumentLayout::run(Scalar width) -> Result<Layout, Error> {
    auto result = layout_document(width);
    if (options_.paragraphs) {
        if (result)
            options_.paragraphs->finish();
        else
            options_.paragraphs->clear();
    }
    return result;
}

auto DocumentLayout::layout_document(Scalar width) -> Result<Layout, Error> {
    if (!valid_extent(width) || !valid_extent(options_.viewport_height) || styles_.len() != document_.nodes().len())
        return Err(Error::InvalidInput);
    const auto overflow = options_.viewport_overflow;
    if (overflow != no_node) {
        if (usize(overflow) >= styles_.len())
            return Err(Error::InvalidInput);
        result_.viewport_overflow_ = overflow;
        result_.viewport_overflow_y_ = style(overflow).overflow_y;
    }
    const auto canvas = options_.canvas_background;
    if (canvas != no_node) {
        if (usize(canvas) >= styles_.len())
            return Err(Error::InvalidInput);
        canvas_background_ = &style(canvas);
        reserve_background(*canvas_background_);
    }
    Option<Scalar> viewport;
    if (options_.viewport_height > 0)
        viewport = Some(Scalar(options_.viewport_height));
    contexts_.push({ {}, mark() });
    auto height = flow(document_.root(), {}, width, {}, 0, viewport);
    if (height.is_err())
        return Err(height.unwrap_err());
    if (!valid_extent(height.unwrap()))
        return Err(Error::Limit);
    result_.scroll_extent_ = scroll_extent({}, mark(), { width, *height });
    auto positioned = place_positioned({}, { 0, 0, width, viewport.unwrap_or(*height) }, ContainingBlock::Viewport);
    if (!positioned)
        return Err(positioned.unwrap_err());
    if (canvas_background_) {
        const Rect area { 0, 0, result_.scroll_width(), max(result_.scroll_height(), options_.viewport_height) };
        update_background({}, canvas_origin_.unwrap_or(BackgroundBoxes { area }), *canvas_background_, 0, Some(Rect(area)));
    }
    stack(width, viewport.unwrap_or(*height));
    bool has_overlay = !document_.top_layer().is_empty();
#if LITO_FEAT_INTERACTIVE_CONTROLS
    const bool popup = !options_.static_controls && options_.open_select != no_node;
    has_overlay |= popup;
#endif
    if (has_overlay) {
        // Overlay placement depends on both the scrolled anchor and the space left in the viewport.
        if (!result_.set_root_scroll({ options_.scroll_x, options_.scroll_y }))
            return Err(Error::InvalidInput);
        result_.layout_on_scroll_ = true;
    }
    if (!document_.top_layer().is_empty()) {
        const Rect port { options_.scroll_x, options_.scroll_y, width, viewport.unwrap_or(*height) };
        contexts_.clear();
        contexts_.push({ {}, mark() });
        reorder_ = false;
        for (auto id : document_.top_layer()) {
            auto p = id;
            while (p != no_node && p != document_.root() && style(p).display != Display::None) {
                if (p != id && document_.node(p).role == ContentRole::Frame)
                    break;
                p = document_.layout_parent(p);
            }
            if (p != document_.root())
                continue;
            if (document_.node(id).top_layer == TopLayerKind::Modal) {
                result_.modal_ = id;
                result_.modal_boxes_ = result_.boxes_.len();
                result_.modal_links_ = result_.links_.len();
                result_.draws_.push({ Layout::Kind::Fill, port, { 0, 0, 0, 26 } });
            }
            defer_positioned({ id, {}, {}, 1 });
            if (auto placed = place_positioned({}, port, ContainingBlock::Viewport); !placed)
                return Err(placed.unwrap_err());
        }
        stack(width, viewport.unwrap_or(*height));
    }
    result_.link_occurrences_.retain([](const LinkOccurrence &link) {
        return !link.boxes.is_empty();
    });
    for (auto &link : result_.link_occurrences_) {
        LinkLabel label;
        append_link_label(label, link.id, link.id, 0);
        link.label = label.text.is_empty() ? String::make(document_.node(link.id).link.as_str()) : rstd::move(label.text);
    }
    result_.bounds_.resize_with(document_.nodes().len(), [] {
        return None<Layout::NodeBounds>();
    });
    result_.index_bounds({});
    focus_outline();
#if LITO_FEAT_INTERACTIVE_CONTROLS
    if (popup) {
        const auto before = result_.boxes_.len();
        if (auto placed = select_popup(width); !placed)
            return Err(placed.unwrap_err());
        result_.index_bounds(before);
    }
#endif
    for (auto &box : result_.boxes_) {
        const auto &format = style(box.id);
        box.pointer_events = format.pointer_events && format.visibility == Visibility::Visible;
        box.radius = corner_radius(box.bounds, format);
        if (box.overflow_clip != no_node) {
            // Resolve once after placement, scrolling and all ancestor transforms.
            auto &clip = result_.rounded_clips_[usize(box.overflow_clip)];
            clip.parent = box.rounded_clip;
            const auto geometry = box.geometry();
            clip.shape.bounds = { 0, 0, geometry.padding_size.width, geometry.padding_size.height };
            clip.shape.mapping = geometry.padding_transform();
        }
    }
    result_.size_ = { width, height.unwrap() };
    if (!result_.set_root_scroll({ options_.scroll_x, options_.scroll_y }))
        return Err(Error::InvalidInput);
    return Ok(rstd::move(result_));
}

auto layout(const Document &document, slice<ComputedStyle> styles, Scalar width, ref<dyn<TextBackend>> text, LayoutOptions options)
    -> Result<Layout, Error> {
    return DocumentLayout(document, styles, text, options).run(width);
}
} // namespace veccss
