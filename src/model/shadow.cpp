module veccss;
import rstd;
import :model;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
auto Document::retarget(NodeId target, NodeId against) const -> NodeId {
    while (contains(target)) {
        const auto root = tree_root(target);
        if (node(root).host == no_node || host_including_contains(root, against))
            return target;
        target = node(root).host;
    }
    return no_node;
}

void Document::invalidate_children(NodeId parent) {
    hover_path_.clear();
    if (slots_.is_empty())
        return;
    slots_dirty_ = true;
    if (auto slot = slots_.get_mut(parent); slot && node(tree_root(parent)).host != no_node)
        (*slot)->fallback_changed = true;
}

void Document::update_slots() const {
    if (!slots_dirty_)
        return;
    slots_dirty_ = false;
    assignments_.clear();
    rstd::collections::HashSet<NodeId> roots;
    auto update = [&](NodeId id, Slot &slot, Vec<NodeId> assigned) {
        const bool changed = slot.assigned.as_slice() != assigned.as_slice() ||
                             (slot.fallback_changed && assigned.is_empty()) ||
                             (slot.manual_changed && slot.root != no_node && node(slot.root).shadow_options.manual_slot_assignment);
        slot.fallback_changed = slot.manual_changed = false;
        if (changed && !slot.signaled) {
            slot.signaled = true;
            signaled_slots_.push(NodeId(id));
        }
        slot.assigned = rstd::move(assigned);
        for (auto child : slot.assigned)
            assignments_.insert(NodeId(child), NodeId(id));
    };
    for (auto [id, slot] : slots_.iter_mut()) {
        const auto root = tree_root(*id);
        if (node(root).host == no_node) {
            slot->root = no_node;
            update(*id, *slot, {});
        } else {
            slot->root = root;
            roots.insert(NodeId(root));
        }
    }
    for (auto item : roots.iter()) {
        const auto root = *item;
        const auto host = node(root).host;
        const bool manual = node(root).shadow_options.manual_slot_assignment;
        rstd::collections::HashMap<String, Vec<NodeId>> named;
        if (!manual) {
            for (auto id : node(host).children) {
                if (!node(id).is_slottable())
                    continue;
                auto name = unqualified_attribute(id, "slot"_str).unwrap_or(""_str);
                if (!named.contains_key(name))
                    named.insert(String::make(name), Vec<NodeId> {});
                named.get_mut(name).unwrap()->push(NodeId(id));
            }
        }
        auto cursor = subtree(root);
        while (auto id = cursor.next()) {
            auto slot = slots_.get_mut(*id);
            if (!slot)
                continue;
            Vec<NodeId> assigned;
            if (manual) {
                for (auto child : (*slot)->manual)
                    if (handle(child.id) == child && node(child.id).parent == host)
                        assigned.push(NodeId(child.id));
            } else {
                // Only the first slot with a given name receives the matching children.
                auto name = unqualified_attribute(*id, "name"_str).unwrap_or(""_str);
                if (auto children = named.remove(name))
                    assigned = rstd::move(children).unwrap();
            }
            update(*id, **slot, rstd::move(assigned));
        }
    }
}

auto Document::assign_slot(NodeId id, slice<NodeId> nodes) -> bool {
    if (!slots_.contains_key(id))
        return false;
    rstd::collections::HashSet<NodeId> seen;
    Vec<NodeHandle> next;
    for (auto child : nodes) {
        if (!contains(child) || !node(child).is_slottable())
            return false;
        if (seen.insert(NodeId(child)))
            next.push(handle(child));
    }
    for (auto [other, slot] : slots_.iter_mut()) {
        if (*other == id) {
            slot->manual_changed |= slot->manual.as_slice() != next.as_slice();
            slot->manual = rstd::move(next);
        } else {
            const auto previous = slot->manual.len();
            slot->manual.retain([&](NodeHandle child) {
                return !seen.contains(child.id) && handle(child.id) == child;
            });
            slot->manual_changed |= slot->manual.len() != previous;
        }
    }
    slots_dirty_ = true;
    hover_path_.clear();
    return true;
}

auto Document::assigned_slot(NodeId id, bool open_only) const -> NodeId {
    update_slots();
    auto slot = assignments_.get(id);
    if (!slot || (open_only && node(tree_root(**slot)).mode == ShadowMode::Closed))
        return no_node;
    return **slot;
}

auto Document::assigned_nodes(NodeId id, bool flatten) const -> Vec<NodeId> {
    update_slots();
    auto slot = slots_.get(id);
    if (!slot || (*slot)->root == no_node)
        return {};
    if (!flatten)
        return (*slot)->assigned.clone();
    Vec<NodeId> result, pending;
    pending.push(NodeId(id));
    while (auto next = pending.pop()) {
        auto current = slots_.get(*next);
        if (!current || (*current)->root == no_node) {
            result.push(NodeId(*next));
            continue;
        }
        const auto &children = (*current)->assigned.is_empty() ? node(*next).children : (*current)->assigned;
        for (auto i = children.len(); i > usize();) {
            const auto child = children[--i];
            if (node(child).is_slottable())
                pending.push(NodeId(child));
        }
    }
    return result;
}

auto Document::take_slot_changes() -> Vec<NodeId> {
    update_slots();
    for (auto id : signaled_slots_)
        slots_.get_mut(id).unwrap()->signaled = false;
    return rstd::exchange(signaled_slots_, Vec<NodeId> {});
}

auto Document::layout_children(NodeId id) const -> slice<NodeId> {
    const auto shadow = node(id).shadow_root;
    if (shadow != no_node)
        return node(shadow).children.as_slice();
    update_slots();
    if (auto slot = slots_.get(id); slot && !(*slot)->assigned.is_empty())
        return (*slot)->assigned.as_slice();
    return node(id).children.as_slice();
}

auto Document::layout_parent(NodeId id) const -> NodeId {
    const auto parent = node(id).parent;
    if (parent == no_node)
        return no_node;
    if (node(parent).shadow_root != no_node)
        return assigned_slot(id);
    update_slots();
    if (auto slot = slots_.get(parent); slot && !(*slot)->assigned.is_empty())
        return no_node;
    const auto host = node(parent).host;
    return host == no_node ? parent : host;
}

auto Document::attach_shadow(NodeId host, ShadowMode mode, ShadowOptions options) -> Option<NodeId> {
    if (!contains(host) || !node(host).is_html() || node(host).template_contents != no_node)
        return None();
    if (const auto root = node(host).shadow_root; root != no_node) {
        auto &current = nodes_[usize(root)];
        if (options.declarative || !current.shadow_options.declarative || current.mode != mode)
            return None();
        current.shadow_options.declarative = false;
        detach_children(root);
        return Some(NodeId(root));
    }
    const auto id = append(no_node, { .kind = NodeKind::DocumentFragment, .document = node(host).document, .host = host, .mode = mode, .shadow_options = options });
    nodes_[usize(host)].shadow_root = id;
    hover_path_.clear();
    shadow_roots_.push(NodeId(id));
    return Some(NodeId(id));
}
} // namespace veccss
