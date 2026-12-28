module veccss;
import :model;
import :css;
import :css.tokenizer;
import :css.selector;
import :css.property;
import :css.values;
import :css.declaration;
import :css.stylesheet;
import rstd;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
using namespace css;
using rstd::sync::Arc;

auto KeyframeBlock::into_rule() && -> KeyframeRule {
    return KeyframeRule(Arc<KeyframeBlock>::make(rstd::move(*this)));
}

KeyframeRule::KeyframeRule(Arc<KeyframeBlock> block) : block_(rstd::move(block)) {}
KeyframeRule::KeyframeRule(KeyframeRule &&) noexcept = default;
auto KeyframeRule::operator=(KeyframeRule &&) noexcept -> KeyframeRule & = default;
KeyframeRule::~KeyframeRule() = default;
auto KeyframeRule::clone() const -> KeyframeRule { return KeyframeRule(block_.clone()); }

auto KeyframeRule::parse(ref<str> text) -> Option<KeyframeRule> {
    const auto clean = without_comments(text);
    Tokenizer cursor { clean ? clean->as_str() : text };
    auto block = KeyframeBlock::read(cursor);
    cursor.skip_space();
    if (!block || !cursor.end())
        return None();
    return Some(rstd::move(*block).into_rule());
}

auto KeyframeRule::key_text() const -> String {
    String result;
    for (auto value : block_->offsets) {
        if (!result.is_empty())
            result.push_str(", "_str);
        result.push_str(rstd::format("{}%", value == 0 ? 0 : value).as_str());
    }
    return result;
}

auto KeyframeRule::set_key_text(ref<str> text) -> bool {
    const auto clean = without_comments(text);
    auto offsets = KeyframeBlock::selectors(clean ? clean->as_str() : text);
    if (offsets.is_empty())
        return false;
    block_ = Arc<KeyframeBlock>::make(KeyframeBlock { rstd::move(offsets), block_->entries.clone() });
    return true;
}

auto KeyframeRule::style_text() const -> String {
    return serialize_declarations(block_->entries.as_slice());
}

auto KeyframeRule::css_text() const -> String {
    const auto body = style_text();
    return body.is_empty() ? rstd::format("{} {{ }}", key_text()) : rstd::format("{} {{ {} }}", key_text(), body);
}

void KeyframeRule::set_style_text(ref<str> text) {
    KeyframeBlock next { block_->offsets.clone() };
    next.set_declarations(inline_declarations(text));
    block_ = Arc<KeyframeBlock>::make(rstd::move(next));
}

auto KeyframeRule::len() const -> usize { return block_->entries.len(); }
auto KeyframeRule::item(usize index) const -> ref<str> {
    if (index >= len())
        return ""_str;
    const auto &entry = *block_->entries[index];
    return entry.property == P::Custom ? entry.name.as_str() : property_name(entry.property);
}
auto KeyframeRule::property_value(ref<str> name) const -> String {
    return css::property_value(block_->entries.as_slice(), name);
}
auto KeyframeRule::set_property(ref<str> name, ref<str> value) -> bool {
    auto edits = property_declarations(name, value->is_empty() ? "initial"_str : value, false);
    if (edits.is_empty())
        return false;
    KeyframeBlock next { block_->offsets.clone(), block_->entries.clone() };
    for (auto &edit : edits) {
        usize i {};
        while (i < next.entries.len() && !next.entries[i]->same_property(edit))
            ++i;
        if (value->is_empty()) {
            if (i < next.entries.len())
                next.entries.remove(i);
        } else {
            auto entry = Arc<Declaration>::make(rstd::move(edit));
            if (i < next.entries.len())
                next.entries[i] = rstd::move(entry);
            else
                next.entries.push(rstd::move(entry));
        }
    }
    block_ = Arc<KeyframeBlock>::make(rstd::move(next));
    return true;
}

auto AnimationRule::css_text() const -> String {
    auto text = String::make("@keyframes "_str);
    if (name.is_empty() || same_keyword(name.as_str(), "none"_str) || same_keyword(name.as_str(), "default"_str) ||
        resolution(name.as_str()) != Resolution::Specified)
        serialize_quoted(text, name.as_str());
    else
        text.push_str(serialize_identifier(name.as_str()).as_str());
    text.push_str(" { "_str);
    for (const auto &block : blocks) {
        text.push_str(block.css_text().as_str());
        text.push_ascii(' ');
    }
    text.push_ascii('}');
    return text;
}

auto StyleSheet::keyframes(usize index) const -> const AnimationRule * {
    if (index >= rule_count() || state_->order[index].type != RuleType::Keyframes)
        return nullptr;
    const auto &rule = state_->order[index].rule(state_->contents->rules.as_slice());
    return &**rule.keyframes;
}

auto StyleSheet::find_keyframe(usize index, ref<str> text) const -> Option<usize> {
    const auto *rule = keyframes(index);
    if (!rule)
        return None();
    const auto clean = without_comments(text);
    const auto keys = KeyframeBlock::selectors(clean ? clean->as_str() : text);
    for (auto i = rule->blocks.len(); i != usize();) {
        const auto &offsets = rule->blocks[--i].block_->offsets;
        if (offsets.len() != keys.len())
            continue;
        usize j {};
        while (j < keys.len() && keys[j] == offsets[j])
            ++j;
        if (j == keys.len())
            return Some(usize(i));
    }
    return None();
}

void StyleSheet::replace_keyframes(usize index, AnimationRule &&animation) {
    for (const auto &block : animation.blocks)
        animation.add(*block.block_);
    const auto query = state_->order[index].rule(state_->contents->rules.as_slice()).query;
    Rule rule { .query = query, .keyframes = Some(Arc<AnimationRule>::make(rstd::move(animation))) };
    detach_rules();
    state_.get_mut().unwrap()->order[index].inserted = Some(Arc<Rule>::make(rstd::move(rule)));
}

auto StyleSheet::set_keyframe(usize index, usize child, const KeyframeRule *rule) -> bool {
    const auto *before = keyframes(index);
    if (!before || child > before->blocks.len() || (!rule && child == before->blocks.len()))
        return false;
    AnimationRule next { before->name.clone() };
    usize i {};
    for (const auto &block : before->blocks) {
        if (i++ != child)
            next.blocks.push(block.clone());
        else if (rule)
            next.blocks.push(rule->clone());
    }
    if (i == child && rule)
        next.blocks.push(rule->clone());
    replace_keyframes(index, rstd::move(next));
    return true;
}

auto StyleSheet::set_keyframes_name(usize index, ref<str> name) -> bool {
    const auto *before = keyframes(index);
    if (!before || name == before->name.as_str())
        return false;
    AnimationRule next { String::make(name) };
    for (const auto &block : before->blocks)
        next.blocks.push(block.clone());
    replace_keyframes(index, rstd::move(next));
    return true;
}
} // namespace veccss
