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
    return TreeCursor(*this, contains(start) ? start : no_node, false);
}

auto Document::shadow_including_subtree(NodeId start) const -> TreeCursor {
    return TreeCursor(*this, contains(start) ? start : no_node, true);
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
    for (auto id = descendant; id != no_node; id = node(id).parent_or_host())
        if (id == ancestor)
            return true;
    return false;
}

auto Document::layout_children(NodeId id) const -> slice<NodeId> {
    const auto shadow = node(id).shadow_root;
    return node(shadow == no_node ? id : shadow).children.as_slice();
}

auto Document::layout_parent(NodeId id) const -> NodeId {
    const auto parent = node(id).parent;
    if (parent == no_node || node(parent).shadow_root != no_node)
        return no_node;
    const auto host = node(parent).host;
    return host == no_node ? parent : host;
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

auto Document::release_detached(slice<NodeId> roots) -> usize {
    auto before = free_.len();
    for (auto id : roots) {
        if (id == root() || !contains(id) || node(id).parent_or_host() != no_node)
            continue;
        const auto start = free_.len();
        auto cursor = shadow_including_subtree(id);
        while (auto item = cursor.next())
            free_.push(NodeId(*item));
        for (auto i = start; i < free_.len(); ++i) {
            auto &slot = nodes_[usize(free_[i])];
            slot = Node { .kind = NodeKind::Vacant, .generation = slot.generation + 1 };
        }
    }
    if (before != free_.len())
        for (auto &item : nodes_)
            if (item.control_selection && *item.control_selection != no_node && !contains(*item.control_selection))
                item.control_selection = None();
    return free_.len() - before;
}

auto Document::append(NodeId parent, Node value) -> NodeId {
    auto id = static_cast<NodeId>(nodes_.len().to_primitive());
    value.parent = parent;
    if (parent != no_node)
        value.document = node(parent).document;
    if (auto slot = free_.pop()) {
        id = *slot;
        value.generation = nodes_[usize(id)].generation;
        nodes_[usize(id)] = rstd::move(value);
    } else {
        nodes_.push(rstd::move(value));
    }
    if (parent != no_node)
        nodes_[usize(parent)].children.push(NodeId(id));
    return id;
}

auto Document::create_document() -> NodeId {
    const auto id = append(no_node, {});
    nodes_[usize(id)].document = id;
    return id;
}

auto Document::create_document_type(NodeId document, ref<str> name) -> NodeId {
    return append(no_node, { .kind = NodeKind::DocumentType, .document = document, .name = String::make(name) });
}

auto Document::create_element(ref<str> name, ContentRole role, NodeId document) -> NodeId {
    return append(no_node, { .kind = NodeKind::Element, .document = document, .name = String::make(name), .role = role });
}

auto Document::create_text(ref<str> text, NodeId document) -> NodeId {
    return append(no_node, { .kind = NodeKind::Text, .document = document, .text = String::make(text) });
}

auto Document::create_fragment(NodeId document) -> NodeId {
    return append(no_node, { .kind = NodeKind::DocumentFragment, .document = document });
}

auto Document::attach_shadow(NodeId host, ShadowMode mode) -> Option<NodeId> {
    if (!contains(host) || node(host).kind != NodeKind::Element || node(host).shadow_root != no_node)
        return None();
    const auto id = append(no_node, { .kind = NodeKind::DocumentFragment, .document = node(host).document, .host = host, .mode = mode });
    nodes_[usize(host)].shadow_root = id;
    return Some(NodeId(id));
}

void Document::adopt(NodeId id, NodeId document) {
    if (node(id).document == document)
        return;
    auto cursor = shadow_including_subtree(id);
    while (auto child = cursor.next())
        nodes_[usize(*child)].document = document;
}

void Document::reparent(NodeId parent, NodeId child, NodeId reference) {
    if (child == reference)
        return;
    const auto previous = node(child).parent;
    if (previous != no_node)
        remove_child(previous, child);
    adopt(child, node(parent).document);
    auto &children = nodes_[usize(parent)].children;
    if (reference == no_node)
        children.push(NodeId(child));
    else {
        auto i = children.len() - usize(1);
        while (children[i] != reference)
            --i;
        children.insert(i, NodeId(child));
    }
    nodes_[usize(child)].parent = parent;
}

auto Document::pre_insert(NodeId parent, NodeId child, NodeId reference) -> Result<empty, InsertionError> {
    if (!contains(parent) || !contains(child) || host_including_contains(child, parent))
        return Err(InsertionError::Hierarchy);
    const auto target = node(parent).kind;
    if (target != NodeKind::Document && target != NodeKind::Element && target != NodeKind::DocumentFragment)
        return Err(InsertionError::Hierarchy);
    if (reference != no_node && (!contains(reference) || node(reference).parent != parent))
        return Err(InsertionError::NotFound);
    const auto kind = node(child).kind;
    if (kind == NodeKind::Document || (kind == NodeKind::DocumentType && target != NodeKind::Document))
        return Err(InsertionError::Hierarchy);
    const bool fragment = kind == NodeKind::DocumentFragment;
    if (target == NodeKind::Document) {
        if (fragment && node(child).children.is_empty())
            return Ok(empty {});
        if (kind == NodeKind::Text || (fragment && (node(child).children.len() != usize(1) ||
                node(node(child).children[usize()]).kind != NodeKind::Element)))
            return Err(InsertionError::Hierarchy);
        const bool doctype = kind == NodeKind::DocumentType;
        bool before = true;
        for (auto sibling : node(parent).children) {
            if (sibling == reference)
                before = false;
            const auto existing = node(sibling).kind;
            if ((existing == NodeKind::DocumentType && (doctype || !before)) ||
                (existing == NodeKind::Element && (!doctype || before)))
                return Err(InsertionError::Hierarchy);
        }
    }
    if (fragment) {
        const auto moved = rstd::move(nodes_[usize(child)].children);
        for (auto item : moved) {
            nodes_[usize(item)].parent = no_node;
            reparent(parent, item, reference);
        }
    } else {
        reparent(parent, child, reference);
    }
    return Ok(empty {});
}

auto Document::insert_before(NodeId parent, NodeId child, NodeId reference) -> bool {
    if (!contains(parent) || !contains(child) || node(child).kind == NodeKind::Document ||
        node(parent).kind == NodeKind::Text || node(parent).kind == NodeKind::DocumentType ||
        node(child).kind == NodeKind::DocumentFragment ||
        (node(child).kind == NodeKind::DocumentType && node(parent).kind != NodeKind::Document))
        return false;
    if (reference != no_node && (!contains(reference) || node(reference).parent != parent))
        return false;
    if (host_including_contains(child, parent))
        return false;
    reparent(parent, child, reference);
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

auto Document::move_children(NodeId from, NodeId to) -> bool {
    if (!contains(from) || !contains(to) ||
        node(from).kind == NodeKind::Text || node(to).kind == NodeKind::Text ||
        node(from).kind == NodeKind::DocumentType || node(to).kind == NodeKind::DocumentType)
        return false;
    if (host_including_contains(from, to))
        return false;
    auto &children = nodes_[usize(from)].children;
    if (node(to).kind != NodeKind::Document)
        for (auto child : children)
            if (node(child).kind == NodeKind::DocumentType)
                return false;
    auto &destination = nodes_[usize(to)].children;
    destination.reserve(children.len());
    for (auto child : children) {
        adopt(child, node(to).document);
        nodes_[usize(child)].parent = to;
        destination.push(NodeId(child));
    }
    children.clear();
    return true;
}

auto Document::append_element(NodeId parent, ref<str> name, ContentRole role) -> NodeId {
    return append(parent, { .kind = NodeKind::Element, .name = String::make(name), .role = role });
}

auto Document::append_text(NodeId parent, ref<str> text) -> NodeId {
    return append(parent, { .kind = NodeKind::Text, .text = String::make(text) });
}

auto Document::append_text_data(NodeId text, ref<str> value) -> bool {
    if (usize(text) >= nodes_.len() || node(text).kind != NodeKind::Text)
        return false;
    nodes_[usize(text)].text.push_str(value);
    return true;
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

auto is_option(const Node &node) -> bool {
    return node.kind == NodeKind::Element && node.name.as_str() == "option"_str;
}
} // namespace

auto Document::control_kind(NodeId id) const -> ControlKind {
    if (usize(id) >= nodes_.len())
        return ControlKind::None;
    const auto &target = node(id);
    if (target.role == ContentRole::Select)
        return ControlKind::Select;
    if (target.role == ContentRole::TextInput) {
        const auto type = attribute(id, "type"_str).unwrap_or(""_str);
        if (names_equal(type, "checkbox"_str))
            return ControlKind::Checkbox;
        if (names_equal(type, "hidden"_str))
            return ControlKind::Hidden;
        if (names_equal(type, "button"_str) || names_equal(type, "submit"_str) || names_equal(type, "reset"_str))
            return ControlKind::Button;
        return ControlKind::Text;
    }
    return target.kind == NodeKind::Element && target.name.as_str() == "button"_str ? ControlKind::Button : ControlKind::None;
}

auto Document::control_disabled(NodeId id) const -> bool {
    if (usize(id) >= nodes_.len())
        return false;
    if (attribute(id, "disabled"_str))
        return true;
    if (is_option(node(id))) {
        for (auto parent = node(id).parent; parent != no_node; parent = node(parent).parent) {
            if (node(parent).name.as_str() == "optgroup"_str)
                return attribute(parent, "disabled"_str).is_some();
            if (node(parent).role == ContentRole::Select)
                break;
        }
        return false;
    }
    for (auto child = id; node(child).parent != no_node; child = node(child).parent) {
        const auto parent = node(child).parent;
        if (node(parent).name.as_str() != "fieldset"_str || !attribute(parent, "disabled"_str))
            continue;
        auto legend = no_node;
        for (auto item : node(parent).children) {
            if (node(item).name.as_str() == "legend"_str) {
                legend = item;
                break;
            }
        }
        if (child != legend)
            return true;
    }
    return false;
}

auto Document::control_checked(NodeId id) const -> bool {
    const auto &current = node(id).control_checked;
    return current ? *current : attribute(id, "checked"_str).is_some();
}

void Document::set_control_checked(NodeId id, bool checked) {
    nodes_[usize(id)].control_checked = Some(bool(checked));
}

auto Document::option_select(NodeId option) const -> NodeId {
    if (usize(option) >= nodes_.len() || !is_option(node(option)))
        return no_node;
    for (auto parent = node(option).parent; parent != no_node; parent = node(parent).parent) {
        if (node(parent).role == ContentRole::Select)
            return parent;
        if (is_option(node(parent)) || node(parent).name.as_str() == "datalist"_str)
            break;
    }
    return no_node;
}

auto Document::select_options(NodeId id) const -> Vec<NodeId> {
    Vec<NodeId> result;
    if (control_kind(id) != ControlKind::Select)
        return result;
    auto cursor = subtree(id);
    while (auto item = cursor.next())
        if (option_select(*item) == id)
            result.push(NodeId(*item));
    return result;
}

auto Document::selected_option(NodeId id) const -> NodeId {
    if (control_kind(id) != ControlKind::Select)
        return no_node;
    const auto &current = node(id).control_selection;
    if (current && (*current == no_node || option_select(*current) == id))
        return *current;
    auto selected = no_node;
    auto first = no_node;
    const bool multiple = attribute(id, "multiple"_str).is_some();
    for (auto item : select_options(id)) {
        if (attribute(item, "selected"_str)) {
            if (multiple)
                return item;
            selected = item;
        }
        if (first == no_node && !control_disabled(item))
            first = item;
    }
    return (selected != no_node || multiple) ? selected : first;
}

auto Document::set_selected_option(NodeId id, NodeId option) -> bool {
    if (control_kind(id) != ControlKind::Select || (option != no_node && option_select(option) != id))
        return false;
    nodes_[usize(id)].control_selection = Some(NodeId(option));
    return true;
}

auto Document::option_label(NodeId option) const -> ref<str> {
    const auto label = attribute(option, "label"_str);
    return label && !(*label)->is_empty() ? *label : option_text(*this, option);
}

auto Document::control_value(NodeId id) const -> ref<str> {
    const auto &target = node(id);
    if (target.role == ContentRole::Select) {
        const auto option = selected_option(id);
        return option == no_node ? ""_str : control_value(option);
    }
    if (target.control_value)
        return target.control_value->as_str();
    if (auto value = attribute(id, "value"_str))
        return *value;
    if (is_option(target))
        return option_text(*this, id);
    return control_kind(id) == ControlKind::Checkbox ? "on"_str : ""_str;
}

auto Document::control_text(NodeId id) const -> ref<str> {
    if (node(id).role == ContentRole::Select) {
        const auto option = selected_option(id);
        return option == no_node ? ""_str : option_label(option);
    }
    if (control_kind(id) == ControlKind::Checkbox)
        return ""_str;
    const auto value = control_value(id);
    return value->is_empty() ? attribute(id, "placeholder"_str).unwrap_or(""_str) : value;
}

void Document::set_control_value(NodeId id, ref<str> value) {
    if (node(id).role == ContentRole::Select) {
        for (auto option : select_options(id)) {
            if (control_value(option) == value) {
                set_selected_option(id, option);
                return;
            }
        }
        set_selected_option(id, no_node);
        return;
    }
    String text;
    if (control_kind(id) == ControlKind::Text) {
        const auto bytes = value->as_bytes();
        usize start {};
        for (usize i {}; i < bytes.len(); ++i) {
            if (bytes[i] != u8('\n') && bytes[i] != u8('\r'))
                continue;
            text.push_str(value[Range<usize> { start, i }]);
            start = i + usize(1);
        }
        text.push_str(value[Range<usize> { start, bytes.len() }]);
    } else {
        text = String::make(value);
    }
    nodes_[usize(id)].control_value = Some(rstd::move(text));
}

void Document::set_hint(NodeId node, ref<str> css) { nodes_[usize(node)].hint = String::make(css); }
void Document::set_link(NodeId node, ref<str> target) { nodes_[usize(node)].link = String::make(target); }
void Document::set_resource(NodeId node, ref<str> source) {
    nodes_[usize(node)].resource = String::make(source);
    nodes_[usize(node)].local_image = None();
}
void Document::set_local_image(NodeId node, Size intrinsic) {
    nodes_[usize(node)].resource = String {};
    nodes_[usize(node)].local_image = Some(intrinsic);
}
void Document::set_list_start(NodeId node, int start) { nodes_[usize(node)].list_start = start; }
void Document::set_list_value(NodeId node, int value) { set_list_value(node, Some(value)); }
void Document::set_list_value(NodeId node, Option<int> value) { nodes_[usize(node)].list_value = value; }
void Document::set_table_span(NodeId node, Index columns, Index rows) {
    auto &target = nodes_[usize(node)];
    target.column_span = columns;
    target.row_span = rows;
}
} // namespace veccss
