module veccss;
import rstd;
import :model;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
namespace {
auto listed_control(const Document &tree, NodeId id) -> bool {
    const auto &node = tree.node(id);
    if (!node.is_html())
        return false;
    const auto name = node.name.as_str();
#if LITO_FEAT_INTERACTIVE_CONTROLS
    if (tree.form_associated(id))
        return true;
#endif
    return name == "button"_str || name == "fieldset"_str || name == "input"_str || name == "object"_str ||
           name == "output"_str || name == "select"_str || name == "textarea"_str;
}

auto form_by_id(const Document &tree, NodeId root, ref<str> name) -> NodeId {
    const auto id = tree.element_by_id(root, name, true);
    return id != no_node && tree.node(id).is_html() && tree.node(id).name.as_str() == "form"_str ? id : no_node;
}

auto resolve_form(const Document &tree, NodeId id, const auto &lookup) -> NodeId {
    if (!tree.contains(id) || !listed_control(tree, id))
        return no_node;
    if (auto form = tree.unqualified_attribute(id, "form"_str);
        form && tree.node(tree.tree_root(id, true)).kind == NodeKind::Document)
        return lookup(*form);
    for (auto p = tree.node(id).parent; p != no_node; p = tree.node(p).parent)
        if (tree.node(p).is_html() && tree.node(p).name.as_str() == "form"_str)
            return p;
    return no_node;
}
} // namespace

auto Document::in_datalist(NodeId id) const -> bool {
    for (auto p = node(id).parent; p != no_node; p = node(p).parent)
        if (node(p).is_html() && node(p).name.as_str() == "datalist"_str)
            return true;
    return false;
}

auto Document::image_button(NodeId id) const -> bool {
    return node(id).role == ContentRole::TextInput &&
           names_equal(unqualified_attribute(id, "type"_str).unwrap_or(""_str), "image"_str);
}

auto Document::labelable(NodeId id) const -> bool {
    if (!contains(id) || !node(id).is_html())
        return false;
#if LITO_FEAT_INTERACTIVE_CONTROLS
    if (form_associated(id))
        return true;
#endif
    const auto kind = control_kind(id);
    const auto name = node(id).name.as_str();
    return (kind != ControlKind::None && kind != ControlKind::Hidden) ||
           name == "meter"_str || name == "output"_str || name == "progress"_str;
}

auto Document::label_control(NodeId id) const -> NodeId {
    if (!contains(id) || !node(id).is_html() || node(id).name.as_str() != "label"_str)
        return no_node;
    if (auto name = unqualified_attribute(id, "for"_str)) {
        const auto target = element_by_id(tree_root(id), *name, true);
        return labelable(target) ? target : no_node;
    }
    auto cursor = subtree(id);
    while (auto child = cursor.next())
        if (labelable(*child))
            return *child;
    return no_node;
}

auto Document::control_labels(NodeId id) const -> Vec<NodeId> {
    Vec<NodeId> result;
    if (!labelable(id))
        return result;
    auto cursor = subtree(tree_root(id));
    while (auto item = cursor.next())
        if (label_control(*item) == id)
            result.push(NodeId(*item));
    return result;
}

auto Document::form_owner(NodeId id) const -> NodeId {
    return resolve_form(*this, id, [&](ref<str> name) {
        return form_by_id(*this, tree_root(id), name);
    });
}

auto Document::form_controls(NodeId form) const -> Vec<NodeId> {
    Vec<NodeId> result;
    if (!contains(form) || !node(form).is_html() || node(form).name.as_str() != "form"_str)
        return result;
    const auto root = tree_root(form);
    const auto name = unqualified_attribute(form, "id"_str).unwrap_or(""_str);
    Option<NodeId> first;
    auto lookup = [&](ref<str> target) {
        if (target != name)
            return no_node;
        if (!first)
            first = Some(form_by_id(*this, root, name));
        return *first;
    };
    auto cursor = subtree(root);
    while (auto item = cursor.next())
        if (resolve_form(*this, *item, lookup) == form)
            result.push(NodeId(*item));
    return result;
}

auto Document::form_elements(NodeId container) const -> Vec<NodeId> {
    Vec<NodeId> result;
    if (!contains(container) || !node(container).is_html())
        return result;
    if (node(container).name.as_str() == "fieldset"_str) {
        auto cursor = subtree(container);
        cursor.next();
        while (auto id = cursor.next())
            if (listed_control(*this, *id))
                result.push(NodeId(*id));
    } else {
        for (auto id : form_controls(container))
            if (!image_button(id))
                result.push(NodeId(id));
    }
    return result;
}

