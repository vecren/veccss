module veccss;
import rstd;
import :model;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
auto Document::equal_node(NodeId id, const Document &other, NodeId other_id) const -> bool {
    if (!contains(id) || !other.contains(other_id))
        return false;
    if (this == &other && id == other_id)
        return true;
    auto left = subtree(id);
    auto right = other.subtree(other_id);
    while (auto l = left.next()) {
        auto r = right.next();
        if (!r)
            return false;
        const auto &a = node(*l);
        const auto &b = other.node(*r);
        if (a.kind != b.kind || a.children.len() != b.children.len())
            return false;
        if (a.kind == NodeKind::Element) {
            if (a.name != b.name || a.prefix() != b.prefix() || a.namespace_uri() != b.namespace_uri() ||
                a.attributes.len() != b.attributes.len())
                return false;
            for (const auto &attr : a.attributes) {
                auto value = other.attribute_ns(*r, attr.namespace_uri(), attr.local_name());
                if (!value || *value != attr.value.as_str())
                    return false;
            }
        } else if (a.kind == NodeKind::DocumentType) {
            if (a.name != b.name || a.public_id() != b.public_id() || a.system_id() != b.system_id())
                return false;
        } else if (a.is_character_data()) {
            if (a.text != b.text || (a.kind == NodeKind::ProcessingInstruction && a.name != b.name))
                return false;
        }
    }
    return right.next().is_none();
}

auto Document::subtree(NodeId start, bool include_templates) const -> TreeCursor {
    return TreeCursor(*this, contains(start) ? start : no_node, false, include_templates);
}

auto Document::shadow_including_subtree(NodeId start) const -> TreeCursor {
    return TreeCursor(*this, contains(start) ? start : no_node, true);
}

auto Document::sibling(NodeId id, bool previous, bool elements) const -> NodeId {
    const auto parent = contains(id) ? node(id).parent : no_node;
    if (parent == no_node)
        return no_node;
    const auto &children = node(parent).children;
    bool found {};
    for (usize i {}; i < children.len(); ++i) {
        const auto item = children[previous ? children.len() - usize(1) - i : i];
        if (found && (!elements || node(item).kind == NodeKind::Element))
            return item;
        found |= item == id;
    }
    return no_node;
}

namespace {
auto after_subtree(const Document &tree, NodeId root, NodeId node) -> NodeId {
    while (node != root && node != no_node) {
        const auto sibling = tree.sibling(node, false);
        if (sibling != no_node)
            return sibling;
        node = tree.node(node).parent;
    }
    return no_node;
}

auto preceding_node(const Document &tree, NodeId node) -> NodeId {
    auto previous = tree.sibling(node, true);
    if (previous == no_node)
        return tree.node(node).parent;
    for (;;) {
        const auto &children = tree.node(previous).children;
        if (children.is_empty())
            return previous;
        previous = children[children.len() - usize(1)];
    }
}
}

NodeIterator::NodeIterator(NodeHandle root)
    : position_(rstd::rc::make_rc<Position>(Position { root, { root.id, true }, {} })) {}

void NodeIterator::begin() {
    position_->candidate = Some(Pointer(position_->reference));
}

auto NodeIterator::advance(const Document &tree, bool forward) -> NodeId {
    const auto root = position_->root.id;
    if (!position_->candidate || tree.handle(root) != position_->root || root == no_node)
        return no_node;
    auto &pointer = *position_->candidate;
    auto next = pointer.node;
    if (forward && !pointer.before) {
        const auto &children = tree.node(next).children;
        next = children.is_empty() ? after_subtree(tree, root, next) : children[usize()];
    } else if (!forward && pointer.before) {
        next = next == root ? no_node : preceding_node(tree, next);
    }
    if (next != no_node)
        pointer = { next, !forward };
    return next;
}

void NodeIterator::finish(bool accepted) {
    if (accepted && position_->candidate)
        position_->reference = *position_->candidate;
    position_->candidate = None();
}

auto Document::node_iterator(NodeId root) -> NodeIterator {
    if (iterators_.len() >= prune_iterators_) {
        for (auto i = iterators_.len(); i > usize();) {
            if (iterators_[--i].strong_count() == usize())
                iterators_.remove(i);
        }
        prune_iterators_ = iterators_.len() * usize(2) + usize(32);
    }
    NodeIterator result(handle(root));
    iterators_.push(result.position_.downgrade());
    return result;
}

void Document::before_removal(NodeId parent, NodeId child) {
    if (iterators_.is_empty())
        return;
    auto inclusive = [&](NodeId ancestor, NodeId id) {
        for (; id != no_node; id = node(id).parent)
            if (id == ancestor)
                return true;
        return false;
    };
    for (auto i = iterators_.len(); i > usize();) {
        auto item = iterators_[--i].upgrade();
        if (!item) {
            iterators_.remove(i);
            continue;
        }
        const auto &state = **item;
        const auto root = state.root.id;
        if (handle(root) != state.root || !inclusive(root, parent))
            continue;
        auto adjust = [&](NodeIterator::Pointer &pointer) {
            const auto all = child == no_node;
            if (pointer.node == parent || !inclusive(all ? parent : child, pointer.node))
                return;
            if (pointer.before) {
                const auto next = after_subtree(*this, root, all ? parent : child);
                if (next != no_node) {
                    pointer.node = next;
                    return;
                }
            }
            pointer = { all ? parent : preceding_node(*this, child), false };
        };
        adjust(state.reference);
        if (state.candidate)
            adjust(*state.candidate);
    }
}

auto Document::tree_root(NodeId start, bool composed) const -> NodeId {
    if (!contains(start))
        return no_node;
    for (;;) {
        const auto &current = node(start);
        const auto parent = composed ? current.parent_or_host() : current.parent;
        if (parent == no_node)
            return start;
        start = parent;
    }
}

auto Document::host_including_contains(NodeId ancestor, NodeId descendant) const -> bool {
    if (!contains(descendant))
        return false;
    for (auto id = descendant; id != no_node; id = node(id).storage_parent())
        if (id == ancestor)
            return true;
    return false;
}

auto TreeCursor::next() -> Option<NodeId> {
    if (pending_ == no_node)
        return None();
    const auto id = pending_;
    const auto &node = document_->node(id);
    if (!node.children.is_empty())
        path_.push({ id });
    if (include_shadow_ && node.shadow_root != no_node) {
        pending_ = node.shadow_root;
        return Some(NodeId(id));
    }
    if (include_templates_ && node.template_contents != no_node) {
        pending_ = node.template_contents;
        return Some(NodeId(id));
    }
    pending_ = no_node;
    while (!path_.is_empty()) {
        auto &frame = path_[path_.len() - usize(1)];
        const auto &children = document_->node(frame.id).children;
        if (frame.next < children.len()) {
            pending_ = children[frame.next++];
            break;
        }
        path_.pop_back();
    }
    return Some(NodeId(id));
}
} // namespace veccss
