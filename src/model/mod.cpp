module veccss;
import :model;
using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
auto Node::attribute(ref<str> name) const -> Option<ref<str>> {
    for (const auto &attribute : attributes)
        if (attribute.name.as_str() == name)
            return Some(attribute.value.as_str());
    return None();
}

Document::Document(NameCase names) : names_(names) { nodes_.push(Node {}); }

auto Document::names_equal(ref<str> a, ref<str> b) const -> bool {
    if (names_ == NameCase::Sensitive)
        return a == b;
    const auto left = a->as_bytes(), right = b->as_bytes();
    if (left.len() != right.len())
        return false;
    auto lower = [](u8 value) {
        return value >= u8('A') && value <= u8('Z') ? value + u8('a' - 'A') : value;
    };
    for (usize i {}; i < left.len(); ++i)
        if (lower(left[i]) != lower(right[i]))
            return false;
    return true;
}

auto Document::attribute(NodeId id, ref<str> name) const -> Option<ref<str>> {
    for (const auto &attribute : node(id).attributes)
        if (names_equal(attribute.name.as_str(), name))
            return Some(attribute.value.as_str());
    return None();
}

auto Document::subtree(NodeId start) const -> TreeCursor {
    return TreeCursor(*this, usize(start) < nodes_.len() ? start : no_node);
}

