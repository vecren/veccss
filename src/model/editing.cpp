module veccss;
import rstd;
import :model;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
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

void Document::update_control_input(NodeId id, ref<str> name, ref<str> previous) {
    auto state = controls_.get_mut(id);
    if (!state)
        return;
    auto &item = ***state;
    if (names_equal(name, "type"_str)) {
        const auto type = unqualified_attribute(id, "type"_str).unwrap_or(""_str);
        if (names_equal(type, "url"_str) && !names_equal(previous, type) && item.value)
            item.value = Some(String::make(item.value->as_str().trim_ascii()));
        if (!supports_selection_type(previous) && supports_selection_type(type))
            item.text_selection = {};
        else
            set_text_selection(id, item.text_selection.directed(), item.text_selection.backward);
    } else if (names_equal(name, "value"_str) && !item.value) {
        set_text_selection(id, item.text_selection.directed(), item.text_selection.backward);
    }
}

void Document::reset_control(NodeId id) {
    if (auto state = controls_.get_mut(id)) {
        auto &item = ***state;
        item.value = None();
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
    if (source == ControlValueSource::Script && node(id).role == ContentRole::TextInput &&
        names_equal(unqualified_attribute(id, "type"_str).unwrap_or(""_str), "url"_str))
        value = value.trim_ascii();
    auto next = normalize_control_input(id, value);
    const bool changed = next.as_str() != control_value(id);
    auto &field = edit_control(id);
    if (changed && control_kind(id) == ControlKind::Text) {
        const auto end = unsigned(next.len().to_primitive());
        field.text_selection = { end, end };
    }
    field.value = Some(rstd::move(next));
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
    auto append = [&](ref<str> key, ref<str> value, bool file = false) {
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
