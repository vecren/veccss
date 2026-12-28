module veccss;
import :model;
import :css;
import :css.tokenizer;
import :css.selector;
import :css.property;
import :css.values;
import :css.declaration;
import :css.stylesheet;
#if LITO_FEAT_INCREMENTAL_STYLE
import :css.effects;
#endif
import rstd;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::css {

auto KeyframeBlock::selectors(ref<str> text) -> Vec<Scalar> {
    Tokenizer list { text };
    Vec<Scalar> offsets;
    do {
        const auto token = trim(list.read_components(","_str));
        if (same_keyword(token, "from"_str))
            offsets.push(0.);
        else if (same_keyword(token, "to"_str))
            offsets.push(100.);
        else if (token->ends_with("%"_str)) {
            const auto number = nonnegative_number(part(token, {}, token->len() - usize(1)));
            if (!number || *number > 100)
                return {};
            offsets.push(Scalar(*number));
        } else
            return {};
    } while (list.take(','));
    if (!list.end())
        return {};
    return offsets;
}

void KeyframeBlock::set_declarations(Vec<Declaration> &&parsed) {
    Vec<Declaration> values;
    for (auto &entry : parsed)
        if (!entry.important)
            put_property(values, rstd::move(entry), true);
    entries.clear();
    for (auto &entry : values)
        entries.push(rstd::sync::Arc<Declaration>::make(rstd::move(entry)));
}

auto KeyframeBlock::read(Tokenizer &cursor) -> Option<KeyframeBlock> {
    const auto prelude = cursor.read_components("{;}"_str);
    if (!cursor.take('{')) {
        if (!cursor.end())
            cursor.advance();
        return None();
    }
    KeyframeBlock block { selectors(prelude) };
    if (block.offsets.is_empty()) {
        cursor.read_components("}"_str);
        cursor.take('}');
        return None();
    }
    block.set_declarations(declarations(cursor, true));
    return Some(rstd::move(block));
}

auto read_keyframes(ref<str> name, ref<str> content, MediaQuery query) -> Option<Rule> {
    bool quoted {};
    auto key = keyframes_name(name, quoted);
    if (!key)
        return None();
    AnimationRule result { rstd::move(key).unwrap() };
    Tokenizer cursor { content };
    while (cursor.skip_space(), !cursor.end()) {
        auto block = KeyframeBlock::read(cursor);
        if (!block)
            continue;
        result.add(*block);
#if LITO_FEAT_CSSOM
        result.blocks.push(rstd::move(*block).into_rule());
#endif
    }
    return Some(Rule { .query = query, .keyframes = Some(rstd::sync::Arc<AnimationRule>::make(rstd::move(result))) });
}

} // namespace veccss::css

namespace veccss {
using namespace css;

void AnimationRule::add(const KeyframeBlock &block) {
    AnimationKeyframe frame {};
    for (const auto &entry : block.entries) {
        if (entry->property == P::Opacity && entry->number)
            frame.opacity = entry->number;
        if (entry->property == P::AnimationTimingFunction && entry->easing && entry->numbers.is_empty())
            frame.easing = Some(Easing((**entry->easing)[usize()]));
        if (entry->property == P::AnimationComposition && entry->animation)
            frame.composite = Some(AnimationTiming::Composite((**entry->animation)[usize()].timing.composite));
#if LITO_FEAT_INCREMENTAL_STYLE
        if (const auto property = animation_property(entry->property); property && entry->resolved == Resolution::Specified) {
            animates_display |= entry->property == P::Display;
            animates_variables |= entry->property == P::Custom;
            frame.values.push(specified_frame(*property, entry.clone()));
        }
#endif
    }
    for (auto percentage : block.offsets) {
        const auto offset = percentage / 100;
        usize first {}, last = frames.len();
        while (first < last) {
            const auto mid = first + (last - first) / usize(2);
            if (frames[mid].offset < offset)
                first = mid + usize(1);
            else
                last = mid;
        }
        if (first == frames.len() || frames[first].offset != offset)
            frames.insert(first, { offset });
        auto &target = frames[first];
        if (frame.opacity)
            target.opacity = frame.opacity;
        if (frame.easing)
            target.easing = frame.easing.clone();
        if (frame.composite)
            target.composite = frame.composite;
#if LITO_FEAT_INCREMENTAL_STYLE
        for (const auto &value : frame.values) {
            target.values.retain([&](const auto &old) {
                return old.name() != value.name();
            });
            target.values.push(value.clone());
        }
#endif
    }
}
} // namespace veccss
