module veccss;
import rstd;
import :model;

using namespace rstd::prelude;

namespace veccss {
auto Document::set_top_layer(NodeId id, TopLayerKind kind) -> bool {
    if (!contains(id) || node(id).kind != NodeKind::Element)
        return false;
    if (kind != TopLayerKind::None && tree_root(id, true) != root())
        return false;
    auto &current = nodes_[usize(id)].top_layer;
    if (current == kind)
        return true;
    if (current != TopLayerKind::None)
        top_layer_.retain([&](NodeId item) {
            return item != id;
        });
    current = kind;
    hover_path_.clear();
    if (kind != TopLayerKind::None)
        top_layer_.push(NodeId(id));
    return true;
}

auto Document::interaction_parent(NodeId id) const -> NodeId {
    return node(id).top_layer == TopLayerKind::None ? layout_parent(id) : no_node;
}

auto Document::target_element() const -> NodeId {
    if (target_.id == no_node || target_ != handle(target_.id) || node(target_.id).document != root())
        return no_node;
    return target_.id;
}

auto Document::set_target_element(NodeId id) -> bool {
    if (id != no_node && (!contains(id) || node(id).kind != NodeKind::Element || tree_root(id) != root()))
        return false;
    // A target can be temporarily detached and inserted into this document again.
    auto next = handle(id);
    if (target_ == next)
        return false;
    target_ = next;
    return true;
}

auto Document::set_hovered_element(NodeId id) -> bool {
    if (hovered_ == id || (id != no_node && (!contains(id) || node(id).kind != NodeKind::Element ||
                                             tree_root(id, true) != root())))
        return false;
    hovered_ = id;
    hover_path_.clear();
    return true;
}

void Document::interaction_path(NodeId target, Vec<NodeId> &path) const {
    for (auto id = target; id != no_node && node(id).kind == NodeKind::Element; id = interaction_parent(id)) {
        path.push(NodeId(id));
        // A label also matches its control without designating that control's ancestors.
        if (const auto control = label_control(id); control != no_node)
            path.push(NodeId(control));
    }
}

auto Document::hovered_elements() const -> slice<NodeId> {
    if (hover_path_.is_empty())
        interaction_path(hovered_, hover_path_);
    return hover_path_.as_slice();
}

auto Document::set_pressed_element(NodeId id) -> bool {
    if (id == no_node) {
        if (pressed_path_.is_empty())
            return false;
        pressed_path_.clear();
    } else {
        // The active chain stays on the initial target while the pointer moves.
        if (!pressed_path_.is_empty() || !contains(id) || node(id).kind != NodeKind::Element || tree_root(id, true) != root())
            return false;
        interaction_path(id, pressed_path_);
    }
    return true;
}

void Document::set_focused_element(NodeId id, bool visible) {
    if (id != no_node && (!contains(id) || node(id).kind != NodeKind::Element || tree_root(id, true) != root()))
        return;
    focused_ = id;
    focus_visible_ = visible && id != no_node;
}

void Document::clear_interaction_state(NodeId subtree) {
    if (hovered_ != no_node && host_including_contains(subtree, hovered_))
        set_hovered_element(no_node);
    if (!pressed_path_.is_empty()) {
        if (host_including_contains(subtree, pressed_path_[usize()]))
            set_pressed_element(no_node);
        else
            pressed_path_.retain([&](NodeId id) {
                return !host_including_contains(subtree, id);
            });
    }
    if (focused_ != no_node && host_including_contains(subtree, focused_))
        set_focused_element(no_node, false);
    if (top_layer_.is_empty())
        return;
    top_layer_.retain([&](NodeId item) {
        if (!host_including_contains(subtree, item))
            return true;
        nodes_[usize(item)].top_layer = TopLayerKind::None;
        return false;
    });
}
} // namespace veccss
