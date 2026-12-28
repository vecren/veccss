module veccss;
import :model;
import :css;
import :css.tokenizer;
import :css.property;
import :css.values;
import :css.declaration;
import :css.selector;
import :css.stylesheet;
import rstd;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
using namespace css;

#if LITO_FEAT_INCREMENTAL_STYLE
auto StyleSheet::State::collect_insertions(const State &before, Vec<const Selector *> &added) const -> bool {
    if (!rstd::sync::Arc<Contents>::ptr_eq(contents, before.contents) || order.len() < before.order.len())
        return false;
    const auto same = [](const auto &a, const auto &b) {
        return a && b ? &**a == &**b : !a && !b;
    };
    // CSSOM keeps existing rules in order, including when inserting between them.
    usize previous {};
    for (const auto &entry : order) {
        if (previous < before.order.len()) {
            const auto &old = before.order[previous];
            if (entry.type == old.type && entry.style_index == old.style_index && entry.count == old.count &&
                same(entry.inserted, old.inserted) && same(entry.edited, old.edited)) {
                ++previous;
                continue;
            }
        }
        if (!entry.inserted || entry.type == RuleType::Keyframes)
            return false;
        for (const auto &selector : entry.prelude(**entry.inserted).selectors)
            added.push(&selector);
    }
    return previous == before.order.len();
}
#endif

auto StyleSheet::rule_count() const -> usize { return state_->order.len(); }
auto StyleSheet::rule_type(usize index) const -> Option<RuleType> {
    if (index >= rule_count())
        return None();
    return Some(RuleType(state_->order[index].type));
}
auto StyleSheet::selector_text(usize index) const -> Option<ref<str>> {
    if (index >= rule_count() || state_->order[index].type != RuleType::Style)
        return None();
    const auto &entry = state_->order[index];
    return Some(entry.prelude(entry.rule(state_->contents->rules.as_slice())).text.as_str());
}

void StyleSheet::detach_rules() {
    // The index retains selector and declaration pointers until the next style update.
    if (state_.get_mut())
        return;
    State next { state_->contents.clone() };
    next.order.reserve(rule_count());
    for (const auto &entry : state_->order)
        next.order.push({ entry.type, entry.style_index, entry.count, entry.inserted.clone(), entry.edited.clone() });
    state_ = rstd::sync::Arc<State>::make(rstd::move(next));
}

auto StyleSheet::insert_rule(usize index, ref<str> text) -> Result<empty, RuleError> {
    if (index > rule_count())
        return Err(RuleError::Index);
    const auto normalized = css::without_comments(text);
    Tokenizer cursor { normalized ? normalized->as_str() : text };
    cursor.skip_space();
    RuleType type = RuleType::Style;
    if (cursor.take('@')) {
        auto name = cursor.identifier();
        if (!name || !(same_keyword(name->as_str(), "keyframes"_str) || same_keyword(name->as_str(), "-webkit-keyframes"_str)))
            return Err(RuleError::Unsupported);
        type = RuleType::Keyframes;
    }
    const auto prelude = cursor.read_components("{;}"_str);
    if (!cursor.take('{'))
        return Err(RuleError::Syntax);
    Option<Rule> rule;
    if (type == RuleType::Keyframes) {
        rule = read_keyframes(prelude, cursor.read_components("}"_str), {});
        cursor.take('}');
    } else
        rule = read_style_rule(cursor, prelude, {});
    cursor.skip_space();
    if (!rule || !cursor.end())
        return Err(RuleError::Syntax);
    if (index < rule_count() && state_->order[index].type == RuleType::Import)
        return Err(RuleError::Hierarchy);
    detach_rules();
    state_.get_mut().unwrap()->order.insert(index, { type, {}, usize(1), Some(rstd::sync::Arc<Rule>::make(rstd::move(rule).unwrap())) });
    return Ok(empty {});
}

auto StyleSheet::delete_rule(usize index) -> Result<empty, RuleError> {
    if (index >= rule_count())
        return Err(RuleError::Index);
    if (state_->order[index].type != RuleType::Style && state_->order[index].type != RuleType::Keyframes)
        return Err(RuleError::Unsupported);
    detach_rules();
    (void)state_.get_mut().unwrap()->order.remove(index);
    return Ok(empty {});
}

auto StyleSheet::set_selector_text(usize index, ref<str> selector) -> bool {
    const auto previous = selector_text(index);
    if (!previous)
        return false;
    const auto normalized = css::without_comments(selector);
    const auto text = trim(normalized ? normalized->as_str() : selector);
    if (text == *previous)
        return false;
    auto parsed = parse_selector_list(text);
    if (parsed.is_empty())
        return false;
    auto entry = rstd::sync::Arc<SelectorList>::make(SelectorList { rstd::move(parsed), String::make(text) });
    detach_rules();
    state_.get_mut().unwrap()->order[index].edited = Some(rstd::move(entry));
    return true;
}

auto StyleSheet::style_rule_text(usize index) const -> String {
    if (const auto *rule = keyframes(index))
        return rule->css_text();
    auto selector = selector_text(index);
    if (!selector)
        return {};
    const auto &rule = state_->order[index].rule(state_->contents->rules.as_slice());
    const auto body = serialize_declarations(rule.declarations.as_slice());
    auto result = String::make(*selector);
    result.push_str(" { "_str);
    if (!body.is_empty()) {
        result.push_str(body.as_str());
        result.push_ascii(' ');
    }
    result.push_ascii('}');
    return result;
}

} // namespace veccss
