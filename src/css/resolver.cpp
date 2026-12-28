module veccss;
import rstd;
#if LITO_FEAT_CSSOM || LITO_FEAT_INCREMENTAL_STYLE
import :css.inline_cache;
#endif
import :model;
import :css;
import :css.resolver;
import :css.rule_index;
import :css.tokenizer;
import :css.selector;
import :css.property;
import :css.values;
import :css.declaration;
import :css.cascade;
#if LITO_FEAT_INCREMENTAL_STYLE
import :css.effects;
#endif

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::css {

auto StylePass::inline_style(NodeId id, Option<ref<str>> value) -> const Vec<Declaration> * {
#if LITO_FEAT_CSSOM || LITO_FEAT_INCREMENTAL_STYLE
    if (inline_cache) {
        if (value)
            return &inline_cache->properties(id, *value);
        inline_cache->remove(id);
        return nullptr;
    }
#endif
    if (!value)
        return nullptr;
    local_style = inline_properties(*value);
    return &local_style;
}

StyleResolver::StyleResolver() { defaults.border_width = { { 3 }, { 3 }, { 3 }, { 3 } }; }

void StyleResolver::resize(usize count) {
    styles.resize_with(count, [] {
        return ComputedStyle {};
    });
    metadata_.resize_with(count, [] {
        return Metadata {};
    });
}

void StyleResolver::prepare(const Document &document, slice<StyleSheet> sheets, Option<Scalar> width,
                            Option<Scalar> height, Option<ref<RuleIndex::Observe>> observe) {
    defaults.font_family = document.is_html_document(document.root()) ? String::make("Times New Roman"_str) : String {};
    viewport = { width.unwrap_or(0.), height.unwrap_or(0.) };
    rules.rebuild(sheets, width, observe);
}

void StyleResolver::reset_root() {
    has_root = false;
    root_em = defaults.font_size;
}

auto StyleResolver::variable(NodeId id, ref<str> name) const -> Option<ref<str>> {
    while (id != no_node) {
        const auto &info = metadata_[usize(id)];
        for (const auto &entry : info.variables)
            if (entry.name.as_str() == name)
                return entry.value ? Some(entry.value->as_str()) : None<ref<str>>();
        id = info.variable_parent;
    }
    return None();
}

struct StyleResolver::Substitution {
    const StyleResolver &styles;
    NodeId parent;
    slice<Winner> variables;
    Vec<Variable> &locals;
    Vec<usize> active;

    auto evaluate(usize index, unsigned depth) -> Option<ref<str>> {
        auto &entry = locals[index];
        if (entry.state == Variable::Visiting) {
            bool cycle {};
            for (auto i : active) {
                cycle |= i == index;
                if (cycle)
                    locals[i].state = Variable::Cyclic;
            }
        }
        if (entry.state == Variable::Cyclic)
            return None();
        if (entry.state == Variable::Pending) {
            const auto &declaration = *variables[index].declaration;
            entry.state = Variable::Visiting;
            active.push(usize(index));
            if (declaration.resolved == Resolution::Specified)
                entry.value = expand(declaration.value.as_str(), depth);
            else if (declaration.resolved != Resolution::Initial)
                if (auto inherited = styles.variable(parent, entry.name.as_str()))
                    entry.value = Some(String::make(*inherited));
            active.pop();
            if (entry.state == Variable::Cyclic)
                entry.value = None();
            entry.state = Variable::Done;
        }
        return entry.value ? Some(entry.value->as_str()) : None<ref<str>>();
    }

    auto lookup(ref<str> name, unsigned depth) -> Option<ref<str>> {
        for (usize i {}; i < locals.len(); ++i)
            if (locals[i].name.as_str() == name)
                return evaluate(i, depth);
        return styles.variable(parent, name);
    }

    auto expand(ref<str> text, unsigned depth = 0) -> Option<String> {
        constexpr usize limit { 1 << 20 };
        if (depth > 64 || text->len() > limit)
            return None();
        Tokenizer cursor { text };
        String result;
        usize start {};
        while (auto token = next_variable(cursor)) {
            result.push_str(cursor.view(start, token->start));
            cursor.skip_space();
            const auto name = cursor.identifier();
            if (!name || (!token->environment && !custom_name(name->as_str())))
                return None();
            cursor.skip_space();
            auto value = token->environment ? environment_value(name->as_str()) : lookup(name->as_str(), depth + 1);
            if (token->environment) {
                while (!cursor.end() && cursor.peek() != ')' && cursor.peek() != ',') {
                    if (!rstd::from_str<u32>(cursor.read_components(",)"_str, true)))
                        return None();
                    cursor.skip_space();
                    value = None();
                }
            }
            Option<String> fallback;
            if (cursor.take(',')) {
                const auto raw = cursor.read_components(")"_str);
                if (!value || !active.is_empty())
                    fallback = expand(raw, depth + 1);
            }
            if (!cursor.take(')') || (!value && !fallback))
                return None();
            const auto replacement = value ? *value : fallback->as_str();
            if (result.len() + replacement->len() > limit)
                return None();
            result.push_str(replacement);
            start = cursor.position();
        }
        result.push_str(cursor.view(start, cursor.position()));
        return Some(rstd::move(result));
    }

    auto declarations(const Declaration &source) -> Vec<Declaration> {
        Vec<Declaration> parsed;
        if (auto value = expand(source.value.as_str()))
            assign_fixed(parsed, source.name.as_str(), trim(value->as_str()), source.important);
        return parsed;
    }
};

#if LITO_FEAT_INCREMENTAL_STYLE
auto StyleResolver::substitute(NodeId id, const Declaration &source) const -> Vec<Declaration> {
    Vec<Variable> locals;
    Substitution substitution { *this, id, {}, locals };
    return substitution.declarations(source);
}
#endif

auto StyleResolver::compute(Winners &cascade, ComputedStyle &style, LineHeight &metadata,
                            const ComputedStyle &parent, const LineHeight &parent_flags, NodeId variable_parent,
                            Vec<Variable> &variables, const Computation &context, bool root) -> Option<String> {
    const LineHeight default_flags;
    variables.clear();
    Substitution substitution { *this, variable_parent, cascade.variables.as_slice(), variables };
    for (const auto &winner : cascade.variables)
        variables.push({ winner.declaration->name.clone() });
    for (usize i {}; i < variables.len(); ++i)
        substitution.evaluate(i, 0);
    Vec<Declaration> expanded;
    for (auto &winner : cascade.element) {
        const auto *source = winner.declaration;
        if (!source)
            continue;
        if (source->resolved == Resolution::Revert) {
            winner.declaration = cascade.reverted(winner);
            continue;
        }
        if (source->name.is_empty())
            continue;
        auto parsed = substitution.declarations(*source);
        // Resolve a shorthand once, leaving independently overridden longhands untouched.
        for (auto &entry : parsed) {
            auto &slot = cascade.element[unsigned(entry.property)];
            auto &target = slot.declaration;
            if (!target || target->name != source->name || target->value != source->value || target->important != source->important)
                continue;
            if (entry.resolved == Resolution::Revert) {
                target = cascade.reverted(slot);
                continue;
            }
            if (expanded.is_empty())
                expanded.reserve(usize(property_count));
            expanded.push(rstd::move(entry));
            target = &expanded[expanded.len() - usize(1)];
        }
        if (winner.declaration == source)
            winner.declaration = nullptr;
    }
    style = ComputedStyle {};
    style.explicit_fill = cascade.element[unsigned(P::Fill)].declaration != nullptr;
    style.explicit_stroke = cascade.element[unsigned(P::Stroke)].declaration != nullptr;
    style.explicit_color = cascade.element[unsigned(P::Color)].declaration != nullptr;
    metadata = LineHeight {};
    auto apply = [&](Property property) {
        const auto *declaration = cascade.element[static_cast<unsigned>(property)].declaration;
        const auto resolved = declaration ? declaration->resolved : Resolution::Unset;
        if (resolved == Resolution::Specified)
            set_property(property, style, metadata, *declaration, parent, root_em, context);
        else if (resolved == Resolution::Inherit || (resolved == Resolution::Unset && inherited(property)))
            copy_property(property, style, metadata, parent, parent_flags);
        else if (property >= P::BorderTopColor && property <= P::BorderLeftColor)
            style.border_side_colors[unsigned(property) - unsigned(P::BorderTopColor)] = None();
        else
            copy_property(property, style, metadata, defaults, default_flags);
    };
    apply(P::Size);
    if (root) {
        root_em = style.font_size;
        has_root = true;
    }
    apply(P::Color);
    apply(P::Direction);
    apply(P::WritingMode);
    // Logical and physical declarations compete after resolving inherited axes and variables.
    for (unsigned p = unsigned(P::InlineSize); p < property_count; ++p) {
        const auto &logical = cascade.element[p];
        if (!logical.declaration)
            continue;
        auto &target = cascade.element[unsigned(physical_property(Property(p), style.writing_mode, style.direction))];
        if (logical.outranks(target))
            target = logical;
    }
    for (unsigned p {}; p < unsigned(P::InlineSize); ++p) {
        const auto property = Property(p);
        if (property != P::Size && property != P::Color && property != P::Direction && property != P::WritingMode)
            apply(property);
    }
    if (scrollable(style.overflow_x) || scrollable(style.overflow_y)) {
        if (style.is_table()) {
            if (style.overflow_x != Overflow::Hidden || style.overflow_y != Overflow::Hidden)
                style.overflow_x = style.overflow_y = Overflow::Visible;
        } else {
            if (style.overflow_x == Overflow::Visible)
                style.overflow_x = Overflow::Auto;
            if (style.overflow_y == Overflow::Visible)
                style.overflow_y = Overflow::Auto;
        }
    }
    style.border_color = style.color;
    const auto first_color = style.border_color_at(0);
    if (first_color == style.border_color_at(1) && first_color == style.border_color_at(2) &&
        first_color == style.border_color_at(3)) {
        style.border_color = first_color;
        for (auto &side : style.border_side_colors)
            side = None();
    }
    auto invisible = [](BorderStyle edge) {
        return edge == BorderStyle::None || edge == BorderStyle::Hidden;
    };
    if (invisible(style.border_style[0]))
        style.border_width.top = {};
    if (invisible(style.border_style[1]))
        style.border_width.right = {};
    if (invisible(style.border_style[2]))
        style.border_width.bottom = {};
    if (invisible(style.border_style[3]))
        style.border_width.left = {};
    const auto &content = cascade.element[unsigned(P::Content)];
    if (content.specified() && content.declaration->quoted)
        return Some(String::make(content.value()));
    return None();
}

auto StyleResolver::generated(Option<Box<Winners>> &winners, NodeId host, bool after, const Computation &context) -> Option<Box<GeneratedText>> {
    if (!winners)
        return None();
    auto &parent = styles[usize(host)];
    ComputedStyle box;
    LineHeight metadata;
    Vec<Variable> variables;
    auto content = compute(**winners, box, metadata, parent, metadata_[usize(host)].line, host, variables, context);
    // CSSOM can read a pseudo-element even when it generates no layout fragments.
    bool participates = content && box.display != Display::None;
    if (participates && box.floating != FloatSide::None && !out_of_flow(box.position)) {
        if (content->is_empty())
            (after ? parent.after_float : parent.before_float) = Some(Box<GeneratedFloat>::make(GeneratedFloat {
                box.floating,
                box.width,
                box.height,
                box.padding,
                box.margin,
                box.border_box }));
        participates = false;
    } else if (participates && (box.atomic_inline() || out_of_flow(box.position))) {
        participates = content->is_empty();
    } else if (participates) {
        if (after && !content->is_empty() && GeneratedText::block_level(box.display) && box.clear == ClearSide::Both) {
            const bool collapses = box.white_space == WhiteSpace::Normal || box.white_space == WhiteSpace::NoWrap;
            const bool hidden_zero = box.display == Display::Block && box.visibility == Visibility::Hidden && box.height == Length {};
            parent.clears_floats_after = hidden_zero || (collapses && trim(content->as_str())->is_empty());
        }
        participates = content->is_empty() ? GeneratedText::block_level(box.display) : box.display == Display::Inline;
    }
    const bool specified = content.is_some();
    return Some(Box<GeneratedText>::make(GeneratedText {
        rstd::move(content).unwrap_or(String {}),
        rstd::move(box),
        specified,
        participates }));
}

auto StyleResolver::resolve(const Document &document, NodeId id, StylePass &pass) -> Resolved {
    auto &shared_hints = pass.shared_hints;
    const LineHeight default_flags;
    const auto &node = document.node(id);
    auto &info = metadata_[usize(id)];
    info.shadow = node.host != no_node ? id : node.parent == no_node ? no_node
                                                                     : metadata_[usize(node.parent)].shadow;
    const auto tree_parent = node.parent_or_host();
    info.ancestry = tree_parent == no_node ? 0 : metadata_[usize(tree_parent)].ancestry;
    auto parent_id = document.assigned_slot(id);
    if (parent_id == no_node)
        parent_id = tree_parent;
    if (parent_id != no_node && document.node(parent_id).host != no_node)
        parent_id = document.node(parent_id).host;
    const auto &parent = parent_id == no_node ? defaults : styles[usize(parent_id)];
    const auto &parent_flags = parent_id == no_node ? default_flags : metadata_[usize(parent_id)].line;
    Vec<Declaration> hints;
    Cascade cascade;
    if (node.kind == NodeKind::Element) {
        rules.match(document, id, info.shadow, info.ancestry, cascade, pass.relative);
        if (const auto shared = document.table_hint(id)) {
            if (!shared_hints.get(*shared))
                shared_hints.insert(String::make(*shared), inline_declarations(*shared));
            offer(cascade, **shared_hints.get(*shared), 1);
        }
        if (!node.hint.is_empty())
            hints = inline_declarations(node.hint.as_str());
        if (node.ns == Namespace::Svg) {
            if (node.name.as_str() == "path"_str)
                if (auto data = document.unqualified_attribute(id, "d"_str))
                    hints.push({ .property = P::PathData, .value = String::make(*data), .resolved = Resolution::Specified, .quoted = true });
            for (const auto name : { "color"_str, "fill"_str, "stroke"_str }) {
                if (auto value = document.unqualified_attribute(id, name))
                    assign(hints, name, trim(*value), false);
            }
        }
        if (node.is_svg_viewport()) {
            if (node.parent == no_node || document.node(node.parent).kind != NodeKind::Document) {
                if (svg_viewport_defaults.is_empty())
                    svg_viewport_defaults = inline_declarations("overflow:hidden"_str);
                offer(cascade, svg_viewport_defaults, 0);
            }
            if (auto overflow = document.unqualified_attribute(id, "overflow"_str))
                assign(hints, "overflow"_str, trim(*overflow), false);
            for (const auto name : { "width"_str, "height"_str }) {
                const auto value = trim(document.unqualified_attribute(id, name).unwrap_or(""_str));
                if (value->is_empty())
                    continue;
                if (auto number = numeric(value); number && number->length == value->len()) {
                    assign(hints, name, rstd::format("{}px", value).as_str(), false);
                    continue;
                }
                assign(hints, name, value, false);
            }
        }
        if (!hints.is_empty())
            offer(cascade, hints, 1);
        if (const auto *declarations = pass.inline_style(id, document.unqualified_attribute(id, "style"_str)))
            offer(cascade, *declarations, 2, {}, true);
    }

    auto &style = styles[usize(id)];
#if LITO_FEAT_INCREMENTAL_STYLE
    if (pass.track_transitions && (style.transition.enabled() ||
                                   cascade.element[unsigned(P::TransitionDuration)].declaration || cascade.element[unsigned(P::TransitionDelay)].declaration))
        pass.previous = Some(rstd::move(style));
    else
        pass.previous = None();
    if (pass.effects && node.kind == NodeKind::Element)
        pass.effects->apply_variables(id, cascade);
#endif
    info.variable_parent = parent_id != no_node && metadata_[usize(parent_id)].variables.is_empty()
                               ? metadata_[usize(parent_id)].variable_parent
                               : parent_id;
    info.box_parent = parent.display == Display::Contents ? metadata_[usize(parent_id)].box_parent : parent_id;
    const auto &box_parent = info.box_parent == no_node ? defaults : styles[usize(info.box_parent)];
    const bool root = !has_root && node.kind == NodeKind::Element && node.parent == document.root();
    Computation context { viewport, parent_id == no_node ? viewport : metadata_[usize(parent_id)].container, &document, id };
    compute(cascade, style, info.line, parent, parent_flags, info.variable_parent, info.variables, context, root);
    Resolved resolved { style.display != Display::None, cascade.element[unsigned(P::Opacity)].rank < 4 };
#if LITO_FEAT_INCREMENTAL_STYLE
    if (pass.effects && node.kind == NodeKind::Element) {
        const auto important = important_properties(cascade);
        resolved.accepts_display = !(important & (1u << unsigned(TransitionProperty::Display)));
        resolved.exiting = pass.effects->resolve(*this, document, id, pass.previous ? &*pass.previous : nullptr, style, pass.parent_rendered, important, root_em, context);
    }
    style.display_inert = parent.display_inert || (!resolved.displayed && style.display != Display::None);
#endif
    if (style.display == Display::Contents && node.kind == NodeKind::Element) {
        const auto tag = node.name.as_str();
        if (node.parent == document.root())
            style.display = Display::Block;
        else if (node.role != ContentRole::Normal ||
                 (node.is_html() && (tag == "wbr"_str || tag == "meter"_str || tag == "audio"_str ||
                                     tag == "video"_str || tag == "canvas"_str || tag == "object"_str ||
                                     tag == "embed"_str || tag == "input"_str)))
            style.display = Display::None;
    }
    if (node.role != ContentRole::Normal && node.role != ContentRole::LineBreak) {
        if (style.display == Display::Table)
            style.display = Display::Block;
        else if (style.display == Display::InlineTable ||
                 (style.display >= Display::TableHeaderGroup && style.display <= Display::TableCaption))
            style.display = Display::Inline;
    }
    if (node.kind == NodeKind::Document)
        style.display = Display::Block;
    else if (node.kind == NodeKind::DocumentType || (node.is_character_data() && !node.is_text()))
        style.display = Display::None;
    else if (node.is_text())
        style.vertical_align = parent.vertical_align;
    else if (out_of_flow(style.position) || style.floating != FloatSide::None || box_parent.is_flex() || box_parent.is_grid())
        style.display = style.blockified();
    if (!style.atomic_inline() && style.floating == FloatSide::None && !out_of_flow(style.position)) {
        style.underline |= parent.underline;
        style.strike |= parent.strike;
    }
    if (style.container_type != ContainerType::Normal && style.display != Display::Contents && style.display != Display::Inline) {
        const bool both = style.container_type == ContainerType::Size;
        const bool vertical = style.writing_direction().vertical();
        if ((both || !vertical) && style.width.unit == LengthUnit::Px)
            context.container.width = style.width.value;
        if ((both || vertical) && style.height.unit == LengthUnit::Px)
            context.container.height = style.height.value;
    }
    info.container = context.container;
    style.before = generated(cascade.parts[unsigned(PseudoElement::Before)], id, false, context);
    style.after = generated(cascade.parts[unsigned(PseudoElement::After)], id, true, context);
    if (node.role == ContentRole::Progress) {
        auto background = [&](PseudoElement part) {
            auto &winners = cascade.parts[unsigned(part)];
            if (!winners)
                return Color {};
            ComputedStyle box;
            LineHeight metadata;
            Vec<Variable> variables;
            compute(**winners, box, metadata, style, info.line, id, variables, context);
            return box.display == Display::None || box.visibility != Visibility::Visible ? Color {} : box.background;
        };
        style.progress_track = background(PseudoElement::ProgressBar);
        style.progress_value = background(PseudoElement::ProgressValue);
    }
    return resolved;
}

} // namespace veccss::css
