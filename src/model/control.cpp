module veccss;
import rstd;
import :model;
import :ascii;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
namespace {
auto normalized_lines(ref<str> value, bool multiline) -> String {
    String text;
    const auto bytes = value->as_bytes();
    usize start {};
    for (usize i {}; i < bytes.len(); ++i) {
        if (bytes[i] != u8('\n') && bytes[i] != u8('\r'))
            continue;
        text.push_str(value[Range<usize> { start, i }]);
        if (multiline) {
            text.push(U'\n');
            if (bytes[i] == u8('\r') && i + usize(1) < bytes.len() && bytes[i + usize(1)] == u8('\n'))
                ++i;
        }
        start = i + usize(1);
    }
    text.push_str(value[Range<usize> { start, bytes.len() }]);
    return text;
}

auto progress_number(ref<str> value, Scalar fallback) -> Scalar {
    const auto text = value.trim_ascii();
    const auto bytes = text->as_bytes();
    usize cursor {};
    auto take = [&](char c) {
        if (cursor == bytes.len() || bytes[cursor] != u8(c))
            return false;
        ++cursor;
        return true;
    };
    auto digits = [&] {
        const auto start = cursor;
        while (cursor < bytes.len() && bytes[cursor] >= u8('0') && bytes[cursor] <= u8('9'))
            ++cursor;
        return cursor != start;
    };
    take('+');
    const bool integer = digits();
    const bool fraction = take('.') && digits();
    if (!integer && !fraction)
        return fallback;
    const auto exponent = cursor;
    if (take('e') || take('E')) {
        if (!take('+'))
            take('-');
        if (!digits())
            cursor = exponent;
    }
    auto number = rstd::from_str<f64>(text[Range<usize> { {}, cursor }]);
    if (!number)
        return fallback;
    const auto result = number.unwrap();
    return result.is_finite() && result.to_primitive() > 0 ? result.to_primitive() : fallback;
}

} // namespace

auto Document::is_option(const Node &node) -> bool {
    return node.is_html() && node.name.as_str() == "option"_str;
}

auto Document::control_kind(NodeId id) const -> ControlKind {
    if (usize(id) >= nodes_.len())
        return ControlKind::None;
    const auto &target = node(id);
    if (target.role == ContentRole::TextArea)
        return ControlKind::Text;
    if (target.role == ContentRole::Select)
        return ControlKind::Select;
    if (target.role == ContentRole::TextInput) {
        const auto type = unqualified_attribute(id, "type"_str).unwrap_or(""_str);
        if (names_equal(type, "checkbox"_str))
            return ControlKind::Checkbox;
        if (names_equal(type, "radio"_str))
            return ControlKind::Radio;
        if (names_equal(type, "hidden"_str))
            return ControlKind::Hidden;
        if (names_equal(type, "button"_str) || names_equal(type, "submit"_str) || names_equal(type, "reset"_str) ||
            names_equal(type, "image"_str))
            return ControlKind::Button;
        return ControlKind::Text;
    }
    return target.is_html() && target.name.as_str() == "button"_str ? ControlKind::Button : ControlKind::None;
}

auto Document::is_password(NodeId id) const -> bool {
    return node(id).role == ContentRole::TextInput &&
           names_equal(unqualified_attribute(id, "type"_str).unwrap_or(""_str), "password"_str);
}

auto Document::supports_selection_type(ref<str> type) const -> bool {
    for (auto excluded : { "hidden"_str, "email"_str, "date"_str, "month"_str, "week"_str, "time"_str, "datetime-local"_str, "number"_str, "range"_str, "color"_str, "checkbox"_str, "radio"_str, "file"_str, "submit"_str, "image"_str, "reset"_str, "button"_str })
        if (names_equal(type, excluded))
            return false;
    return true;
}

auto Document::supports_text_selection(NodeId id) const -> bool {
    return node(id).role == ContentRole::TextArea ||
           (node(id).role == ContentRole::TextInput && supports_selection_type(unqualified_attribute(id, "type"_str).unwrap_or(""_str)));
}

