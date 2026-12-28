module veccss;
import :model;
import :css;
import :css.tokenizer;
import :css.property;
import :css.values;
import :css.declaration;
import rstd;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::css {
void serialize_value(String &result, const Declaration &declaration) {
    if (declaration.will_change)
        return result.push_str((*declaration.will_change)->names.as_str());
    if (!declaration.numbers.is_empty())
        return result.push_str(declaration.value.as_str());
    if (declaration.property == P::FeatureSettings && declaration.resolved == Resolution::Specified)
        return serialize_features(result, declaration.features.as_slice());
    if (declaration.property == P::VariationSettings && declaration.resolved == Resolution::Specified)
        return serialize_variations(result, declaration.variations.as_slice());
    if (declaration.property == P::PathData && declaration.quoted) {
        result.push_str("path("_str);
        serialize_quoted(result, declaration.value.as_str());
        result.push_ascii(')');
        return;
    }
    if (declaration.quoted)
        return serialize_quoted(result, declaration.value.as_str());
    if (declaration.property == P::Family && declaration.resolved == Resolution::Specified) {
        Tokenizer list { declaration.value.as_str() };
        do {
            result.push_str(trim(list.read_components(","_str)));
            if (!list.take(','))
                return;
            result.push_str(", "_str);
        } while (true);
    }
    if (declaration.images.is_empty())
        return result.push_str(declaration.value.as_str());
    for (usize i {}; i < declaration.images.len(); ++i) {
        if (i != usize())
            result.push_str(", "_str);
        const auto &image = declaration.images[i];
        if (image.has_url()) {
            result.push_str("url("_str);
            serialize_quoted(result, image.source.as_str());
            result.push_ascii(')');
        } else
            result.push_str(image.gradient ? image.source.as_str() : "none"_str);
    }
}

namespace {
auto declaration_ref(const Declaration &entry) -> const Declaration & { return entry; }
auto declaration_ref(const rstd::sync::Arc<Declaration> &entry) -> const Declaration & { return *entry; }

auto serialize_list(const auto &entries) -> String {
    String result;
    auto previous = ""_str;
    const Declaration *x {}, *y {};
    for (const auto &item : entries) {
        const auto &entry = declaration_ref(item);
        if (entry.property == P::OverflowX)
            x = &entry;
        if (entry.property == P::OverflowY)
            y = &entry;
    }
    const bool combine = x && y && x->important == y->important && x->resolved == y->resolved &&
                         x->name.is_empty() && y->name.is_empty();
    for (const auto &item : entries) {
        const auto &entry = declaration_ref(item);
        if (combine && &entry == y)
            continue;
        if (!entry.name.is_empty() && previous == entry.name.as_str())
            continue;
        previous = entry.name.as_str();
        if (!result.is_empty())
            result.push_ascii(' ');
        const auto name = entry.name.is_empty() ? property_name(entry.property) : entry.name.as_str();
        result.push_str(combine && &entry == x ? "overflow"_str : name);
        result.push_str(": "_str);
        serialize_value(result, entry);
        if (combine && &entry == x && x->value != y->value) {
            result.push_ascii(' ');
            serialize_value(result, *y);
        }
        if (entry.important)
            result.push_str(" !important"_str);
        result.push_ascii(';');
    }
    return result;
}

}

auto serialize_declarations(slice<Declaration> entries) -> String { return serialize_list(entries); }
auto serialize_declarations(slice<rstd::sync::Arc<Declaration>> entries) -> String { return serialize_list(entries); }
} // namespace veccss::css

