module veccss;
import rstd;
import :model;
import :css;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
auto Document::supports_text_selection(NodeId id) const -> bool {
    return node(id).role == ContentRole::TextArea ||
           (node(id).role == ContentRole::TextInput && input_type(id).selectable);
}

auto Document::form_associated(NodeId id) const -> bool {
    return control_state(id).form_associated;
}

void Document::set_form_associated(NodeId id, bool associated) {
    if (!contains(id) || form_associated(id) == associated)
        return;
    edit_control(id).form_associated = associated;
    hover_path_.clear();
}

auto Document::custom_validity(NodeId id) const -> ref<str> {
    return control_state(id).custom_validity.as_str();
}

void Document::set_custom_validity(NodeId id, ref<str> message) {
    if (contains(id) && custom_validity(id) != message)
        edit_control(id).custom_validity = String::make(message);
}

auto Document::text_selection(NodeId id) const -> TextControlSelection {
    return control_state(id).text_selection;
}

void Document::update_control_input(NodeId id, ref<str> name, const InputType &previous) {
    using Mode = InputValueMode;
    const auto &type = input_type(id);
    const bool changed_type = &previous != &type;
    if (type.mode != Mode::Value) {
        if (!changed_type)
            return;
        auto &state = edit_control(id);
        auto old = rstd::exchange(state.value, None<String>());
        const bool reflect = previous.mode == Mode::Value && type.mode != Mode::Filename && state.dirty_value;
        state.dirty_value = false;
        state.number = None();
        state.text_selection = {};
        if (reflect && old && !old->as_str()->is_empty())
            set_attribute(id, "value"_str, old->as_str());
        return;
    }
    const auto &state = control_state(id);
    const bool value = names_equal(name, "value"_str);
    const bool limit = type.numeric == InputNumber::Range &&
                       (names_equal(name, "min"_str) || names_equal(name, "max"_str) || names_equal(name, "step"_str));
    const bool multiple = type.name == "email"_str && names_equal(name, "multiple"_str);
    if (!changed_type && !limit && !multiple && !(value && (!state.dirty_value || type.numeric == InputNumber::Range)))
        return;
    const bool dirty = previous.mode == Mode::Value && state.dirty_value;
    const auto selection = state.text_selection;
    const auto raw = dirty && state.value ? state.value->as_str() : unqualified_attribute(id, "value"_str).unwrap_or(""_str);
    set_input_value(id, raw, dirty, ControlValueSource::Script);
    if (changed_type && !previous.selectable && type.selectable)
        edit_control(id).text_selection = {};
    else if (type.selectable)
        set_text_selection(id, selection.directed(), selection.backward);
}

void Document::reset_control(NodeId id) {
    if (auto state = controls_.get_mut(id)) {
        auto &item = ***state;
        item.value = None();
        item.number = None();
        item.dirty_value = false;
        if (node(id).role == ContentRole::TextInput)
            update_control_input(id, "value"_str, input_type(id));
        if (control_kind(id) == ControlKind::Text)
            set_text_selection(id, item.text_selection.directed(), item.text_selection.backward);
        item.checked = None();
        item.dirty_checked = false;
        item.selected = None();
    }
    reconcile_radio(id);
}

void Document::set_control_checked(NodeId id, bool checked, bool dirty) {
    if (!contains(id))
        return;
    auto &item = edit_control(id);
    item.checked = Some(bool(checked));
    item.dirty_checked = dirty;
    if (checked)
        reconcile_radio(id);
}

void Document::cancel_radio_activation(NodeId id, NodeId previous) {
    if (!contains(id))
        return;
    set_control_checked(id, false);
    if (previous == no_node || control_kind(previous) != ControlKind::Radio)
        return;
    // A click listener may have changed type or moved a radio to another group.
    for (auto peer : radio_peers(id)) {
        if (peer != previous)
            continue;
        if (control_kind(id) == ControlKind::Radio || checked_radio(previous) == no_node)
            set_control_checked(previous, true);
        return;
    }
}

void Document::set_control_indeterminate(NodeId id, bool indeterminate) {
    if (contains(id) && node(id).role == ContentRole::TextInput)
        edit_control(id).indeterminate = indeterminate;
}

auto Document::interactive_content(NodeId id) const -> bool {
    if (!contains(id) || !node(id).is_html())
        return false;
    const auto kind = control_kind(id);
    if (kind != ControlKind::None)
        return kind != ControlKind::Hidden;
    const auto name = node(id).name.as_str();
    if (name == "a"_str)
        return unqualified_attribute(id, "href"_str).is_some();
    if (name == "img"_str && unqualified_attribute(id, "usemap"_str))
        return true;
    if (name == "audio"_str || name == "video"_str || name == "img"_str)
        return unqualified_attribute(id, "controls"_str).is_some();
    return name == "details"_str || name == "embed"_str || name == "iframe"_str || name == "label"_str;
}