auto Document::control_disabled(NodeId id) const -> bool {
    if (usize(id) >= nodes_.len())
        return false;
    if (unqualified_attribute(id, "disabled"_str))
        return true;
    if (is_option(node(id))) {
        for (auto parent = node(id).parent; parent != no_node; parent = node(parent).parent) {
            if (node(parent).is_html() && node(parent).name.as_str() == "optgroup"_str)
                return unqualified_attribute(parent, "disabled"_str).is_some();
            if (node(parent).role == ContentRole::Select)
                break;
        }
        return false;
    }
    for (auto child = id; node(child).parent != no_node; child = node(child).parent) {
        const auto parent = node(child).parent;
        if (!node(parent).is_html() || node(parent).name.as_str() != "fieldset"_str || !unqualified_attribute(parent, "disabled"_str))
            continue;
        auto legend = no_node;
        for (auto item : node(parent).children) {
            if (node(item).is_html() && node(item).name.as_str() == "legend"_str) {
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
    return current ? *current : unqualified_attribute(id, "checked"_str).is_some();
}

void Document::update_text_controls(NodeId id) {
    if (!option_texts_.is_empty()) {
        for (auto p = id; p != no_node; p = node(p).parent)
            if (is_option(node(p)))
                option_texts_.remove(p);
    }
    if (id == no_node || node(id).role != ContentRole::TextArea)
        return;
    String text;
    for (auto child : node(id).children)
        if (node(child).is_text())
            text.push_str(node(child).text.as_str());
    auto &field = nodes_[usize(id)];
    field.text = normalized_lines(text.as_str(), true);
    if (!field.control_value)
        set_text_selection(id, field.text_selection.directed(), field.text_selection.backward);
}

void Document::reset_control(NodeId id) {
    auto &item = nodes_[usize(id)];
    item.control_value = None();
    if (control_kind(id) == ControlKind::Text)
        set_text_selection(id, item.text_selection.directed(), item.text_selection.backward);
    item.control_checked = None();
    item.dirty_checked = false;
    item.control_selection = None();
    reconcile_radio(id);
}

auto Document::radio_group(NodeId id) const -> Vec<NodeId> {
    Vec<NodeId> result;
    if (control_kind(id) != ControlKind::Radio)
        return result;
    const auto name = unqualified_attribute(id, "name"_str).unwrap_or(""_str);
    if (name->is_empty()) {
        result.push(NodeId(id));
        return result;
    }
    const auto form = form_owner(id);
    auto cursor = subtree(tree_root(id));
    while (auto item = cursor.next()) {
        if (control_kind(*item) == ControlKind::Radio && unqualified_attribute(*item, "name"_str).unwrap_or(""_str) == name &&
            form_owner(*item) == form)
            result.push(NodeId(*item));
    }
    return result;
}

void Document::attribute_changed(NodeId id, ref<str> name, ref<str> previous) {
    hover_path_.clear();
    if (!slots_.is_empty() && (names_equal(id, name, "slot"_str) ||
                               (slots_.contains_key(id) && names_equal(id, name, "name"_str))))
        slots_dirty_ = true;
    auto &item = nodes_[usize(id)];
    if (item.role == ContentRole::Progress && (names_equal(id, name, "max"_str) || names_equal(id, name, "value"_str))) {
        if (!item.progress_state)
            item.progress_state = Some(Box<Progress>::make());
        auto &progress = **item.progress_state;
        if (names_equal(id, name, "max"_str))
            progress.maximum = progress_number(unqualified_attribute(id, "max"_str).unwrap_or(""_str), 1);
        else if (const auto value = unqualified_attribute(id, "value"_str))
            progress.amount = Some(progress_number(*value, 0));
        else
            progress.amount = None();
    }
    if (item.force_async && names_equal(id, name, "async"_str) && attribute(id, "async"_str))
        item.force_async = false;
    if (is_option(item) && names_equal(name, "selected"_str)) {
        if (const auto owner = option_select(id); owner != no_node) {
            auto &selection = nodes_[usize(owner)].control_selection;
            if (attribute(id, "selected"_str) && !attribute(owner, "multiple"_str)) {
                selection = Some(NodeId(id));
                selection_changed_ = true;
            } else if (selection && *selection == id) {
                selection = None();
            }
        }
    }
    if (item.role != ContentRole::TextInput)
        return;
    if (names_equal(name, "type"_str)) {
        const auto type = unqualified_attribute(id, "type"_str).unwrap_or(""_str);
        if (names_equal(type, "url"_str) && !names_equal(previous, type) && item.control_value)
            item.control_value = Some(String::make(item.control_value->as_str().trim_ascii()));
        if (!supports_selection_type(previous) && supports_selection_type(type))
            item.text_selection = {};
        else
            set_text_selection(id, item.text_selection.directed(), item.text_selection.backward);
    } else if (names_equal(name, "value"_str) && !item.control_value) {
        set_text_selection(id, item.text_selection.directed(), item.text_selection.backward);
    }
    if (names_equal(name, "checked"_str)) {
        if (item.dirty_checked)
            return;
        item.control_checked = None();
    } else if (!names_equal(name, "name"_str) && !names_equal(name, "type"_str) && !names_equal(name, "form"_str)) {
        return;
    }
    reconcile_radio(id);
}

void Document::reconcile_radio(NodeId id) {
    if (control_kind(id) != ControlKind::Radio || !control_checked(id))
        return;
    ++radio_revision_;
    for (auto peer : radio_group(id))
        if (peer != id && control_checked(peer))
            nodes_[usize(peer)].control_checked = Some(false);
}

void Document::options_removed(NodeId parent, NodeId child) {
    if (!selection_changed_)
        return;
    const auto owner = containing_select(parent);
    if (owner == no_node)
        return;
    auto &current = nodes_[usize(owner)].control_selection;
    if (!current)
        return;
    if (*current != no_node) {
        if (host_including_contains(child, *current))
            current = None();
        return;
    }
    auto cursor = subtree(child);
    while (auto item = cursor.next())
        if (option_select(*item) == owner) {
            current = None();
            return;
        }
}

void Document::reconcile_inserted(NodeId id) {
    if (!radio_revision_ && !selection_changed_)
        return;
    auto cursor = subtree(id);
    while (auto item = cursor.next()) {
        if (radio_revision_)
            reconcile_radio(*item);
        if (!selection_changed_ || !is_option(node(*item)))
            continue;
        const auto owner = option_select(*item);
        if (owner == no_node || owner == id || host_including_contains(id, owner))
            continue;
        auto &current = nodes_[usize(owner)].control_selection;
        if (auto selected = nodes_[usize(*item)].detached_selected.take()) {
            if (*selected)
                current = Some(NodeId(*item));
            continue;
        }
        if (current && (*current == no_node || attribute(*item, "selected"_str)))
            current = None();
    }
}

void Document::set_control_checked(NodeId id, bool checked, bool dirty) {
    auto &item = nodes_[usize(id)];
    item.control_checked = Some(bool(checked));
    item.dirty_checked = dirty;
    if (checked)
        reconcile_radio(id);
}

auto Document::containing_select(NodeId id) const -> NodeId {
    for (; id != no_node; id = node(id).parent)
        if (node(id).role == ContentRole::Select)
            return id;
    return no_node;
}

auto Document::selected_content_select(NodeId id) const -> NodeId {
    if (!contains(id) || !node(id).is_html() || node(id).name.as_str() != "selectedcontent"_str)
        return no_node;
    auto owner = no_node;
    for (auto parent = node(id).parent; parent != no_node; parent = node(parent).parent) {
        const auto &item = node(parent);
        if (!item.is_html())
            continue;
        if (item.name.as_str() == "option"_str || item.name.as_str() == "selectedcontent"_str)
            return no_node;
        if (item.role == ContentRole::Select) {
            if (owner != no_node)
                return no_node;
            owner = parent;
        }
    }
    return owner;
}

auto Document::option_select(NodeId option) const -> NodeId {
    if (!contains(option) || !is_option(node(option)))
        return no_node;
    bool grouped {};
    for (auto parent = node(option).parent; parent != no_node; parent = node(parent).parent) {
        const auto &item = node(parent);
        if (item.role == ContentRole::Select)
            return parent;
        if (!item.is_html())
            continue;
        const auto name = item.name.as_str();
        if (name == "option"_str || name == "datalist"_str || name == "selectedcontent"_str)
            return no_node;
        if (name == "optgroup"_str && rstd::exchange(grouped, true))
            return no_node;
    }
    return no_node;
}

namespace {
auto control_dimension(Option<ref<str>> attribute, unsigned fallback) -> unsigned {
    const auto bytes = attribute.unwrap_or(""_str)->as_bytes();
    usize i {};
    while (i < bytes.len() && ascii::space(bytes[i]))
        ++i;
    if (i < bytes.len() && bytes[i] == u8('+'))
        ++i;
    unsigned value {};
    while (i < bytes.len() && bytes[i] >= u8('0') && bytes[i] <= u8('9')) {
        const unsigned digit = (bytes[i++] - u8('0')).to_primitive();
        if (value > 214748364u || (value == 214748364u && digit > 7))
            return fallback;
        value = value * 10 + digit;
    }
    return value ? value : fallback;
}
}

auto Document::select_size(NodeId id) const -> unsigned {
    return control_dimension(attribute(id, "size"_str), 0);
}

auto Document::text_columns(NodeId id) const -> unsigned {
    return control_dimension(attribute(id, node(id).role == ContentRole::TextArea ? "cols"_str : "size"_str), 20);
}

auto Document::text_rows(NodeId id) const -> unsigned {
    return node(id).role == ContentRole::TextArea ? control_dimension(attribute(id, "rows"_str), 2) : 1;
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
    return (selected != no_node || multiple || select_size(id) > 1) ? selected : first;
}

auto Document::set_selected_option(NodeId id, NodeId option) -> bool {
    if (control_kind(id) != ControlKind::Select || (option != no_node && option_select(option) != id))
        return false;
    selection_changed_ = true;
    nodes_[usize(id)].control_selection = Some(NodeId(option));
    return true;
}

auto Document::option_selected(NodeId option) const -> bool {
    if (!contains(option) || !is_option(node(option)))
        return false;
    const auto owner = option_select(option);
    if (owner != no_node) {
        if (!node(owner).control_selection && unqualified_attribute(owner, "multiple"_str))
            return unqualified_attribute(option, "selected"_str).is_some();
        return selected_option(owner) == option;
    }
    if (const auto &selected = node(option).detached_selected)
        return *selected;
    return attribute(option, "selected"_str).is_some();
}

auto Document::set_option_selected(NodeId option, bool selected) -> bool {
    if (!contains(option) || !is_option(node(option)))
        return false;
    const auto owner = option_select(option);
    if (owner == no_node) {
        nodes_[usize(option)].detached_selected = Some(bool(selected));
        selection_changed_ = true;
        return true;
    }
    if ((selected_option(owner) == option) == selected)
        return true;
    if (selected)
        return set_selected_option(owner, option);
    // Deselecting an option runs the select reset algorithm. selectedIndex = -1 does not.
    if (!attribute(owner, "multiple"_str) && select_size(owner) <= 1)
        for (auto item : select_options(owner))
            if (!control_disabled(item))
                return set_selected_option(owner, item);
    return set_selected_option(owner, no_node);
}

auto Document::option_text(NodeId option) const -> ref<str> {
    if (!contains(option) || !is_option(node(option)))
        return ""_str;
    if (auto cached = option_texts_.get(option))
        return (**cached)->as_str();
    String text;
    bool pending_space {};
    Vec<NodeId> stack;
    stack.push(NodeId(option));
    while (auto next = stack.pop()) {
        const auto &item = node(*next);
        if (item.kind == NodeKind::Element && (item.ns == Namespace::Html || item.ns == Namespace::Svg) &&
            item.name.as_str() == "script"_str)
            continue;
        if (!item.is_text()) {
            for (auto i = item.children.len(); i != usize();)
                stack.push(NodeId(item.children[--i]));
            continue;
        }
        const auto data = item.text.as_str();
        const auto bytes = data->as_bytes();
        for (usize i {}; i < bytes.len();) {
            if (ascii::space(bytes[i])) {
                pending_space = !text.is_empty();
                ++i;
                continue;
            }
            if (rstd::exchange(pending_space, false))
                text.push_ascii(' ');
            const auto start = i;
            while (i < bytes.len() && !ascii::space(bytes[i]))
                ++i;
            text.push_str(data[Range<usize> { start, i }]);
        }
    }
    option_texts_.insert(NodeId(option), Box<String>::make(rstd::move(text)));
    return (**option_texts_.get(option))->as_str();
}

auto Document::option_label(NodeId option) const -> ref<str> {
    const auto label = attribute(option, "label"_str);
    return label && !(*label)->is_empty() ? *label : option_text(option);
}

auto Document::control_value(NodeId id) const -> ref<str> {
    const auto &target = node(id);
    if (target.role == ContentRole::Select) {
        const auto option = selected_option(id);
        return option == no_node ? ""_str : control_value(option);
    }
    if (target.control_value)
        return target.control_value->as_str();
    if (target.role == ContentRole::TextArea)
        return target.text.as_str();
    if (auto value = unqualified_attribute(id, "value"_str)) {
        if (target.role == ContentRole::TextInput && names_equal(unqualified_attribute(id, "type"_str).unwrap_or(""_str), "url"_str))
            return value->trim_ascii();
        return *value;
    }
    if (is_option(target))
        return option_text(id);
    const auto kind = control_kind(id);
    return kind == ControlKind::Checkbox || kind == ControlKind::Radio ? "on"_str : ""_str;
}

auto Document::control_text(NodeId id) const -> ref<str> {
    if (node(id).role == ContentRole::Select) {
        const auto option = selected_option(id);
        return option == no_node ? ""_str : option_label(option);
    }
    const auto kind = control_kind(id);
    if (kind == ControlKind::Checkbox || kind == ControlKind::Radio)
        return ""_str;
    const auto value = control_value(id);
    return value->is_empty() ? attribute(id, "placeholder"_str).unwrap_or(""_str) : value;
}

auto Document::normalize_control_input(NodeId id, ref<str> value) const -> String {
    return control_kind(id) == ControlKind::Text ? normalized_lines(value, node(id).role == ContentRole::TextArea)
                                                 : String::make(value);
}

auto Document::set_control_value(NodeId id, ref<str> value, ControlValueSource source) -> bool {
    if (node(id).role == ContentRole::Select) {
        const auto previous = selected_option(id);
        for (auto option : select_options(id)) {
            if (control_value(option) == value) {
                set_selected_option(id, option);
                return previous != option;
            }
        }
        set_selected_option(id, no_node);
        return previous != no_node;
    }
    if (source == ControlValueSource::Script && node(id).role == ContentRole::TextInput &&
        names_equal(unqualified_attribute(id, "type"_str).unwrap_or(""_str), "url"_str))
        value = value.trim_ascii();
    auto next = normalize_control_input(id, value);
    const bool changed = next.as_str() != control_value(id);
    auto &field = nodes_[usize(id)];
    if (changed && control_kind(id) == ControlKind::Text) {
        const auto end = unsigned(next.len().to_primitive());
        field.text_selection = { end, end };
    }
    field.control_value = Some(rstd::move(next));
    return changed;
}

auto Document::set_text_selection(NodeId id, TextRange range, bool backward) -> bool {
    if (control_kind(id) != ControlKind::Text)
        return false;
    const auto value = control_value(id);
    auto clamp = [&](unsigned at) {
        auto pos = rstd::cmp::min(usize(at), value->len());
        while (!value->is_char_boundary(pos))
            --pos;
        return unsigned(pos.to_primitive());
    };
    auto &selection = nodes_[usize(id)].text_selection;
    const auto start = clamp(rstd::cmp::min(range.begin, range.end));
    const auto end = clamp(rstd::cmp::max(range.begin, range.end));
    const TextControlSelection next { start, end, backward || range.begin > range.end };
    if (selection == next)
        return false;
    selection = next;
    return true;
}
} // namespace veccss