namespace veccss {
using namespace css;

StyleDeclaration::State::State(ref<str> text) : source(String::make(text)), entries(inline_properties(text)) {}

auto StyleDeclaration::State::edit(ref<str> name, ref<str> value, bool important) -> bool {
    Vec<Declaration> changes;
    if (value->is_empty()) {
        assign(changes, name, "initial"_str, false);
        const auto before = entries.len();
        entries.retain([&](const Declaration &entry) {
            for (const auto &change : changes)
                if (entry.same_property(change))
                    return false;
            return true;
        });
        return entries.len() != before;
    }
    changes = property_declarations(name, value, important);
    bool changed {};
    for (auto &entry : changes)
        changed |= put_property(entries, rstd::move(entry), true);
    return changed;
}

namespace {
auto read_property(const auto &entries, ref<str> name, String *value) -> bool {
    auto get = [&](Property property) -> const Declaration * {
        for (const auto &item : entries) {
            const auto &entry = declaration_ref(item);
            if (entry.property == property)
                return &entry;
        }
        return nullptr;
    };
    if (custom_name(name)) {
        for (const auto &item : entries) {
            const auto &entry = declaration_ref(item);
            if (entry.property != P::Custom || entry.name.as_str() != name)
                continue;
            if (value)
                *value = entry.value.clone();
            return entry.important;
        }
        return false;
    }
    if (auto property = lookup(name, properties)) {
        const auto *entry = get(*property);
        if (value && entry)
            serialize_value(*value, *entry);
        return entry && entry->important;
    }
    Vec<Declaration> expanded;
    assign(expanded, name, "initial"_str, false);
    if (expanded.is_empty())
        return false;
    Vec<const Declaration *> members;
    for (const auto &part : expanded) {
        const auto *entry = get(part.property);
        if (!entry || (!members.is_empty() && entry->important != members[usize()]->important))
            return false;
        members.push(rstd::move(entry));
    }
    const auto important = members[usize()]->important;
    if (!value)
        return important;
    if (same_keyword(name, "transition"_str)) {
        TransitionLists lists;
        const auto &first = *members[usize()];
        for (const auto *part : members) {
            if (part->resolved != first.resolved || part->name != first.name)
                return important;
            if (part->property == P::TransitionTimingFunction)
                lists.curves = part->easing.clone();
            else
                lists.*transition_member(part->property) = part->transitions.clone();
        }
        *value = first.resolved != Resolution::Specified || !first.name.is_empty() ? first.value.clone() : transition_shorthand({}, lists, true);
        return important;
    }
    if (same_keyword(name, "animation"_str)) {
        AnimationStyle style;
        EasingList curves;
        const auto &first = *members[usize()];
        for (const auto *part : members) {
            if (part->resolved != first.resolved || part->name != first.name)
                return important;
            if (part->property == P::AnimationTimingFunction)
                curves = part->easing.clone();
            else
                style.*animation_member(part->property) = part->animation.clone();
        }
        *value = first.resolved != Resolution::Specified || !first.name.is_empty() ? first.value.clone() : animation_shorthand(style, curves, true);
        return important;
    }
    if (same_keyword(name, "animation-range"_str)) {
        const auto &start = *members[usize()], &end = *members[usize(1)];
        if (start.resolved == Resolution::Specified && end.resolved == Resolution::Specified && start.name.is_empty() && end.name.is_empty())
            *value = animation_range(start.animation, end.animation);
        else if (start.value == end.value)
            *value = start.value.clone();
        return important;
    }
    if (same_keyword(name, "border-radius"_str)) {
        const auto resolved = members[usize()]->resolved;
        for (const auto *part : members)
            if (part->resolved != resolved)
                return important;
        *value = radius_shorthand([&](unsigned i, bool vertical) {
            return members[usize(i)]->radius_axis(vertical);
        });
        return important;
    }
    if (grid_placement(name)) {
        *value = grid_shorthand_text(members.len(), [&](usize i) {
            return members[i]->value.as_str();
        },
                                     [&](usize i) {
                                         return grid_implicit_edge(*members[i]);
                                     });
        return important;
    }
    const auto count = shorthand_count(members.len(), [&](unsigned i, unsigned j) {
        return members[usize(i)]->value == members[usize(j)]->value;
    });
    if (count > usize(4))
        return important;
    for (usize i {}; i < count; ++i) {
        if (i != usize())
            value->push_ascii(' ');
        serialize_value(*value, *members[i]);
    }
    return important;
}

}

auto css::property_value(slice<rstd::sync::Arc<Declaration>> entries, ref<str> name) -> String {
    String value;
    read_property(entries, name, &value);
    return value;
}

auto StyleDeclaration::State::read(ref<str> name, String *value) const -> bool {
    return read_property(entries, name, value);
}

StyleDeclaration::StyleDeclaration(ref<str> text) : state_(Box<State>::make(text)) {}
StyleDeclaration::~StyleDeclaration() = default;
StyleDeclaration::StyleDeclaration(StyleDeclaration &&) noexcept = default;
auto StyleDeclaration::operator=(StyleDeclaration &&) noexcept -> StyleDeclaration & = default;
auto StyleDeclaration::len() const -> usize { return state_->entries.len(); }
auto StyleDeclaration::item(usize index) const -> ref<str> {
    if (index >= len())
        return ""_str;
    const auto &entry = state_->entries[index];
    return entry.property == P::Custom ? entry.name.as_str() : property_name(entry.property);
}

auto StyleDeclaration::css_text() const -> String { return serialize_declarations(state_->entries.as_slice()); }
auto StyleDeclaration::property_value(ref<str> name) const -> String {
    String result;
    state_->read(name, &result);
    return result;
}
auto StyleDeclaration::property_important(ref<str> name) const -> bool { return state_->read(name, nullptr); }

} // namespace veccss
