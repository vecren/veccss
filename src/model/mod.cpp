module veccss;
import :model;
using namespace rstd::prelude;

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

auto Document::append(NodeId parent, Node value) -> NodeId {
    const auto id = static_cast<NodeId>(nodes_.len().to_primitive());
    value.parent = parent;
    nodes_.push(rstd::move(value));
    nodes_[usize(parent)].children.push(NodeId(id));
    return id;
}

auto Document::append_element(NodeId parent, ref<str> name, ContentRole role) -> NodeId {
    return append(parent, { .kind = NodeKind::Element, .name = String::make(name), .role = role });
}

auto Document::append_text(NodeId parent, ref<str> text) -> NodeId {
    return append(parent, { .kind = NodeKind::Text, .text = String::make(text) });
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

void Document::set_hint(NodeId node, ref<str> css) { nodes_[usize(node)].hint = String::make(css); }
void Document::set_link(NodeId node, ref<str> target) { nodes_[usize(node)].link = String::make(target); }
void Document::set_resource(NodeId node, ref<str> source) { nodes_[usize(node)].resource = String::make(source); }
void Document::set_list_start(NodeId node, int start) { nodes_[usize(node)].list_start = start; }
void Document::set_list_value(NodeId node, int value) { nodes_[usize(node)].list_value = Some(value); }
void Document::set_table_span(NodeId node, Index columns, Index rows) {
    auto &target = nodes_[usize(node)];
    target.column_span = columns;
    target.row_span = rows;
}
} // namespace veccss
