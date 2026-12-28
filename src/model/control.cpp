module veccss;
import rstd;
import :model;
import :ascii;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
namespace {
constexpr InputType input_types[] {
    { .name = "text"_str, .selectable = true },
    { .name = "search"_str, .selectable = true },
    { .name = "tel"_str, .selectable = true },
    { .name = "url"_str, .selectable = true },
    { .name = "password"_str, .selectable = true },
    { "email"_str },
    { "color"_str },
    { .name = "number"_str, .numeric = InputNumber::Number },
    { .name = "range"_str, .numeric = InputNumber::Range },
    { .name = "date"_str, .numeric = InputNumber::Date },
    { .name = "month"_str, .numeric = InputNumber::Month },
    { .name = "week"_str, .numeric = InputNumber::Week },
    { .name = "time"_str, .numeric = InputNumber::Time },
    { .name = "datetime-local"_str, .numeric = InputNumber::Local },
    { "checkbox"_str, ControlKind::Checkbox, InputValueMode::DefaultOn },
    { "radio"_str, ControlKind::Radio, InputValueMode::DefaultOn },
    { "hidden"_str, ControlKind::Hidden, InputValueMode::Default },
    { "submit"_str, ControlKind::Button, InputValueMode::Default },
    { "image"_str, ControlKind::Button, InputValueMode::Default },
    { "reset"_str, ControlKind::Button, InputValueMode::Default },
    { "button"_str, ControlKind::Button, InputValueMode::Default },
    { "file"_str, ControlKind::Text, InputValueMode::Filename },
};
} // namespace

auto Document::input_type(NodeId id) const -> const InputType & {
    const auto *type = control_state(id).input;
    return type ? *type : input_types[0];
}

auto Document::control_state(NodeId id) const -> const ControlState & {
    static const ControlState empty;
    if (controls_.is_empty())
        return empty;
    if (auto state = controls_.get(id))
        return ***state;
    return empty;
}

auto Document::edit_control(NodeId id) -> ControlState & {
    if (auto state = controls_.get_mut(id))
        return ***state;
    auto state = Box<ControlState>::make();
    auto &result = *state;
    controls_.insert(NodeId(id), rstd::move(state));
    return result;
}

void Document::copy_control_state(NodeId target, const Document &source, NodeId id) {
    if (source.controls_.is_empty() || !contains(target))
        return;
    const auto &from = source.control_state(id);
#if LITO_FEAT_INTERACTIVE_CONTROLS
    if (from.dirty_value && from.value)
        set_control_value(target, from.value->as_str());
    if (from.checked)
        set_control_checked(target, *from.checked, from.dirty_checked);
    if (from.indeterminate)
        set_control_indeterminate(target, true);
#else
    if (from.checked)
        edit_control(target).checked = Some(bool(*from.checked));
#endif
}

auto Document::normalized_lines(ref<str> value, bool multiline) -> String {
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

auto Document::parse_control_number(ref<str> value, bool strict) -> Option<double> {
    const auto text = strict ? value : value.trim_ascii();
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
    if (!take('-') && !strict)
        take('+');
    const bool integer = digits();
    const bool point = take('.');
    const bool fraction = point && digits();
    if ((!integer && !fraction) || (strict && point && !fraction))
        return None();
    const auto exponent = cursor;
    if (take('e') || take('E')) {
        if (!take('+'))
            take('-');
        if (!digits())
            cursor = exponent;
    }
    if (strict && cursor != bytes.len())
        return None();
    auto number = rstd::from_str<f64>(text[Range<usize> { {}, cursor }]);
    if (!number || !number->is_finite())
        return None();
    return Some(number->to_primitive());
}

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
    if (target.role == ContentRole::TextInput)
        return input_type(id).control;
    return target.is_html() && target.name.as_str() == "button"_str ? ControlKind::Button : ControlKind::None;
}

