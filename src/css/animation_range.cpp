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
namespace {
using Range = AnimationAttachment::Range;
using Axis = AnimationAttachment::Axis;
using Scroller = AnimationAttachment::Scroller;
using Offset = AnimationAttachment::Offset;
using Timeline = AnimationTiming::Timeline;

constexpr Keyword<Range> ranges[] {
    { "normal"_str, Range::Normal }, { "cover"_str, Range::Cover }, { "contain"_str, Range::Contain }, { "entry"_str, Range::Entry }, { "exit"_str, Range::Exit }, { "entry-crossing"_str, Range::EntryCrossing }, { "exit-crossing"_str, Range::ExitCrossing }
};
constexpr Keyword<Axis> axes[] {
    { "block"_str, Axis::Block }, { "inline"_str, Axis::Inline }, { "x"_str, Axis::X }, { "y"_str, Axis::Y }
};
constexpr Keyword<Scroller> scrollers[] {
    { "nearest"_str, Scroller::Nearest }, { "root"_str, Scroller::Root }, { "self"_str, Scroller::Self }
};

auto parse_offset(Offset &offset, ref<str> word, bool allow_auto = false) -> bool {
    if (auto value = length(word, allow_auto)) {
        offset.text = value->computed_value();
        if (offset.text.is_empty()) {
            offset.text = String::make(word);
            offset.terms.push(rstd::move(*value));
        }
        return true;
    }
    auto calc = calculation(word);
    if (!calc || calc->is_number())
        return false;
    offset.terms = rstd::move(calc->terms);
    offset.text = calc->specified.is_empty() ? String::make(word) : rstd::move(calc->specified);
    bool absolute = true;
    for (const auto &term : offset.terms)
        absolute &= term.is_simple() && (term.unit == LengthUnit::Px || term.unit == LengthUnit::Percent);
    if (absolute) {
        auto computed = computed_sum(offset.terms.as_slice(), 0, 0, {}).computed_value();
        if (computed.as_str()->starts_with("calc("_str))
            offset.text = rstd::move(computed);
        else
            offset.text = rstd::format("calc({})", computed);
    }
    return true;
}

auto parse_timeline(AnimationSettings &item, ref<str> input) -> bool {
    Tokenizer cursor { input };
    auto name = cursor.identifier();
    if (!name)
        return false;
    if (cursor.end()) {
        if (same_keyword(name->as_str(), "auto"_str))
            return true;
        if (same_keyword(name->as_str(), "none"_str)) {
            item.timing.timeline = Timeline::None;
            return true;
        }
        if (!custom_name(name->as_str()))
            return false;
        item.name = rstd::move(name);
        item.timing.timeline = Timeline::Named;
        return true;
    }
    if (!cursor.take('('))
        return false;
    const bool view = same_keyword(name->as_str(), "view"_str);
    if (!view && !same_keyword(name->as_str(), "scroll"_str))
        return false;
    item.timing.timeline = view ? Timeline::View : Timeline::Scroll;
    AnimationAttachment data;
    bool axis {}, scroller {}, ended {};
    unsigned offsets {};
    while (cursor.skip_space(), !cursor.end() && cursor.peek() != ')') {
        const auto token = cursor.read_components(")"_str, true);
        if (auto direction = lookup(token, slice<Keyword<Axis>>::from_array(axes))) {
            if (axis)
                return false;
            axis = true;
            data.axis = *direction;
            ended = offsets != 0;
        } else if (!view) {
            const auto source = lookup(token, slice<Keyword<Scroller>>::from_array(scrollers));
            if (scroller || !source)
                return false;
            scroller = true;
            data.scroller = *source;
        } else {
            if (ended || offsets >= 2 || !parse_offset(offsets ? data.end : data.start, token, true))
                return false;
            ++offsets;
        }
    }
    item.attachment = Some(Box<AnimationAttachment>::make(rstd::move(data)));
    return cursor.take(')') && cursor.end();
}

auto parse_range(Tokenizer &cursor, AnimationSettings &item) -> bool {
    cursor.skip_space();
    const auto word = cursor.read_components(""_str, true);
    AnimationAttachment data;
    if (auto range = lookup(word, slice<Keyword<Range>>::from_array(ranges))) {
        if (*range == Range::Normal)
            return true;
        data.range = *range;
        cursor.skip_space();
        if (!cursor.end()) {
            const auto checkpoint = cursor.checkpoint();
            if (!parse_offset(data.start, cursor.read_components(""_str, true)))
                cursor.rewind(checkpoint);
        }
    } else if (!parse_offset(data.start, word))
        return false;
    item.attachment = Some(Box<AnimationAttachment>::make(rstd::move(data)));
    return true;
}

auto range_name(const AnimationSettings &item) -> Range {
    return item.attachment ? (**item.attachment).range : Range::Normal;
}

void append_property(Vec<Declaration> &output, Property property, Vec<AnimationSettings> &&entries, bool important) {
    auto list = Some(rstd::sync::Arc<Vec<AnimationSettings>>::make(rstd::move(entries)));
    output.push({ .property = property, .value = animation_value(property, list, true), .important = important, .resolved = Resolution::Specified, .animation = rstd::move(list) });
}
} // namespace

