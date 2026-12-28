module veccss;
import rstd;
import :model;
import :css;
import :css.tokenizer;
import :css.property;
import :css.values;
import :css.declaration;
import :css.cascade;
import :css.effects;
import :css.resolver;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::css {
namespace {
using Key = TransitionProperty;
struct PropertyPair {
    P css;
    Key key;
};
constexpr PropertyPair animated[] {
    { P::Display, Key::Display },
    { P::Visibility, Key::Visibility },
    { P::Transform, Key::Transform },
    { P::Filter, Key::Filter },
    { P::MarginTop, Key::MarginTop },
    { P::MarginRight, Key::MarginRight },
    { P::MarginBottom, Key::MarginBottom },
    { P::MarginLeft, Key::MarginLeft },
    { P::Top, Key::Top },
    { P::Right, Key::Right },
    { P::Bottom, Key::Bottom },
    { P::Left, Key::Left },
    { P::Width, Key::Width },
    { P::Height, Key::Height },
    { P::Background, Key::BackgroundColor },
};

auto dimension(auto &style, Key key) -> auto & {
    switch (key) {
    case Key::MarginTop:
        return style.margin.top;
    case Key::MarginRight:
        return style.margin.right;
    case Key::MarginBottom:
        return style.margin.bottom;
    case Key::MarginLeft:
        return style.margin.left;
    case Key::Top:
        return style.inset.top;
    case Key::Right:
        return style.inset.right;
    case Key::Bottom:
        return style.inset.bottom;
    case Key::Left:
        return style.inset.left;
    case Key::Height:
        return style.height;
    default:
        return style.width;
    }
}

auto mix(Scalar a, Scalar b, Scalar t) -> Scalar { return a + (b - a) * t; }

auto combine_color(Color from, Color to, Scalar left, Scalar right) -> Color {
    const auto alpha = rstd::cmp::min(255., from.alpha * left + to.alpha * right);
    const auto byte = [](Scalar value) {
        return static_cast<unsigned char>(rstd::cmp::min(255., rstd::cmp::max(0., value + .5)));
    };
    auto channel = [&](Scalar a, Scalar b) {
        return byte(alpha > 0 ? (a * from.alpha * left + b * to.alpha * right) / alpha : 0.);
    };
    return { channel(from.red, to.red), channel(from.green, to.green), channel(from.blue, to.blue), byte(alpha) };
}

auto combine_filters(const FilterList &from, const FilterList &to, Scalar left, Scalar right) -> FilterList {
    const auto a = from.items(), b = to.items();
    Vec<FilterOperation> result;
    const auto count = rstd::cmp::max(a.len(), b.len());
    result.reserve(count);
    for (usize i {}; i < count; ++i) {
        const auto kind = i < a.len() ? a[i].kind : b[i].kind;
        const FilterOperation identity { .kind = kind, .color = Some(Color {}) };
        const auto &x = i < a.len() ? a[i] : identity;
        const auto &y = i < b.len() ? b[i] : identity;
        FilterOperation op { kind, rstd::cmp::max(0., x.sigma * left + y.sigma * right) };
        if (kind == FilterOperation::Kind::Brightness)
            op.amount = rstd::cmp::max(0., 1. + (x.amount - 1) * left + (y.amount - 1) * right);
        if (kind == FilterOperation::Kind::DropShadow) {
            op.offset = { x.offset.x * left + y.offset.x * right, x.offset.y * left + y.offset.y * right };
            op.color = Some(combine_color(*x.color, *y.color, left, right));
        }
        result.push(rstd::move(op));
    }
    return FilterList(rstd::move(result));
}

struct Decomposition {
    Scalar angle, scale_x, scale_y, shear;
};
auto decompose(LinearTransform m) -> Decomposition {
    const auto sx = f64(m.a).hypot(f64(m.b)).to_primitive() * (m.determinant() < 0 ? -1 : 1);
    const auto cos = m.a / sx, sin = m.b / sx;
    return { f64(sin).atan2(f64(cos)).to_primitive() * 57.29577951308232, sx, cos * m.d - sin * m.c, cos * m.c + sin * m.d };
}

auto interpolate_linear(const TransformList &from, const TransformList &to, Scalar t) -> LinearTransform {
    const auto &a = from.linear, &b = to.linear;
    if ((from.rotation || to.rotation) && (from.rotation || a.identity()) && (to.rotation || b.identity()))
        return rotation(mix((from.rotation ? *from.rotation : 0.), (to.rotation ? *to.rotation : 0.), t));
    if (a == b)
        return a;
    if (!a.b && !a.c && !b.b && !b.c)
        return { mix(a.a, b.a, t), 0, 0, mix(a.d, b.d, t) };
    if (!a.invertible() || !b.invertible())
        return t < .5 ? a : b;
    auto left = decompose(a), right = decompose(b);
    if (left.angle - right.angle > 180)
        right.angle += 360;
    if (right.angle - left.angle > 180)
        left.angle += 360;
    return rotation(mix(left.angle, right.angle, t)).compose({ mix(left.scale_x, right.scale_x, t), 0, mix(left.shear, right.shear, t), mix(left.scale_y, right.scale_y, t) });
}

auto computed_frame(const StyleResolver &resolver, const AnimationValue &frame, const ComputedStyle &style, Scalar root_em, const Computation &context) -> StyleEndpoint {
    if (!frame.data->declaration)
        return frame.data->value.clone();
    const auto *declaration = &**frame.data->declaration;
    Vec<Declaration> parsed;
    if (!declaration->name.is_empty()) {
        parsed = resolver.substitute(context.node, *declaration);
        const auto property = declaration->property;
        declaration = nullptr;
        for (const auto &entry : parsed)
            if (entry.property == property && entry.resolved == Resolution::Specified)
                declaration = &entry;
        if (!declaration)
            return StyleEndpoint::read(style, frame.property);
    }
    ComputedStyle computed;
    computed.font_size = style.font_size;
    computed.color = style.color;
    LineHeight metadata;
    set_property(declaration->property, computed, metadata, *declaration, style, root_em, context);
    return StyleEndpoint::read(computed, frame.property);
}

auto computed_value(Key key, StyleEndpoint value) -> AnimationValue {
    return { key, rstd::sync::Arc<AnimationValue::Data>::make(AnimationValue::Data { rstd::move(value) }) };
}

auto interpolable(Key key, const StyleEndpoint &a, const StyleEndpoint &b) -> bool {
    if (key == Key::Filter) {
        const auto x = a.filters.items(), y = b.filters.items();
        for (usize i {}; i < rstd::cmp::min(x.len(), y.len()); ++i)
            if (x[i].kind != y[i].kind)
                return false;
        return true;
    }
    if (key == Key::Display)
        return false;
    if (key == Key::Visibility)
        return a.visibility == Visibility::Visible || b.visibility == Visibility::Visible;
    if (key == Key::Transform || key == Key::BackgroundColor)
        return true;
    const auto numeric = [](LengthUnit unit) {
        return unit == LengthUnit::Px || unit == LengthUnit::Percent;
    };
    return numeric(a.length.unit) && numeric(b.length.unit);
}
} // namespace

auto important_properties(const Cascade &cascade) -> unsigned {
    unsigned result {};
    for (auto [property, key] : animated)
        if (cascade.element[unsigned(property)].rank >= 4)
            result |= 1u << unsigned(key);
    return result;
}

auto animation_property(Property property) -> Option<TransitionProperty> {
    if (property == P::Custom)
        return Some(Key::Custom);
    for (auto entry : animated)
        if (property == entry.css)
            return Some(Key(entry.key));
    return None();
}

auto specified_frame(TransitionProperty key, rstd::sync::Arc<Declaration> entry) -> AnimationValue {
    return { key, rstd::sync::Arc<AnimationValue::Data>::make(AnimationValue::Data { .declaration = Some(rstd::move(entry)) }) };
}

auto StyleEndpoint::read(const ComputedStyle &style, Key key) -> StyleEndpoint {
    if (key == Key::Filter) {
        for (const auto &op : style.filters.items()) {
            if (op.kind != FilterOperation::Kind::DropShadow || op.color)
                continue;
            Vec<FilterOperation> resolved;
            for (auto filter : style.filters.items()) {
                if (filter.kind == FilterOperation::Kind::DropShadow && !filter.color)
                    filter.color = Some(Color(style.color));
                resolved.push(rstd::move(filter));
            }
            return { .filters = FilterList(rstd::move(resolved)) };
        }
        return { .filters = style.filters.clone() };
    }
    if (key == Key::Display)
        return { .display = style.display };
    if (key == Key::Visibility)
        return { .visibility = style.visibility };
    if (key == Key::Transform) {
        StyleEndpoint endpoint;
        if (style.transform)
            endpoint.transform = Some(TransformList(**style.transform));
        return endpoint;
    }
    if (key == Key::BackgroundColor)
        return { .color = style.background };
    return { .length = dimension(style, key) };
}

void StyleEndpoint::write(ComputedStyle &style, Key key) const {
    if (key == Key::Transform) {
        if (transform)
            style.transform = Some(Box<TransformList>::make(*transform));
        else
            style.transform = None();
    } else if (key == Key::Filter)
        style.filters = filters.clone();
    else if (key == Key::Display)
        style.display = display;
    else if (key == Key::Visibility)
        style.visibility = visibility;
    else if (key == Key::BackgroundColor)
        style.background = color;
    else
        dimension(style, key) = length;
}

auto StyleEndpoint::text(Key key) const -> String {
    if (key != Key::Transform && key != Key::Filter && key != Key::BackgroundColor && key != Key::Display && key != Key::Visibility)
        return length.computed_value();
    if (key == Key::Transform && transform) {
        if (transform->rotation)
            return rstd::format("rotate({}deg)", *transform->rotation);
        if (transform->linear.identity() && transform->scale_z == 1 && transform->x_from_y == Length {} && transform->y_from_x == Length {})
            return rstd::format("translate({}, {})", transform->x.computed_value(), transform->y.computed_value());
    }
    ComputedStyle style;
    write(style, key);
    return style.property_value(transition_name(key), Some(Size {}));
}

auto StyleEndpoint::compose(Key key, StyleEndpoint value, AnimationTiming::Composite mode) const -> StyleEndpoint {
    using Composite = AnimationTiming::Composite;
    if (key == Key::Filter && mode == Composite::Add) {
        Vec<FilterOperation> list;
        for (const auto &op : filters.items())
            list.push(FilterOperation(op));
        for (const auto &op : value.filters.items())
            list.push(FilterOperation(op));
        return { .filters = FilterList(rstd::move(list)) };
    }
    if (mode == Composite::Replace || !interpolable(key, *this, value) || key == Key::Visibility)
        return value;
    if (key == Key::Filter)
        return { .filters = combine_filters(filters, value.filters, 1, 1) };
    if (key == Key::BackgroundColor)
        return { .color = combine_color(color, value.color, 1, 1) };
    if (key != Key::Transform)
        return { .length = length.combine(value.length, 1, 1) };
    if (!transform)
        return value;
    if (!value.transform)
        return clone();
    const auto &a = *transform, &b = *value.transform;
    TransformList result;
    if (mode == Composite::Add) {
        result.linear = a.linear.compose(b.linear);
        result.scale_z = a.scale_z * b.scale_z;
        result.x = a.x.combine(b.x, 1, a.linear.a).combine(b.y_from_x, 1, a.linear.c);
        result.y = a.y.combine(b.y, 1, a.linear.d).combine(b.x_from_y, 1, a.linear.b);
        result.x_from_y = a.x_from_y.combine(b.x_from_y, 1, a.linear.a).combine(b.y, 1, a.linear.c);
        result.y_from_x = a.y_from_x.combine(b.y_from_x, 1, a.linear.d).combine(b.x, 1, a.linear.b);
    } else {
        result.x = a.x.combine(b.x, 1, 1);
        result.y = a.y.combine(b.y, 1, 1);
        result.x_from_y = a.x_from_y.combine(b.x_from_y, 1, 1);
        result.y_from_x = a.y_from_x.combine(b.y_from_x, 1, 1);
        result.scale_z = a.scale_z + b.scale_z - 1;
        if (!a.linear.b && !a.linear.c && !b.linear.b && !b.linear.c && !a.rotation && !b.rotation)
            result.linear = { a.linear.a + b.linear.a - 1, 0, 0, a.linear.d + b.linear.d - 1 };
        else if (a.linear.invertible() && b.linear.invertible()) {
            const auto u = decompose(a.linear), v = decompose(b.linear);
            result.linear = rotation(u.angle + v.angle).compose({ u.scale_x + v.scale_x - 1, 0, u.shear + v.shear, u.scale_y + v.scale_y - 1 });
        } else
            return value;
        result.linear.collapsed_depth = !result.scale_z;
    }
    if ((a.rotation || a.linear.identity()) && (b.rotation || b.linear.identity()) && (a.rotation || b.rotation))
        result.rotation = Some((a.rotation ? *a.rotation : 0.) + (b.rotation ? *b.rotation : 0.));
    return { .transform = Some(rstd::move(result)) };
}

auto StyleEndpoint::interpolate(Key key, const StyleEndpoint &to, Scalar progress) const -> StyleEndpoint {
    if (key == Key::Display && progress > 0 && progress < 1 && (display == Display::None || to.display == Display::None))
        return (display == Display::None ? to : *this).clone();
    if (key == Key::Visibility && interpolable(key, *this, to)) {
        if (progress > 0 && progress < 1)
            return { .visibility = Visibility::Visible };
        return (progress <= 0 ? *this : to).clone();
    }
    if (key == Key::Transform) {
        if (!transform && !to.transform)
            return {};
        const TransformList identity;
        const auto &a = transform ? *transform : identity;
        const auto &b = to.transform ? *to.transform : identity;
        TransformList result {
            interpolate_linear(a, b, progress),
            a.x.interpolate(b.x, progress),
            a.y.interpolate(b.y, progress),
            a.x_from_y.interpolate(b.x_from_y, progress),
            a.y_from_x.interpolate(b.y_from_x, progress),
            mix(a.scale_z, b.scale_z, progress)
        };
        result.linear.collapsed_depth = !result.scale_z;
        if ((a.rotation || !transform) && (b.rotation || !to.transform))
            result.rotation = Some(mix((a.rotation ? *a.rotation : 0.), (b.rotation ? *b.rotation : 0.), progress));
        return { .transform = Some(rstd::move(result)) };
    }
    if (key == Key::BackgroundColor)
        return { .color = combine_color(color, to.color, 1 - progress, progress) };
    if (!interpolable(key, *this, to))
        return (progress < .5 ? *this : to).clone();
    if (key == Key::Filter)
        return { .filters = combine_filters(filters, to.filters, 1 - progress, progress) };
    auto size = length.interpolate(to.length, progress);
    if ((key == Key::Width || key == Key::Height) && size.unit == LengthUnit::Px)
        size.value = rstd::cmp::max(0., size.value);
    return { .length = size };
}

void StyleEffects::begin(const Document &document, rstd::uint64_t removal_revision) {
    changes.clear();
    if (!active.is_empty())
        active.retain([&](NodeId id, const Element &entry) {
            if (entry.owner != &document || document.handle(id) != entry.target)
                return false;
            if (document.removed_since(id, removal_revision))
                for (const auto &track : entry.tracks)
                    if (track.sample.transition)
                        changes.push({ entry.target, { track.sample.property } });
            return true;
        });
}

auto StyleEffects::set(const Document &document, NodeId id, StyleSample sample) -> bool {
    if (!document.contains(id))
        return false;
    const auto target = document.handle(id);
    const auto same = [](const auto &a, const auto &b) {
        return a && b ? &*a->data == &*b->data : !a && !b;
    };
    const auto same_stack = [&](const auto &a, const auto &b) {
        if (a.len() != b.len())
            return false;
        for (usize i {}; i < a.len(); ++i) {
            const auto &x = a[i], &y = b[i];
            if (x.progress != y.progress || x.from_composite != y.from_composite || x.to_composite != y.to_composite ||
                !same(x.from, y.from) || !same(x.to, y.to))
                return false;
        }
        return true;
    };
    const bool clear = sample.stack.is_empty();
    if (auto entry = active.get_mut(id); entry && (*entry)->owner == &document && (*entry)->target == target) {
        for (auto &track : (*entry)->tracks) {
            auto &old = track.sample;
            if (old.property != sample.property || old.custom_name != sample.custom_name)
                continue;
            if (old.transition == sample.transition && same_stack(old.stack, sample.stack))
                return false;
            old = rstd::move(sample);
            return true;
        }
        if (!clear)
            (*entry)->tracks.push({ rstd::move(sample) });
    } else if (!clear) {
        Element item { &document, target };
        item.tracks.push({ rstd::move(sample) });
        active.insert(NodeId(id), rstd::move(item));
    }
    return !clear;
}

auto StyleEffects::underlying(NodeId id, Key property) const -> const StyleEndpoint * {
    if (auto entry = active.get(id))
        for (const auto &track : (*entry)->tracks)
            if (track.sample.property == property && track.base)
                return &*track.base;
    return nullptr;
}

void StyleEffects::apply_variables(NodeId id, Cascade &cascade) const {
    if (active.is_empty())
        return;
    if (auto entry = active.get(id)) {
        for (const auto &track : (*entry)->tracks) {
            const auto &sample = track.sample;
            if (sample.property != Key::Custom)
                continue;
            for (const auto &step : sample.stack) {
                const auto &value = step.progress < .5 ? step.from : step.to;
                if (!value || !value->data->declaration)
                    continue;
                const auto &declaration = **value->data->declaration;
                auto *winner = cascade.target(declaration);
                if (winner->rank < 4)
                    winner->declaration = &declaration;
            }
        }
    }
}

auto StyleEffects::resolve(const StyleResolver &resolver, const Document &document, NodeId id, const ComputedStyle *previous,
                           ComputedStyle &style, bool parent_rendered, unsigned important, Scalar root_em, const Computation &context) -> bool {
    auto entry = active.get_mut(id);
    bool exiting {};
    if (parent_rendered && previous && style.display == Display::None) {
        const auto display = style.transition.matching(Key::Display);
        if (display && display->discrete && display->duration_ms + display->delay_ms > 0) {
            exiting = previous->display != Display::None;
            if (entry)
                for (const auto &track : (*entry)->tracks)
                    if (track.sample.property == Key::Display) {
                        const auto &sample = track.sample;
                        if (sample.transition && !sample.stack.is_empty())
                            exiting = true;
                        else if (track.base && track.base->display == Display::None)
                            exiting = false;
                    }
        }
    }
    const bool rendered = parent_rendered && (style.display != Display::None || exiting);
    if (previous && (style.transition.enabled() || previous->transition.enabled())) {
        for (const auto &entry : animated) {
            const auto key = entry.key;
            const auto old = previous->transition.matching(key);
            const auto next = rendered ? style.transition.matching(key) : Option<Transition> {};
            const bool had = old && old->duration_ms + old->delay_ms > 0;
            if (!next || next->duration_ms + next->delay_ms <= 0) {
                if (had)
                    changes.push({ document.handle(id), *old });
                continue;
            }
            const auto before = StyleEndpoint::read(*previous, key);
            const auto *base = underlying(id, key);
            const auto after = StyleEndpoint::read(style, key);
            if ((base ? *base : before) == after)
                continue;
            if (before == after || (!next->discrete && !interpolable(key, before, after))) {
                if (had)
                    changes.push({ document.handle(id), *next });
                continue;
            }
            changes.push({ document.handle(id), *next, Some(computed_value(key, before.clone())), Some(computed_value(key, after.clone())) });
        }
    }
    if (!entry)
        return exiting;
    auto &tracks = (*entry)->tracks;
    tracks.retain([](const auto &track) {
        return !track.sample.stack.is_empty();
    });
    if (tracks.is_empty()) {
        active.remove(id);
        return exiting;
    }
    for (auto &track : tracks) {
        const auto &s = track.sample;
        if (s.property == Key::Custom)
            continue;
        track.base = Some(StyleEndpoint::read(style, s.property));
        if (!s.transition && (important & (1u << unsigned(s.property))))
            continue;
        auto value = track.base->clone();
        const auto resolve = [&](const Option<AnimationValue> &frame, AnimationTiming::Composite mode) {
            if (!frame)
                return value.clone();
            return value.compose(s.property, computed_frame(resolver, *frame, style, root_em, context), mode);
        };
        for (const auto &sample : s.stack) {
            const auto a = resolve(sample.from, sample.from_composite);
            const auto b = resolve(sample.to, sample.to_composite);
            value = a.interpolate(s.property, b, sample.progress);
        }
        value.write(style, s.property);
    }
    return exiting;
}

} // namespace veccss::css