auto TreeCursor::next() -> Option<NodeId> {
    if (pending_ == no_node)
        return None();
    const auto id = pending_;
    const auto &node = document_->node(id);
    if (!node.children.is_empty())
        path_.push({ id });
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

auto Document::append(NodeId parent, Node value) -> NodeId {
    const auto id = static_cast<NodeId>(nodes_.len().to_primitive());
    value.parent = parent;
    nodes_.push(rstd::move(value));
    if (parent != no_node)
        nodes_[usize(parent)].children.push(NodeId(id));
    return id;
}

auto Document::create_element(ref<str> name, ContentRole role) -> NodeId {
    return append_element(no_node, name, role);
}

auto Document::create_text(ref<str> text) -> NodeId {
    return append_text(no_node, text);
}

auto Document::create_fragment() -> NodeId {
    return append(no_node, { .kind = NodeKind::DocumentFragment });
}

auto Document::insert_before(NodeId parent, NodeId child, NodeId reference) -> bool {
    if (usize(parent) >= nodes_.len() || usize(child) >= nodes_.len() || child == root() ||
        node(parent).kind == NodeKind::Text || node(child).kind == NodeKind::DocumentFragment)
        return false;
    if (reference != no_node && (usize(reference) >= nodes_.len() || node(reference).parent != parent))
        return false;
    for (auto ancestor = parent; ancestor != no_node; ancestor = node(ancestor).parent)
        if (ancestor == child)
            return false;
    if (child == reference)
        return true;
    const auto previous = node(child).parent;
    if (previous != no_node && !remove_child(previous, child))
        return false;
    auto &children = nodes_[usize(parent)].children;
    if (reference == no_node)
        children.push(NodeId(child));
    else {
        usize i {};
        while (children[i] != reference)
            ++i;
        children.insert(i, NodeId(child));
    }
    nodes_[usize(child)].parent = parent;
    return true;
}

auto Document::append_child(NodeId parent, NodeId child) -> bool {
    return insert_before(parent, child, no_node);
}

auto Document::remove_child(NodeId parent, NodeId child) -> bool {
    if (usize(parent) >= nodes_.len() || usize(child) >= nodes_.len() || node(child).parent != parent)
        return false;
    auto &children = nodes_[usize(parent)].children;
    for (usize i {}; i < children.len(); ++i) {
        if (children[i] != child)
            continue;
        children.remove(i);
        nodes_[usize(child)].parent = no_node;
        return true;
    }
    return false;
}

auto Document::append_element(NodeId parent, ref<str> name, ContentRole role) -> NodeId {
    return append(parent, { .kind = NodeKind::Element, .name = String::make(name), .role = role });
}

auto Document::append_text(NodeId parent, ref<str> text) -> NodeId {
    return append(parent, { .kind = NodeKind::Text, .text = String::make(text) });
}

void Document::set_text_content(NodeId id, ref<str> text) {
    auto &target = nodes_[usize(id)];
    if (target.kind == NodeKind::Text) {
        target.text = String::make(text);
    } else if (target.kind == NodeKind::Element || target.kind == NodeKind::DocumentFragment) {
        for (auto child : target.children)
            nodes_[usize(child)].parent = no_node;
        target.children.clear();
        if (!text->is_empty())
            append_text(id, text);
    }
}

void Document::set_attribute(NodeId node, ref<str> name, ref<str> value) {
    auto &attributes = nodes_[usize(node)].attributes;
    for (auto &attribute : attributes)
        if (names_equal(attribute.name.as_str(), name)) {
            attribute.value = String::make(value);
            return;
        }
    attributes.push({ String::make(name), String::make(value) });
}

auto Document::remove_attribute(NodeId id, ref<str> name) -> bool {
    auto &attributes = nodes_[usize(id)].attributes;
    for (usize i {}; i < attributes.len(); ++i) {
        if (names_equal(attributes[i].name.as_str(), name)) {
            attributes.remove(i);
            return true;
        }
    }
    return false;
}

namespace {
auto option_text(const Document &tree, NodeId id) -> ref<str> {
    for (auto child : tree.node(id).children)
        if (tree.node(child).kind == NodeKind::Text)
            return tree.node(child).text.as_str();
    return ""_str;
}

auto selection(const Document &tree, NodeId id, bool label) -> ref<str> {
    const auto &wanted = tree.node(id).control_value;
    auto selected = no_node;
    auto cursor = tree.subtree(id);
    while (auto item = cursor.next()) {
        if (tree.node(*item).name.as_str() != "option"_str)
            continue;
        if (wanted) {
            if (tree.attribute(*item, "value"_str).unwrap_or(option_text(tree, *item)) == wanted->as_str()) {
                selected = *item;
                break;
            }
        } else if (selected == no_node || tree.attribute(*item, "selected"_str))
            selected = *item;
    }
    if (selected == no_node)
        return ""_str;
    return tree.attribute(selected, label ? "label"_str : "value"_str).unwrap_or(option_text(tree, selected));
}
} // namespace

auto Document::control_value(NodeId id) const -> ref<str> {
    const auto &target = node(id);
    if (target.role == ContentRole::Select)
        return selection(*this, id, false);
    if (target.control_value)
        return target.control_value->as_str();
    return attribute(id, "value"_str).unwrap_or(""_str);
}

auto Document::control_text(NodeId id) const -> ref<str> {
    if (node(id).role == ContentRole::Select)
        return selection(*this, id, true);
    const auto value = control_value(id);
    return value->is_empty() ? attribute(id, "placeholder"_str).unwrap_or(""_str) : value;
}

void Document::set_control_value(NodeId id, ref<str> value) {
    nodes_[usize(id)].control_value = Some(String::make(value));
}

void Document::set_hint(NodeId node, ref<str> css) { nodes_[usize(node)].hint = String::make(css); }
void Document::set_link(NodeId node, ref<str> target) { nodes_[usize(node)].link = String::make(target); }
void Document::set_resource(NodeId node, ref<str> source) { nodes_[usize(node)].resource = String::make(source); }
void Document::set_list_start(NodeId node, int start) { nodes_[usize(node)].list_start = start; }
void Document::set_list_value(NodeId node, int value) { set_list_value(node, Some(value)); }
void Document::set_list_value(NodeId node, Option<int> value) { nodes_[usize(node)].list_value = value; }
void Document::set_table_span(NodeId node, Index columns, Index rows) {
    auto &target = nodes_[usize(node)];
    target.column_span = columns;
    target.row_span = rows;
}
} // namespace veccss