auto Document::submit_button(NodeId id) const -> bool {
    if (control_kind(id) != ControlKind::Button)
        return false;
    const auto type = unqualified_attribute(id, "type"_str).unwrap_or(""_str);
    if (node(id).role == ContentRole::TextInput)
        return names_equal(type, "submit"_str) || names_equal(type, "image"_str);
    if (names_equal(type, "submit"_str))
        return true;
    const auto parent = node(id).parent;
    return !names_equal(type, "button"_str) && !names_equal(type, "reset"_str) &&
           !unqualified_attribute(id, "command"_str) && !unqualified_attribute(id, "commandfor"_str) &&
           (parent == no_node || node(parent).role != ContentRole::Select);
}

auto Document::will_validate(NodeId id) const -> bool {
    const auto kind = control_kind(id);
    if (kind == ControlKind::None || kind == ControlKind::Hidden || control_disabled(id) || in_datalist(id))
        return false;
    if (kind == ControlKind::Button)
        return submit_button(id);
    return kind != ControlKind::Text || !unqualified_attribute(id, "readonly"_str);
}

auto Document::value_missing(NodeId id) const -> bool {
    const auto kind = control_kind(id);
    if (kind == ControlKind::Radio) {
        bool required {};
        for (auto peer : radio_group(id)) {
            if (control_checked(peer))
                return false;
            required |= unqualified_attribute(peer, "required"_str).is_some();
        }
        return required;
    }
    if (!unqualified_attribute(id, "required"_str))
        return false;
    if (kind == ControlKind::Checkbox)
        return !control_checked(id) && !control_disabled(id);
    if (kind == ControlKind::Select) {
        const auto selected = selected_option(id);
        if (selected == no_node)
            return true;
        if (unqualified_attribute(id, "multiple"_str) || select_size(id) > 1 || node(selected).parent != id)
            return false;
        const auto options = select_options(id);
        return !options.is_empty() && options[usize()] == selected && control_value(selected)->is_empty();
    }
    if (kind != ControlKind::Text || !will_validate(id))
        return false;
    const auto type = unqualified_attribute(id, "type"_str).unwrap_or(""_str);
    return !names_equal(type, "color"_str) && !names_equal(type, "range"_str) && control_value(id)->is_empty();
}

auto Document::type_mismatch(NodeId id) const -> bool {
    if (node(id).role != ContentRole::TextInput || input_type(id).name != "email"_str)
        return false;
    const auto bytes = control_value(id)->as_bytes();
    if (bytes.is_empty())
        return false;
    const bool multiple = unqualified_attribute(id, "multiple"_str).is_some();
    const auto local_char = [](u8 c) {
        if (rstd::ascii::is_alnum(c))
            return true;
        for (auto allowed : ".!#$%&'*+-/=?^_`{|}~"_str->as_bytes())
            if (allowed == c)
                return true;
        return false;
    };
    usize start {};
    for (;;) {
        auto pos = start;
        while (pos < bytes.len() && bytes[pos] != u8('@')) {
            if (!local_char(bytes[pos]))
                return true;
            ++pos;
        }
        if (pos == start || pos == bytes.len())
            return true;
        ++pos;
        for (;;) {
            const auto first = pos;
            while (pos < bytes.len() && (rstd::ascii::is_alnum(bytes[pos]) || bytes[pos] == u8('-')))
                ++pos;
            if (first == pos || pos - first > usize(63) || bytes[first] == u8('-') || bytes[pos - usize(1)] == u8('-'))
                return true;
            if (pos == bytes.len())
                return false;
            const auto separator = bytes[pos++];
            if (multiple && separator == u8(','))
                break;
            if (separator != u8('.'))
                return true;
        }
        start = pos;
    }
}

auto Document::validity(NodeId id) const -> Option<bool> {
    if (!contains(id) || !node(id).is_html())
        return None();
    auto invalid = [&](NodeId item) {
#if LITO_FEAT_INTERACTIVE_CONTROLS
        if (!custom_validity(item)->is_empty())
            return true;
#endif
        return value_missing(item) || type_mismatch(item);
    };
    const auto name = node(id).name.as_str();
    if (name == "form"_str || name == "fieldset"_str) {
        const auto controls = name == "form"_str ? form_controls(id) : form_elements(id);
        for (auto child : controls)
            if (will_validate(child) && invalid(child))
                return Some(false);
        return Some(true);
    }
    if (!will_validate(id))
        return None();
    return Some(!invalid(id));
}

} // namespace veccss