namespace veccss {
AnimationValue::AnimationValue(TransitionProperty key, rstd::sync::Arc<Data> entry) : property(key), data(rstd::move(entry)) {}
AnimationValue::AnimationValue(AnimationValue &&) noexcept = default;
auto AnimationValue::operator=(AnimationValue &&) noexcept -> AnimationValue & = default;
AnimationValue::~AnimationValue() = default;
auto AnimationValue::clone() const -> AnimationValue { return { property, data.clone() }; }

auto AnimationValue::properties() -> Vec<ref<str>> {
    Vec<ref<str>> names;
    names.push("margin"_str);
    names.push("inset"_str);
    for (const auto &entry : css::animated)
        names.push(transition_name(entry.key));
    return names;
}

auto AnimationValue::parse(ref<str> name, ref<str> value) -> Vec<AnimationValue> {
    auto list = css::property_declarations(name, value, false);
    Vec<AnimationValue> values;
    for (auto &entry : list) {
        auto key = css::animation_property(entry.property);
        if (!key || entry.resolved != css::Resolution::Specified)
            return {};
        values.push(css::specified_frame(*key, rstd::sync::Arc<css::Declaration>::make(rstd::move(entry))));
    }
    return values;
}

auto AnimationValue::name() const -> ref<str> {
    return property == TransitionProperty::Custom ? (**data->declaration).name.as_str() : transition_name(property);
}

auto AnimationValue::text() const -> String {
    if (data->declaration)
        return (**data->declaration).value.clone();
    return data->value.text(property);
}

auto AnimationValue::equivalent(const AnimationValue &other) const -> bool {
    return property == other.property && !data->declaration && !other.data->declaration && data->value == other.data->value;
}
} // namespace veccss