auto Document::set_selected_option(NodeId id, NodeId option) -> bool {
    if (control_kind(id) != ControlKind::Select || (option != no_node && option_select(option) != id))
        return false;
    selection_changed_ = true;
    edit_control(id).selected = Some(NodeId(option));
    return true;
}

auto Document::set_option_selected(NodeId option, bool selected) -> bool {
    if (!contains(option) || !is_option(node(option)))
        return false;
    const auto owner = option_select(option);
    if (owner == no_node) {
        edit_control(option).detached_selected = Some(bool(selected));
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

auto Document::normalize_control_input(NodeId id, ref<str> value) const -> String {
    return control_kind(id) == ControlKind::Text ? normalized_lines(value, node(id).role == ContentRole::TextArea)
                                                 : String::make(value);
}

auto Document::set_control_value(NodeId id, ref<str> value, ControlValueSource source) -> bool {
    if (!contains(id))
        return false;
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
    if (node(id).role == ContentRole::TextInput) {
        const auto mode = input_type(id).mode;
        if (mode == InputValueMode::Filename)
            return false;
        if (mode != InputValueMode::Value) {
            const bool changed = control_value(id) != value;
            set_attribute(id, "value"_str, value);
            return changed;
        }
        return set_input_value(id, value, true, source);
    }
    return store_control_value(id, normalize_control_input(id, value), None(), true);
}

auto Document::set_input_value(NodeId id, ref<str> value, bool dirty, ControlValueSource source) -> bool {
    if (auto changed = set_numeric_value(id, value, dirty))
        return *changed;
    const auto type = input_type(id).name;
    if (type == "color"_str) {
        const auto color = parse_color(value).unwrap_or(Color { 0, 0, 0, 255 });
        auto hex = String::make("#"_str);
        constexpr char digits[] = "0123456789abcdef";
        for (const unsigned component : { color.red, color.green, color.blue }) {
            hex.push_ascii(digits[component >> 4]);
            hex.push_ascii(digits[component & 15]);
        }
        return store_control_value(id, rstd::move(hex), None(), dirty);
    }
    auto text = normalized_lines(value, false);
    if (source == ControlValueSource::Script && (type == "url"_str || type == "email"_str)) {
        if (type == "email"_str && unqualified_attribute(id, "multiple"_str)) {
            String list;
            const auto bytes = text.as_str()->as_bytes();
            usize start {};
            for (usize i {}; i <= bytes.len(); ++i) {
                if (i < bytes.len() && bytes[i] != u8(','))
                    continue;
                if (start != usize())
                    list.push_ascii(',');
                list.push_str(text.as_str()[Range<usize> { start, i }].trim_ascii());
                start = i + usize(1);
            }
            text = rstd::move(list);
        } else {
            text = String::make(text.as_str().trim_ascii());
        }
    }
    return store_control_value(id, rstd::move(text), None(), dirty);
}

auto Document::store_control_value(NodeId id, String next, Option<double> number, bool dirty) -> bool {
    const bool changed = next.as_str() != control_value(id);
    auto &field = edit_control(id);
    if (changed && control_kind(id) == ControlKind::Text) {
        const auto end = unsigned(next.len().to_primitive());
        field.text_selection = { end, end };
    }
    field.value = Some(rstd::move(next));
    field.number = number;
    field.dirty_value = dirty;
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
    const auto start = clamp(rstd::cmp::min(range.begin, range.end));
    const auto end = clamp(rstd::cmp::max(range.begin, range.end));
    const TextControlSelection next { start, end, backward || range.begin > range.end };
    if (text_selection(id) == next)
        return false;
    edit_control(id).text_selection = next;
    return true;
}

auto Document::form_entries(NodeId form, NodeId submitter) const -> Result<Vec<FormEntry>, Error> {
    if (submitter != no_node && (!submit_button(submitter) || form_owner(submitter) != form))
        return Err(Error::InvalidInput);
    Vec<FormEntry> entries;
    usize bytes {};
    auto append = [&](ref<str> key, ref<str> value, NodeId file = no_node) {
        bytes += key->len() + value->len();
        if (bytes > usize(16 * 1024 * 1024))
            return false;
        entries.push({ String::make(key), String::make(value), file });
        return true;
    };
    for (auto id : form_controls(form)) {
        const auto kind = control_kind(id);
        if (kind == ControlKind::None || control_disabled(id) || in_datalist(id) ||
            (kind == ControlKind::Button && id != submitter) ||
            ((kind == ControlKind::Radio || kind == ControlKind::Checkbox) && !control_checked(id)))
            continue;
        const auto name = unqualified_attribute(id, "name"_str).unwrap_or(""_str);
        if (image_button(id)) {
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
            if (!unqualified_attribute(id, "multiple"_str) || control_state(id).selected) {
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
        const bool file = node(id).role == ContentRole::TextInput && input_type(id).mode == InputValueMode::Filename;
        const bool charset = kind == ControlKind::Hidden && names_equal(name, "_charset_"_str);
        if (!append(name, charset ? "UTF-8"_str : control_value(id), file ? id : no_node))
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
