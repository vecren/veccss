module veccss;
import rstd;
import :model;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
void Document::set_form_associated(NodeId id, bool associated) {
    nodes_[usize(id)].form_associated = associated;
    hover_path_.clear();
}

namespace {
auto listed_control(const Node &node) -> bool {
    if (!node.is_html())
        return false;
    const auto name = node.name.as_str();
    return node.form_associated || name == "button"_str || name == "fieldset"_str || name == "input"_str || name == "object"_str ||
           name == "output"_str || name == "select"_str || name == "textarea"_str;
}

auto in_datalist(const Document &tree, NodeId id) -> bool {
    for (auto p = tree.node(id).parent; p != no_node; p = tree.node(p).parent)
        if (tree.node(p).is_html() && tree.node(p).name.as_str() == "datalist"_str)
            return true;
    return false;
}

auto image_button(const Document &tree, NodeId id) -> bool {
    return tree.node(id).role == ContentRole::TextInput &&
           tree.names_equal(tree.unqualified_attribute(id, "type"_str).unwrap_or(""_str), "image"_str);
}

auto form_by_id(const Document &tree, NodeId root, ref<str> name) -> NodeId {
    const auto id = tree.element_by_id(root, name, true);
    return id != no_node && tree.node(id).is_html() && tree.node(id).name.as_str() == "form"_str ? id : no_node;
}

auto resolve_form(const Document &tree, NodeId id, const auto &lookup) -> NodeId {
    if (!tree.contains(id) || !listed_control(tree.node(id)))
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

auto Document::label_control(NodeId id) const -> NodeId {
    if (!contains(id) || !node(id).is_html() || node(id).name.as_str() != "label"_str)
        return no_node;
    const auto labelable = [&](NodeId candidate) {
        if (candidate == no_node || !node(candidate).is_html())
            return false;
        const auto kind = control_kind(candidate);
        const auto name = node(candidate).name.as_str();
        return (kind != ControlKind::None && kind != ControlKind::Hidden) || node(candidate).form_associated ||
               name == "meter"_str || name == "output"_str || name == "progress"_str;
    };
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
            if (listed_control(node(*id)))
                result.push(NodeId(*id));
    } else {
        for (auto id : form_controls(container))
            if (!image_button(*this, id))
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
    return !names_equal(type, "button"_str) && !names_equal(type, "reset"_str);
}

auto Document::will_validate(NodeId id) const -> bool {
    const auto kind = control_kind(id);
    if (kind == ControlKind::None || kind == ControlKind::Hidden || control_disabled(id) || in_datalist(*this, id))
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

auto Document::validity(NodeId id) const -> Option<bool> {
    if (!contains(id) || !node(id).is_html())
        return None();
    const auto name = node(id).name.as_str();
    if (name == "form"_str || name == "fieldset"_str) {
        const auto controls = name == "form"_str ? form_controls(id) : form_elements(id);
        for (auto child : controls)
            if (will_validate(child) && (node(child).custom_validity || value_missing(child)))
                return Some(false);
        return Some(true);
    }
    if (!will_validate(id))
        return None();
    return Some(!node(id).custom_validity && !value_missing(id));
}

void Document::set_custom_validity(NodeId id, ref<str> message) {
    auto &text = nodes_[usize(id)].custom_validity;
    if (message->is_empty())
        text = None();
    else
        text = Some(Box<String>::make(String::make(message)));
}

auto Document::form_entries(NodeId form, NodeId submitter) const -> Result<Vec<FormEntry>, Error> {
    if (submitter != no_node && (!submit_button(submitter) || form_owner(submitter) != form))
        return Err(Error::InvalidInput);
    Vec<FormEntry> entries;
    usize bytes {};
    auto append = [&](ref<str> key, ref<str> value, bool file = false) {
        bytes += key->len() + value->len();
        if (bytes > usize(16 * 1024 * 1024))
            return false;
        entries.push({ String::make(key), String::make(value), file });
        return true;
    };
    for (auto id : form_controls(form)) {
        const auto kind = control_kind(id);
        if (kind == ControlKind::None || control_disabled(id) || in_datalist(*this, id) ||
            (kind == ControlKind::Button && id != submitter) ||
            ((kind == ControlKind::Radio || kind == ControlKind::Checkbox) && !control_checked(id)))
            continue;
        const auto name = unqualified_attribute(id, "name"_str).unwrap_or(""_str);
        if (image_button(*this, id)) {
            for (auto axis : { "x"_str, "y"_str }) {
                auto key = String::make(name);
                if (!key.is_empty())
                    key.push_ascii('.');
                key.push_str(axis);
                if (!append(key.as_str(), "0"_str))
                    return Err(Error::Limit);
            }
            continue;
        }
        if (name->is_empty())
            continue;
        if (kind == ControlKind::Select) {
            if (!unqualified_attribute(id, "multiple"_str) || node(id).control_selection) {
                const auto option = selected_option(id);
                if (option != no_node && !control_disabled(option) && !append(name, control_value(option)))
                    return Err(Error::Limit);
            } else {
                for (auto option : select_options(id))
                    if (option_selected(option) && !control_disabled(option) && !append(name, control_value(option)))
                        return Err(Error::Limit);
            }
            continue;
        }
        const auto type = unqualified_attribute(id, "type"_str).unwrap_or(""_str);
        const bool file = node(id).role == ContentRole::TextInput && names_equal(type, "file"_str);
        const bool charset = kind == ControlKind::Hidden && names_equal(name, "_charset_"_str);
        if (!append(name, charset ? "UTF-8"_str : control_value(id), file))
            return Err(Error::Limit);
        if (kind == ControlKind::Text) {
            auto dir = unqualified_attribute(id, "dirname"_str);
            if (!dir || (*dir)->is_empty())
                continue;
            auto direction = "ltr"_str;
            for (auto parent = id; parent != no_node; parent = node(parent).parent) {
                const auto attr = unqualified_attribute(parent, "dir"_str).unwrap_or(""_str);
                if (names_equal(attr, "rtl"_str) || names_equal(attr, "ltr"_str)) {
                    direction = names_equal(attr, "rtl"_str) ? "rtl"_str : "ltr"_str;
                    break;
                }
            }
            if (!append(*dir, direction))
                return Err(Error::Limit);
        }
    }
    return Ok(rstd::move(entries));
}
} // namespace veccss