auto Document::is_password(NodeId id) const -> bool {
    return node(id).role == ContentRole::TextInput &&
           names_equal(unqualified_attribute(id, "type"_str).unwrap_or(""_str), "password"_str);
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
    const auto &current = control_state(id).checked;
    return current ? *current : unqualified_attribute(id, "checked"_str).is_some();
}

auto Document::control_indeterminate(NodeId id) const -> bool {
#if LITO_FEAT_INTERACTIVE_CONTROLS
    return control_state(id).indeterminate;
#else
    return false;
#endif
}

auto Document::matches_indeterminate(NodeId id) const -> bool {
    if (node(id).role == ContentRole::Progress)
        return !unqualified_attribute(id, "value"_str);
    const auto kind = control_kind(id);
    if (kind == ControlKind::Checkbox)
        return control_indeterminate(id) && !unqualified_attribute(id, "switch"_str);
    return kind == ControlKind::Radio && checked_radio(id) == no_node;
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
#if LITO_FEAT_INTERACTIVE_CONTROLS
    const auto &state = control_state(id);
    if (!state.value)
        set_text_selection(id, state.text_selection.directed(), state.text_selection.backward);
#endif
}

auto Document::radio_group(NodeId id) const -> Vec<NodeId> {
    return control_kind(id) == ControlKind::Radio ? radio_peers(id) : Vec<NodeId> {};
}

auto Document::checked_radio(NodeId id) const -> NodeId {
    for (auto peer : radio_group(id))
        if (control_checked(peer))
            return peer;
    return no_node;
}

auto Document::radio_peers(NodeId id) const -> Vec<NodeId> {
    Vec<NodeId> result;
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

void Document::attribute_changed(NodeId id, ref<str> name) {
    if (!associated_radios_.is_empty() && names_equal(id, name, "id"_str))
        refresh_radio_owners(no_node);
    hover_path_.clear();
    if (!slots_.is_empty() && (names_equal(id, name, "slot"_str) ||
                               (slots_.contains_key(id) && names_equal(id, name, "name"_str))))
        slots_dirty_ = true;
    auto &item = nodes_[usize(id)];
    if (item.subtree_iframes && item.is_iframe() && tree_root(id, true) == root()) {
        ++iframe_revision_;
        if (names_equal(id, name, "srcdoc"_str) ||
            (names_equal(id, name, "src"_str) && !unqualified_attribute(id, "srcdoc"_str))) {
            for (auto &frame : connected_iframes_)
                if (frame.element.id == id) {
                    frame.source_revision = iframe_revision_;
                    break;
                }
        }
    }
    if (item.role == ContentRole::Progress && (names_equal(id, name, "max"_str) || names_equal(id, name, "value"_str))) {
        if (!item.progress_state)
            item.progress_state = Some(Box<Progress>::make());
        auto &progress = **item.progress_state;
        const auto progress_number = [](ref<str> text, Scalar fallback) {
            const auto number = parse_control_number(text, false);
            return number && *number > 0 ? *number : fallback;
        };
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
            if (attribute(id, "selected"_str) && !attribute(owner, "multiple"_str)) {
                edit_control(owner).selected = Some(NodeId(id));
                selection_changed_ = true;
            } else if (const auto &selection = control_state(owner).selected; selection && *selection == id) {
                edit_control(owner).selected = None();
            }
        }
    }
    if (item.role != ContentRole::TextInput)
        return;
    const auto &previous = input_type(id);
    if (names_equal(name, "type"_str)) {
        name = "type"_str;
        const auto raw = unqualified_attribute(id, name).unwrap_or(""_str);
        const InputType *next = &input_types[0];
        for (const auto &type : input_types) {
            if (ascii::equal(raw, type.name)) {
                next = &type;
                break;
            }
        }
        if (next == &previous)
            return;
        edit_control(id).input = next;
    }
#if LITO_FEAT_INTERACTIVE_CONTROLS
    update_control_input(id, name, previous);
#endif
    if (names_equal(name, "checked"_str)) {
        const auto &state = control_state(id);
#if LITO_FEAT_INTERACTIVE_CONTROLS
        if (state.dirty_checked)
            return;
#endif
        if (state.checked)
            edit_control(id).checked = None();
    } else if (!names_equal(name, "name"_str) && !names_equal(name, "type"_str) && !names_equal(name, "form"_str)) {
        return;
    }
    reconcile_radio(id);
}