auto attachment_value(Property property, const AnimationSettings &item) -> String {
    if (property == P::AnimationTimeline) {
        const auto kind = item.timing.timeline;
        if (kind == Timeline::Auto)
            return String::make("auto"_str);
        if (kind == Timeline::None)
            return String::make("none"_str);
        if (kind == Timeline::Named)
            return serialize_identifier(item.name->as_str());
        const auto &data = **item.attachment;
        String args;
        const auto append = [&](ref<str> word) {
            if (!args.is_empty())
                args.push_str(" "_str);
            args.push_str(word);
        };
        if (kind == Timeline::Scroll && data.scroller != Scroller::Nearest)
            append(scrollers[unsigned(data.scroller)].name);
        if (data.axis != Axis::Block)
            append(axes[unsigned(data.axis)].name);
        if (kind == Timeline::View && !data.start.text.is_empty()) {
            const auto a = data.start.text.as_str();
            const auto b = data.end.text.as_str();
            const bool two = !b->is_empty() && b != a;
            if (a != "auto"_str || two)
                append(a);
            if (two)
                append(b);
        }
        return rstd::format("{}({})", kind == Timeline::View ? "view"_str : "scroll"_str, args);
    }
    if (!item.attachment)
        return String::make("normal"_str);
    const auto &data = **item.attachment;
    if (data.range == Range::Normal)
        return data.start.text.clone();
    const auto name = ranges[unsigned(data.range)].name;
    const auto initial = property == P::AnimationRangeStart ? "0%"_str : "100%"_str;
    if (data.start.text.is_empty() || data.start.text.as_str() == initial)
        return String::make(name);
    return rstd::format("{} {}", name, data.start.text);
}

auto animation_range(const AnimationList &start, const AnimationList &end) -> String {
    const auto count = start ? (**start).len() : usize(1);
    if (count != (end ? (**end).len() : usize(1)))
        return {};
    String text;
    const AnimationSettings normal;
    for (usize i {}; i < count; ++i) {
        const auto &a = start ? (**start)[i] : normal;
        const auto &b = end ? (**end)[i] : normal;
        if (!text.is_empty())
            text.push_str(", "_str);
        text.push_str(attachment_value(P::AnimationRangeStart, a).as_str());
        const auto offset = b.attachment ? (**b.attachment).start.text.as_str() : ""_str;
        if (range_name(a) != range_name(b) || (!offset->is_empty() && offset != "100%"_str)) {
            text.push_str(" "_str);
            text.push_str(attachment_value(P::AnimationRangeEnd, b).as_str());
        }
    }
    return text;
}

auto computed_attachments(const AnimationList &list, Scalar em_size, Scalar root_em, const Computation &context) -> AnimationList {
    if (!list)
        return {};
    bool needs_resolution {};
    for (const auto &source : **list) {
        if (source.attachment && (!(**source.attachment).start.terms.is_empty() || !(**source.attachment).end.terms.is_empty())) {
            needs_resolution = true;
            break;
        }
    }
    if (!needs_resolution)
        return list.clone();
    const auto resolve = [&](const Offset &value) -> Offset {
        String text;
        if (!value.terms.is_empty())
            text = computed_sum(value.terms.as_slice(), em_size, root_em, context).computed_value();
        if (text.is_empty())
            text = value.text.clone();
        return { .text = rstd::move(text) };
    };
    Vec<AnimationSettings> result;
    for (const auto &source : **list) {
        AnimationSettings item { .name = source.name.clone(), .timing = source.timing };
        if (source.attachment) {
            const auto &data = **source.attachment;
            item.attachment = Some(Box<AnimationAttachment>::make(AnimationAttachment {
                .range = data.range,
                .axis = data.axis,
                .scroller = data.scroller,
                .start = resolve(data.start),
                .end = resolve(data.end) }));
        }
        result.push(rstd::move(item));
    }
    return Some(rstd::sync::Arc<Vec<AnimationSettings>>::make(rstd::move(result)));
}

void attachment_declarations(Vec<Declaration> &output, Option<Property> property, ref<str> value, bool important) {
    Vec<AnimationSettings> entries, ends;
    Tokenizer cursor { value };
    do {
        const auto input = trim(cursor.read_components(","_str));
        if (input->is_empty())
            return;
        AnimationSettings item;
        if (property && *property == P::AnimationTimeline) {
            if (!parse_timeline(item, input))
                return;
        } else {
            Tokenizer parts { input };
            if (!parse_range(parts, item))
                return;
            parts.skip_space();
            if (!property) {
                AnimationSettings end;
                if (!parts.end()) {
                    if (!parse_range(parts, end))
                        return;
                    parts.skip_space();
                } else if (range_name(item) != Range::Normal) {
                    end.attachment = Some(Box<AnimationAttachment>::make());
                    (**end.attachment).range = range_name(item);
                }
                ends.push(rstd::move(end));
            }
            if (!parts.end())
                return;
        }
        entries.push(rstd::move(item));
    } while (cursor.take(','));
    if (!cursor.end())
        return;
    append_property(output, property ? *property : P::AnimationRangeStart, rstd::move(entries), important);
    if (!property)
        append_property(output, P::AnimationRangeEnd, rstd::move(ends), important);
}
} // namespace veccss::css