void Document::reconcile_radio(NodeId id) {
    if (control_kind(id) != ControlKind::Radio || !control_checked(id))
        return;
    if (unqualified_attribute(id, "form"_str)) {
        associated_radios_.retain([&](const RadioOwner &entry) {
            return entry.radio.id != id;
        });
        associated_radios_.push({ handle(id), handle(form_owner(id)) });
    }
    uncheck_radio_peers(id);
}

void Document::uncheck_radio_peers(NodeId id) {
    ++radio_revision_;
    for (auto peer : radio_group(id))
        if (peer != id && control_checked(peer))
            edit_control(peer).checked = Some(false);
}

void Document::refresh_radio_owners(NodeId changed) {
    if (changed != no_node && node(changed).children.is_empty() && !unqualified_attribute(changed, "id"_str) &&
        control_kind(changed) != ControlKind::Radio)
        return;
    associated_radios_.retain([&](const RadioOwner &entry) {
        const auto id = entry.radio.id;
        return handle(id) == entry.radio && control_kind(id) == ControlKind::Radio && control_checked(id) &&
               unqualified_attribute(id, "form"_str).is_some();
    });
    // The first matching ID can change outside the radio's own subtree.
    for (auto &entry : associated_radios_) {
        const auto id = entry.radio.id;
        const auto owner = handle(form_owner(id));
        if (owner != entry.owner) {
            entry.owner = owner;
            if (control_checked(id))
                uncheck_radio_peers(id);
        }
    }
}

void Document::options_removed(NodeId parent, NodeId child) {
    if (!selection_changed_)
        return;
    const auto owner = containing_select(parent);
    if (owner == no_node)
        return;
    if (!control_state(owner).selected)
        return;
    auto &current = edit_control(owner).selected;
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
        if (radio_revision_ && control_kind(*item) == ControlKind::Radio &&
            (node(tree_root(*item, true)).kind == NodeKind::Document || form_owner(*item) != no_node))
            reconcile_radio(*item);
        if (!selection_changed_ || !is_option(node(*item)))
            continue;
        const auto owner = option_select(*item);
        if (owner == no_node || owner == id || host_including_contains(id, owner))
            continue;
        if (control_state(*item).detached_selected) {
            if (edit_control(*item).detached_selected.take().unwrap())
                edit_control(owner).selected = Some(NodeId(*item));
            continue;
        }
        const auto &current = control_state(owner).selected;
        if (current && (*current == no_node || attribute(*item, "selected"_str)))
            edit_control(owner).selected = None();
    }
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
    const auto &current = control_state(id).selected;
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

auto Document::option_selected(NodeId option) const -> bool {
    if (!contains(option) || !is_option(node(option)))
        return false;
    const auto owner = option_select(option);
    if (owner != no_node) {
        if (!control_state(owner).selected && unqualified_attribute(owner, "multiple"_str))
            return unqualified_attribute(option, "selected"_str).is_some();
        return selected_option(owner) == option;
    }
    if (const auto &selected = control_state(option).detached_selected)
        return *selected;
    return attribute(option, "selected"_str).is_some();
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
#if LITO_FEAT_INTERACTIVE_CONTROLS
    if (const auto &value = control_state(id).value)
        return value->as_str();
#endif
    if (target.role == ContentRole::TextArea)
        return target.text.as_str();
    if (target.role == ContentRole::TextInput && input_type(id).mode == InputValueMode::Filename)
        return ""_str;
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

} // namespace veccss
