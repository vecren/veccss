module veccss;
import :model;
import :css;
import :css.tokenizer;
import :css.selector;
import :css.property;
import :css.values;
import :css.declaration;
import :css.stylesheet;
import :css.cascade;
import rstd;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
using namespace css;

struct StyleCache::State {
    using Sheet = rstd::sync::Arc<StyleSheet::State>;
    struct Candidate {
        const Rule *rule;
        const Selector *selector;
        unsigned origin;
        usize order;
        NodeHandle scope;
        rstd::uint64_t ancestors {};
    };
    using Bucket = Vec<Candidate>;
    using IndexMap = rstd::collections::HashMap<String, Bucket>;
    struct Variable {
        String name;
        Option<String> value;
        enum { Pending,
               Visiting,
               Done,
               Cyclic } state { Pending };
    };
    struct Flags {
        LineHeight line;
        Vec<Variable> variables;
        NodeId variable_parent { no_node }, box_parent { no_node };
        rstd::uint64_t generation {}, parent_version {}, children_version {}, subtree_revision {}, ancestry {};
        NodeId parent { no_node }, previous { no_node };
        NodeId shadow { no_node };
        bool last {}, dirty {}, siblings {}, children_changed {}, new_text {}, checked_radio {};
        Option<bool> validity;
        Scalar base_opacity { 1 };
        bool rendered {};
    };
    const Document *owner {};
    rstd::uint64_t radio_revision {};
    rstd::uint64_t revision {};
    Option<Scalar> width, height;
    Vec<Sheet> sources;
    Vec<NodeHandle> scopes;
    Vec<bool> applicability;
    IndexMap tags, classes, ids;
    Bucket universal;
    unsigned adjacent {};
    bool first_child {}, last_child {}, empty_selector {};
    bool validity_selector {};
    bool focus_selector {}, within_selector {}, hover_selector {}, active_selector {}, focus_visible {};
    Vec<NodeHandle> focus_chain, within_chain, hover_chain, active_chain;
    Vec<const Compound *> forward_siblings, reverse_siblings, filtered_siblings;
    RelativeAnchors anchors;
    Vec<ComputedStyle> styles;
    Vec<OpacityChange> opacity_changes;
    Vec<Option<StyleDeclaration>> inline_styles;
    struct OpacityEffect {
        const Document *owner;
        NodeHandle target;
        OpacitySample sample;
        Scalar base { 1 };
    };
    rstd::collections::HashMap<NodeId, OpacityEffect> opacity_effects;
    Vec<Flags> flags;
    Vec<NodeId> pending, groups_changed;
    ComputedStyle defaults;
    Scalar root_em { defaults.font_size };
    bool has_root {};

    State() { defaults.border_width = { { 3 }, { 3 }, { 3 }, { 3 } }; }

    auto inline_style(const Document &document, NodeId id) -> StyleDeclaration & {
        if (inline_styles.len() <= usize(id))
            inline_styles.resize_with(usize(id) + usize(1), [] {
                return None<StyleDeclaration>();
            });
        auto &cached = inline_styles[usize(id)];
        const auto source = document.unqualified_attribute(id, "style"_str).unwrap_or(""_str);
        if (!cached || cached->state_->source.as_str() != source)
            cached = Some(StyleDeclaration(source));
        return *cached;
    }

    void commit_style(Document &document, NodeId id, StyleDeclaration &style) {
        style.state_->source = style.css_text();
        document.set_attribute(id, "style"_str, style.state_->source.as_str());
        invalidate(id);
    }

    auto current(slice<StyleSheet> sheets, Option<Scalar> viewport_width) const -> bool {
        if (width != viewport_width || sources.len() != sheets.len())
            return false;
        for (usize i {}; i < sheets.len(); ++i)
            if (!Sheet::ptr_eq(sources[i], sheets[i].state_) || scopes[i] != sheets[i].scope() ||
                applicability[i] != sheets[i].applies())
                return false;
        return true;
    }

    void dependencies(const Selector &selector, bool nested = false) {
        unsigned chain {};
        for (const auto &part : selector.compounds) {
            chain = part.relation == Relation::Adjacent ? chain + 1 : 0;
            if (part.relation == Relation::Subsequent || (nested && chain))
                adjacent = ~0u;
            adjacent = rstd::cmp::max(adjacent, chain);
            for (const auto &condition : part.conditions) {
                first_child |= condition.match == Match::FirstChild;
                last_child |= condition.match == Match::LastChild;
                empty_selector |= condition.match == Match::Empty;
                focus_selector |= condition.match == Match::Focus || condition.match == Match::FocusVisible;
                within_selector |= condition.match == Match::FocusWithin;
                hover_selector |= condition.match == Match::Hover;
                active_selector |= condition.match == Match::Active;
                validity_selector |= condition.match == Match::Valid || condition.match == Match::Invalid;
            }
            for (const auto &predicate : part.predicates) {
                if (predicate.kind == Function::Nth) {
                    (predicate.from_end || predicate.only ? reverse_siblings : forward_siblings).push(&part);
                    if (!predicate.arguments.is_empty())
                        filtered_siblings.push(&part);
                }
                for (const auto &argument : predicate.arguments)
                    dependencies(argument, true);
            }
        }
    }

    static auto token_bits(const IndexMap &map, ref<str> token) -> rstd::uint64_t {
        const auto hash = rstd::hash::hash_one(map.hasher(), token).to_primitive();
        return (rstd::uint64_t(1) << (hash & 63)) | (rstd::uint64_t(1) << ((hash >> 6) & 63));
    }

    void index(Candidate candidate) {
        const auto &parts = candidate.selector->compounds;
        dependencies(*candidate.selector);
        // A sibling combinator does not require its left operand to be an ancestor.
        for (usize i { 1 }; i < parts.len(); ++i) {
            if (parts[i].relation != Relation::Child && parts[i].relation != Relation::Descendant)
                continue;
            for (const auto &condition : parts[i - usize(1)].conditions) {
                if (condition.match == Match::Class)
                    candidate.ancestors |= token_bits(classes, condition.name.as_str());
                else if (condition.match == Match::Id)
                    candidate.ancestors |= token_bits(ids, condition.name.as_str());
                else if (condition.match == Match::Tag) {
                    auto tag = condition.name.clone();
                    tag.as_mut_str()->make_ascii_lowercase();
                    candidate.ancestors |= token_bits(tags, tag.as_str());
                }
            }
        }
        const Condition *key {};
        for (const auto &condition : parts[parts.len() - usize(1)].conditions) {
            if (condition.match == Match::Id || condition.match == Match::Class || condition.match == Match::Tag)
                key = &condition;
            if (condition.match == Match::Id)
                break;
        }
        if (!key) {
            universal.push(rstd::move(candidate));
            return;
        }
        auto &map = key->match == Match::Tag ? tags : key->match == Match::Id ? ids
                                                                              : classes;
        auto name = key->name.clone();
        if (key->match == Match::Tag)
            name.as_mut_str()->make_ascii_lowercase();
        if (auto bucket = map.get_mut(name))
            (*bucket)->push(rstd::move(candidate));
        else {
            Bucket entries;
            entries.push(rstd::move(candidate));
            map.insert(rstd::move(name), rstd::move(entries));
        }
    }

    auto collect_insertions(slice<StyleSheet> sheets, Vec<const Selector *> &added) const -> bool {
        if (sheets.len() != sources.len())
            return false;
        for (usize i {}; i < sheets.len(); ++i) {
            const auto &sheet = sheets[i];
            if (scopes[i] != sheet.scope() || applicability[i] != sheet.applies())
                return false;
            if (!sheet.applies() || Sheet::ptr_eq(sources[i], sheet.state_))
                continue;
            if (sheet.scope().id != no_node || !sheet.state_->collect_insertions(*sources[i], added))
                return false;
        }
        return true;
    }

    void prepare(const Document &document, slice<StyleSheet> sheets, Option<Scalar> viewport_width, bool incremental) {
        owner = &document;
        defaults.font_family = document.is_html_document(document.root()) ? String::make("Times New Roman"_str) : String {};
        width = viewport_width;
        tags.clear();
        classes.clear();
        ids.clear();
        universal.clear();
        sources.clear();
        scopes.clear();
        applicability.clear();
        adjacent = 0;
        first_child = last_child = empty_selector = false;
        validity_selector = focus_selector = within_selector = hover_selector = active_selector = false;
        if (!incremental) {
            focus_chain.clear();
            within_chain.clear();
            hover_chain.clear();
            active_chain.clear();
        }
        forward_siblings.clear();
        reverse_siblings.clear();
        filtered_siblings.clear();
        usize order {};
        for (const auto &sheet : sheets) {
            sources.push(sheet.state_.clone());
            scopes.push(sheet.scope());
            applicability.push(sheet.applies());
            if (!sheet.applies())
                continue;
            const auto &contents = *sheet.state_->contents;
            const auto origin = contents.origin == StyleOrigin::Author ? 2u : 0u;
            for (const auto &entry : sheet.state_->order) {
                for (usize i {}; i < entry.count; ++i) {
                    const auto &rule = entry.rule(contents.rules.as_slice(), i);
                    if (!rule.query.matches(width) || rule.declarations.is_empty())
                        continue;
                    for (const auto &selector : entry.prelude(rule).selectors)
                        index({ &rule, &selector, origin, order, sheet.scope() });
                    ++order;
                }
            }
        }
    }

    void match_rules(const Document &document, NodeId id, Cascade &cascade, RelativeMatches &relative) {
        auto &ancestry = flags[usize(id)].ancestry;
        const auto ancestors = ancestry;
        auto consider = [&](const Bucket &bucket) {
            for (const auto &entry : bucket) {
                if ((ancestors & entry.ancestors) != entry.ancestors)
                    continue;
                const auto &parts = entry.selector->compounds;
                const bool host = parts.len() == usize(1) && parts[usize()].host;
                if (entry.origin == 0) {
                    // The built-in HTML sheet has the HTML default namespace.
                    if (!document.node(id).is_html())
                        continue;
                } else {
                    const auto root = host ? document.node(id).shadow_root : flags[usize(id)].shadow;
                    if (entry.scope.id != root || (root != no_node && document.handle(root) != entry.scope))
                        continue;
                }
                if (matches_subject(*entry.selector, document, id, entry.scope.id, relative))
                    offer(cascade, entry.rule->declarations, host ? 3u : entry.origin, entry.selector->weight, false, entry.order, entry.selector->pseudo);
            }
        };
        auto lookup = [&](const IndexMap &map, ref<str> name) {
            ancestry |= token_bits(map, name);
            if (auto bucket = map.get(name))
                consider(**bucket);
        };
        consider(universal);
        const auto &name = document.node(id).name;
        String normalized;
        for (auto byte : name.as_str()->as_bytes())
            if (byte >= u8('A') && byte <= u8('Z')) {
                normalized = name.clone();
                normalized.as_mut_str()->make_ascii_lowercase();
                break;
            }
        lookup(tags, normalized.is_empty() ? name.as_str() : normalized.as_str());
        if (auto identifier = document.unqualified_attribute(id, "id"_str))
            lookup(ids, *identifier);
        if (auto names = document.unqualified_attribute(id, "class"_str)) {
            AttributeTokens tokens(*names);
            while (auto word = tokens.next())
                lookup(classes, *word);
        }
    }

    auto variable(NodeId id, ref<str> name) const -> Option<ref<str>> {
        while (id != no_node) {
            const auto &info = flags[usize(id)];
            for (const auto &entry : info.variables)
                if (entry.name.as_str() == name)
                    return entry.value ? Some(entry.value->as_str()) : None<ref<str>>();
            id = info.variable_parent;
        }
        return None();
    }

    struct Substitution {
        const State &styles;
        NodeId parent;
        const Winners &cascade;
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
                const auto &declaration = *cascade.variables[index].declaration;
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
    };

    auto compute(Winners &cascade, ComputedStyle &style, LineHeight &metadata,
                 const ComputedStyle &parent, const LineHeight &parent_flags, NodeId variable_parent,
                 Vec<Variable> &variables, bool root = false) -> Option<String> {
        const LineHeight default_flags;
        variables.clear();
        Substitution substitution { *this, variable_parent, cascade, variables };
        for (const auto &winner : cascade.variables)
            variables.push({ winner.declaration->name.clone() });
        for (usize i {}; i < variables.len(); ++i)
            substitution.evaluate(i, 0);
        Vec<Declaration> expanded;
        for (auto &winner : cascade.element) {
            const auto *source = winner.declaration;
            if (!source || source->name.is_empty())
                continue;
            auto value = substitution.expand(source->value.as_str());
            Vec<Declaration> parsed;
            if (value)
                assign_fixed(parsed, source->name.as_str(), trim(value->as_str()), source->important);
            // Resolve a shorthand once, leaving independently overridden longhands untouched.
            for (auto &entry : parsed) {
                auto &target = cascade.element[unsigned(entry.property)].declaration;
                if (!target || target->name != source->name || target->value != source->value || target->important != source->important)
                    continue;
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
                set_property(property, style, metadata, *declaration, parent, root_em, { width.unwrap_or(0.), height.unwrap_or(0.) });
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
            const auto compute = [](Overflow value) {
                return value == Overflow::Visible ? Overflow::Auto : value == Overflow::Clip ? Overflow::Hidden
                                                                                             : value;
            };
            style.overflow_x = compute(style.overflow_x);
            style.overflow_y = compute(style.overflow_y);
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

    auto generated(Option<Box<Winners>> &winners, NodeId host, bool after) -> Option<Box<GeneratedText>> {
        if (!winners)
            return None();
        auto &parent = styles[usize(host)];
        ComputedStyle box;
        LineHeight metadata;
        Vec<Variable> variables;
        auto content = compute(**winners, box, metadata, parent, flags[usize(host)].line, host, variables);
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
            if (after && (box.display == Display::Block || box.display == Display::Table) && box.clear == ClearSide::Both &&
                trim(content->as_str())->is_empty() && (content->is_empty() || box.white_space == WhiteSpace::Normal || box.white_space == WhiteSpace::NoWrap))
                parent.clears_floats_after = true;
            participates = !content->is_empty() && box.display == Display::Inline;
        }
        const bool specified = content.is_some();
        return Some(Box<GeneratedText>::make(GeneratedText {
            rstd::move(content).unwrap_or(String {}),
            rstd::move(box),
            specified,
            participates }));
    }

    using HintCache = rstd::collections::HashMap<String, Vec<Declaration>>;

    void resolve(const Document &document, NodeId id, RelativeMatches &relative, HintCache &shared_hints) {
        const LineHeight default_flags;
        const auto &node = document.node(id);
        flags[usize(id)].shadow = node.host != no_node ? id : node.parent == no_node ? no_node
                                                                                     : flags[usize(node.parent)].shadow;
        const auto tree_parent = node.parent_or_host();
        flags[usize(id)].ancestry = tree_parent == no_node ? 0 : flags[usize(tree_parent)].ancestry;
        auto parent_id = document.assigned_slot(id);
        if (parent_id == no_node)
            parent_id = node.parent_or_host();
        if (parent_id != no_node && document.node(parent_id).host != no_node)
            parent_id = document.node(parent_id).host;
        const auto &parent = parent_id == no_node ? defaults : styles[usize(parent_id)];
        const auto &parent_flags = parent_id == no_node ? default_flags : flags[usize(parent_id)].line;
        Vec<Declaration> hints;
        Cascade cascade;
        if (node.kind == NodeKind::Element) {
            match_rules(document, id, cascade, relative);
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
            if (document.unqualified_attribute(id, "style"_str))
                offer(cascade, inline_style(document, id).state_->entries, 2, {}, true);
            else if (usize(id) < inline_styles.len())
                inline_styles[usize(id)] = None();
        }

        auto &style = styles[usize(id)];
        auto &info = flags[usize(id)];
        info.variable_parent = parent_id != no_node && flags[usize(parent_id)].variables.is_empty()
                                   ? flags[usize(parent_id)].variable_parent
                                   : parent_id;
        info.box_parent = parent.display == Display::Contents ? flags[usize(parent_id)].box_parent : parent_id;
        const auto &box_parent = info.box_parent == no_node ? defaults : styles[usize(info.box_parent)];
        auto &metadata = info.line;
        const auto before = style.opacity;
        const bool had_transition = style.transition.includes_opacity() && style.transition.duration_ms + style.transition.delay_ms > 0;
        compute(cascade, style, metadata, parent, parent_flags, info.variable_parent, info.variables, !has_root && node.kind == NodeKind::Element && node.parent == document.root());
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
        const bool rendered = node.kind == NodeKind::Document ||
                              (style.display != Display::None && parent_id != no_node && flags[usize(parent_id)].rendered);
        if (node.kind == NodeKind::Element && info.rendered && info.generation == node.generation) {
            const auto &transition = style.transition;
            const bool allowed = rendered && transition.includes_opacity();
            if (info.base_opacity != style.opacity || (had_transition && !allowed)) {
                const bool start = allowed && transition.duration_ms + transition.delay_ms > 0 && before != style.opacity;
                if (start || had_transition)
                    opacity_changes.push({ document.handle(id), before, style.opacity, transition, !start });
            }
        }
        info.base_opacity = style.opacity;
        info.rendered = rendered;
        if (!opacity_effects.is_empty()) {
            auto effect = opacity_effects.get_mut(id);
            if (effect && (*effect)->owner == &document && (*effect)->target == document.handle(id)) {
                (*effect)->base = style.opacity;
                if (cascade.element[unsigned(P::Opacity)].rank < 4) {
                    const auto sample = (*effect)->sample;
                    const auto value = sample.underlying * style.opacity + sample.value;
                    style.opacity = rstd::cmp::min(1., rstd::cmp::max(0., value));
                }
            }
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
        // An inline descendant cannot remove an ancestor's propagated decoration.
        style.underline |= parent.underline;
        style.strike |= parent.strike;
        style.before = generated(cascade.parts[unsigned(PseudoElement::Before)], id, false);
        style.after = generated(cascade.parts[unsigned(PseudoElement::After)], id, true);
        if (node.role == ContentRole::Progress) {
            auto background = [&](PseudoElement part) {
                auto &winners = cascade.parts[unsigned(part)];
                if (!winners)
                    return Color {};
                ComputedStyle box;
                LineHeight metadata;
                Vec<Variable> variables;
                compute(**winners, box, metadata, style, flags[usize(id)].line, id, variables);
                return box.display == Display::None || box.visibility != Visibility::Visible ? Color {} : box.background;
            };
            style.progress_track = background(PseudoElement::ProgressBar);
            style.progress_value = background(PseudoElement::ProgressValue);
        }
    }

    void invalidate(NodeId id) {
        if (usize(id) < flags.len() && !flags[usize(id)].dirty) {
            flags[usize(id)].dirty = true;
            pending.push(NodeId(id));
        }
    }

    void children_changed(NodeId parent) {
        if (usize(parent) < flags.len() && !flags[usize(parent)].children_changed) {
            flags[usize(parent)].children_changed = true;
            groups_changed.push(NodeId(parent));
        }
    }

    void track_children(const Document &document, NodeId parent, bool compare) {
        const auto &children = document.node(parent).children;
        auto &version = flags[usize(parent)].children_version;
        // A child missing from this pass keeps its old version and cannot reuse its style on reattachment.
        const auto old_version = version++;
        const auto last = last_child ? edge_child(document, parent, true) : no_node;
        auto previous = no_node;
        unsigned remaining {};
        for (auto id : children) {
            const auto &node = document.node(id);
            auto &info = flags[usize(id)];
            const bool added = info.parent != parent || info.parent_version != old_version ||
                               info.generation != node.generation;
            if (compare && added) {
                invalidate(id);
                info.new_text = node.is_text();
            }
            if (node.kind == NodeKind::Element) {
                const bool edge_changed = (first_child && (info.previous == no_node) != (previous == no_node)) ||
                                          info.last != (last == id);
                if (compare) {
                    if (added || edge_changed) {
                        invalidate(id);
                        remaining = adjacent;
                    } else {
                        if (info.previous != previous)
                            remaining = adjacent;
                        if (remaining) {
                            invalidate(id);
                            --remaining;
                        }
                    }
                }
                info.previous = previous;
                info.last = last == id;
                previous = id;
            }
            if (info.generation != node.generation)
                info.rendered = false;
            info.parent = parent;
            info.parent_version = version;
            info.generation = node.generation;
        }
    }

    auto uncovered(const Document &document, NodeId id) const -> bool {
        auto parent = document.node(id).parent_or_host();
        while (parent != no_node && parent != document.root() && !flags[usize(parent)].dirty)
            parent = document.node(parent).parent_or_host();
        return parent == document.root();
    }

    void invalidate_anchor(const Document &document, NodeId id, const Vec<const Compound *> &anchors) {
        if (document.node(id).kind != NodeKind::Element || flags[usize(id)].dirty)
            return;
        for (const auto *anchor : anchors) {
            if (could_match_anchor(*anchor, document, id)) {
                invalidate(id);
                return;
            }
        }
    }

    void check_relative(const Document &document, NodeId id, bool sibling) {
        if (!flags[usize(id)].dirty && anchors.changed(document, id, sibling, revision))
            invalidate(id);
    }

    // A relative selector can change on ancestors or on preceding siblings of the changed branch.
    void invalidate_relatives(const Document &document, NodeId changed, bool structure) {
        if (anchors.nodes.is_empty() || !document.contains(changed))
            return;
        auto child = structure ? no_node : changed;
        auto parent = structure ? changed : document.node(changed).parent;
        while (parent != no_node) {
            check_relative(document, parent, false);
            if (anchors.siblings) {
                for (auto sibling : document.node(parent).children) {
                    if (sibling == child)
                        break;
                    check_relative(document, sibling, true);
                }
            }
            child = parent;
            parent = document.node(parent).parent;
        }
    }

    void expand(const Document &document) {
        const auto count = pending.len();
        for (usize i {}; i < count; ++i)
            invalidate_relatives(document, pending[i], false);
        for (auto parent : groups_changed) {
            if (!document.contains(parent))
                continue;
            invalidate_relatives(document, parent, true);
            if (empty_selector || parent == document.root() || document.node(parent).name.as_str() == "fieldset"_str) {
                const auto host = document.node(parent).host;
                invalidate(host == no_node ? parent : host);
            } else if (!forward_siblings.is_empty() || !reverse_siblings.is_empty()) {
                // An append preserves forward positions throughout the unchanged prefix.
                NodeId previous = no_node;
                bool shifted = false;
                for (auto child : document.node(parent).children) {
                    const auto &node = document.node(child);
                    if (node.kind != NodeKind::Element)
                        continue;
                    const auto &info = flags[usize(child)];
                    shifted |= info.parent != parent || info.previous != previous || info.generation != node.generation ||
                               info.parent_version != flags[usize(parent)].children_version;
                    previous = child;
                    if (shifted)
                        invalidate_anchor(document, child, forward_siblings);
                    invalidate_anchor(document, child, reverse_siblings);
                }
            }
            for (auto p = parent; p != no_node; p = document.node(p).parent)
                if (document.node(p).role == ContentRole::Select)
                    invalidate(p);
        }
        if (flags[usize(document.root())].dirty)
            return;
        Vec<NodeId> groups;
        for (usize i {}; i < pending.len(); ++i) {
            const auto id = pending[i];
            if (!document.contains(id))
                continue;
            const auto parent = document.node(id).parent;
            if (document.node(id).kind != NodeKind::Element) {
                if (empty_selector && document.node(id).is_text() && parent != no_node)
                    invalidate(parent);
                continue;
            }
            if (parent == no_node)
                continue;
            // Changes to the document element can affect rem units anywhere.
            if (parent == document.root()) {
                invalidate(parent);
                break;
            }
            if ((adjacent || !filtered_siblings.is_empty()) && !flags[usize(parent)].siblings) {
                groups.push(NodeId(parent));
                flags[usize(parent)].siblings = true;
            }
            // Changing an option can change a different option's :checked state.
            for (auto p = parent; p != no_node; p = document.node(p).parent) {
                if (document.node(p).role == ContentRole::Select)
                    invalidate(p);
                if (flags[usize(p)].dirty)
                    break;
            }
        }
        for (auto parent : groups) {
            flags[usize(parent)].siblings = false;
            if (flags[usize(parent)].dirty)
                continue;
            unsigned remaining {};
            for (auto child : document.node(parent).children) {
                if (document.node(child).kind != NodeKind::Element)
                    continue;
                if (!filtered_siblings.is_empty())
                    invalidate_anchor(document, child, filtered_siblings);
                if (flags[usize(child)].dirty)
                    remaining = adjacent;
                else if (remaining) {
                    --remaining;
                    invalidate(child);
                }
            }
        }
        if (document.has_slots()) {
            // Light children inherit through assigned slots outside their DOM ancestry.
            auto invalidate_host = [&](NodeId id) {
                if (document.contains(id))
                    invalidate(document.node(document.tree_root(id)).host);
            };
            for (auto parent : groups_changed)
                invalidate_host(parent);
            for (usize i {}; i < pending.len(); ++i)
                invalidate_host(pending[i]);
        }
        for (auto parent : groups_changed) {
            if (document.contains(parent) && !flags[usize(parent)].dirty && uncovered(document, parent))
                track_children(document, parent, true);
        }
    }

    void update_focus(const Document &document, Vec<NodeHandle> &previous, bool within) {
        Vec<NodeHandle> current;
        for (auto id = document.focused_element(); id != no_node && document.node(id).kind == NodeKind::Element;
             id = focus_parent(document, id, within))
            current.push(document.handle(id));
        update_chain(document, previous, rstd::move(current), within || focus_visible == document.focus_visible());
    }

    void update_chain(const Document &document, Vec<NodeHandle> &previous, Vec<NodeHandle> current, bool shared) {
        auto old_end = previous.len(), new_end = current.len();
        if (shared) {
            while (old_end > usize() && new_end > usize() && previous[old_end - usize(1)] == current[new_end - usize(1)]) {
                --old_end;
                --new_end;
            }
        }
        for (usize i {}; i < old_end; ++i)
            if (document.handle(previous[i].id) == previous[i])
                invalidate(previous[i].id);
        for (usize i {}; i < new_end; ++i)
            invalidate(current[i].id);
        previous = rstd::move(current);
    }

    void mark_changed(const Document &document, NodeId id) {
        while (document.contains(id)) {
            auto &stamp = flags[usize(id)].subtree_revision;
            if (stamp == revision)
                break;
            stamp = revision;
            id = document.node(id).parent_or_host();
        }
    }

    auto update(const Document &document, slice<StyleSheet> sheets, Option<Scalar> viewport_width,
                Option<Scalar> viewport_height, bool detached) -> usize {
        opacity_changes.clear();
        // A retained layout can outlive the StyleCache that produced it.
        if (!detached) {
            static rstd::sync::atomic::Atomic<u64> next { u64(1) };
            revision = next.fetch_add(u64(1), rstd::sync::atomic::Ordering::Relaxed).to_primitive();
        }
        const auto nodes = document.nodes();
        styles.resize_with(nodes.len(), [] {
            return ComputedStyle {};
        });
        flags.resize_with(nodes.len(), [] {
            return Flags {};
        });
        if (owner != &document || !current(sheets, viewport_width) || height != viewport_height) {
            Vec<const Selector *> added;
            const bool incremental = owner == &document && width == viewport_width && height == viewport_height &&
                                     !flags[usize(document.root())].dirty && collect_insertions(sheets, added);
            const bool tracked_last = last_child;
            height = viewport_height;
            prepare(document, sheets, viewport_width, incremental);
            if (!incremental || (last_child && !tracked_last)) {
                invalidate(document.root());
            } else if (!added.is_empty()) {
                RelativeMatches relative { anchors };
                auto cursor = document.subtree(document.root());
                while (auto id = cursor.next()) {
                    if (document.node(*id).kind != NodeKind::Element)
                        continue;
                    for (const auto *selector : added)
                        if (matches_subject(*selector, document, *id, no_node, relative)) {
                            invalidate(*id);
                            break;
                        }
                }
            }
        }
        // A form and its radio groups can span otherwise unrelated branches.
        if (validity_selector && !flags[usize(document.root())].dirty && (!pending.is_empty() || !groups_changed.is_empty())) {
            for (usize i {}; i < nodes.len(); ++i) {
                const auto id = NodeId(i.to_primitive());
                if (nodes[i].is_html() && flags[i].validity != document.validity(id))
                    invalidate(id);
            }
        }
        if (focus_selector)
            update_focus(document, focus_chain, false);
        if (within_selector)
            update_focus(document, within_chain, true);
        auto update_pointer = [&](slice<NodeId> targets, Vec<NodeHandle> &chain) {
            Vec<NodeHandle> current;
            for (auto id : targets)
                current.push(document.handle(id));
            update_chain(document, chain, rstd::move(current), true);
        };
        if (hover_selector)
            update_pointer(document.hovered_elements(), hover_chain);
        if (active_selector)
            update_pointer(document.pressed_elements(), active_chain);
        focus_visible = document.focus_visible();
        // Selecting one radio can silently clear :checked on a different branch.
        if (!flags[usize(document.root())].dirty && radio_revision != document.radio_revision()) {
            for (usize i {}; i < nodes.len(); ++i) {
                const auto id = NodeId(i.to_primitive());
                if (flags[i].checked_radio && document.contains(id) && !document.control_checked(id))
                    invalidate(id);
            }
        }
        radio_revision = document.radio_revision();
        if (!flags[usize(document.root())].dirty)
            expand(document);
        usize computed {};
        if (flags[usize(document.root())].dirty)
            anchors = {};
        RelativeMatches relative { anchors };
        HintCache shared_hints;
        auto resolve_subtree = [&](NodeId start) {
            auto cursor = document.shadow_including_subtree(start);
            while (auto id = cursor.next()) {
                resolve(document, *id, relative, shared_hints);
                if (!detached) {
                    if (validity_selector)
                        flags[usize(*id)].validity = document.validity(*id);
                    flags[usize(*id)].checked_radio = document.control_kind(*id) == ControlKind::Radio && document.control_checked(*id);
                    flags[usize(*id)].subtree_revision = revision;
                    track_children(document, *id, false);
                }
                ++computed;
            }
        };
        if (flags[usize(document.root())].dirty) {
            has_root = false;
            root_em = defaults.font_size;
            resolve_subtree(document.root());
        } else {
            for (auto parent : groups_changed)
                mark_changed(document, parent);
            for (auto id : pending) {
                mark_changed(document, id);
                if (!document.contains(id) || (document.node(id).kind != NodeKind::Element && !flags[usize(id)].new_text))
                    continue;
                if (uncovered(document, id))
                    resolve_subtree(id);
            }
        }
        for (auto id : pending)
            if (usize(id) < flags.len())
                flags[usize(id)].dirty = flags[usize(id)].new_text = false;
        pending.clear();
        for (auto parent : groups_changed)
            if (usize(parent) < flags.len())
                flags[usize(parent)].children_changed = false;
        groups_changed.clear();
        if (detached)
            for (usize i { 1 }; i < nodes.len(); ++i) {
                const auto id = static_cast<NodeId>(i.to_primitive());
                if (nodes[i].parent_or_host() == no_node && document.contains(id))
                    resolve_subtree(id);
            }
        return computed;
    }
};

StyleCache::StyleCache() : state_(Box<State>::make()) {}
StyleCache::~StyleCache() = default;
StyleCache::StyleCache(StyleCache &&) noexcept = default;
auto StyleCache::operator=(StyleCache &&) noexcept -> StyleCache & = default;
void StyleCache::clear() { state_ = Box<State>::make(); }
void StyleCache::invalidate(NodeId id) { state_->invalidate(id); }
void StyleCache::children_changed(NodeId parent) { state_->children_changed(parent); }
auto StyleCache::inline_style(const Document &document, NodeId id) -> const StyleDeclaration & {
    return state_->inline_style(document, id);
}
void StyleCache::set_inline_text(Document &document, NodeId id, ref<str> text) {
    auto &style = state_->inline_style(document, id);
    style = StyleDeclaration(text);
    state_->commit_style(document, id, style);
}
auto StyleCache::set_inline_property(Document &document, NodeId id, ref<str> name, ref<str> value, bool important) -> bool {
    auto &style = state_->inline_style(document, id);
    if (!style.state_->edit(name, value, important))
        return false;
    state_->commit_style(document, id, style);
    return true;
}
auto StyleCache::set_animated_opacity(const Document &document, NodeId id, Option<OpacitySample> sample) -> bool {
    if (!document.contains(id))
        return false;
    auto &effects = state_->opacity_effects;
    const auto handle = document.handle(id);
    if (sample) {
        auto old = effects.get(id);
        if (old && (*old)->owner == &document && (*old)->target == handle && (*old)->sample == *sample)
            return false;
        effects.insert(NodeId(id), State::OpacityEffect { &document, handle, *sample });
    } else if (!effects.remove(id)) {
        return false;
    }
    invalidate(id);
    return true;
}
auto StyleCache::opacity_changes() const -> slice<OpacityChange> { return state_->opacity_changes.as_slice(); }

auto StyleCache::underlying_opacity(NodeId id) const -> Scalar {
    if (auto effect = state_->opacity_effects.get(id);
        effect && state_->owner == (*effect)->owner && state_->owner->handle(id) == (*effect)->target)
        return (*effect)->base;
    return state_->styles[usize(id)].opacity;
}
auto StyleCache::styles() const -> slice<ComputedStyle> { return state_->styles.as_slice(); }
auto StyleCache::subtree_revision(NodeId id) const -> rstd::uint64_t {
    return usize(id) < state_->flags.len() ? state_->flags[usize(id)].subtree_revision : 0;
}
auto StyleCache::custom_property(NodeId id, ref<str> name) const -> Option<ref<str>> {
    return usize(id) < state_->flags.len() ? state_->variable(id, name) : None<ref<str>>();
}
auto StyleCache::update(const Document &document, slice<StyleSheet> sheets, Option<Scalar> viewport_width,
                        Option<Scalar> viewport_height) -> Result<usize, Error> {
    return Ok(state_->update(document, sheets, viewport_width, viewport_height, false));
}

auto compute_styles(const Document &document, slice<StyleSheet> sheets, Option<Scalar> viewport_width,
                    Option<Scalar> viewport_height) -> Result<Vec<ComputedStyle>, Error> {
    StyleCache::State state;
    state.update(document, sheets, viewport_width, viewport_height, true);
    return Ok(rstd::move(state.styles));
}

} // namespace veccss
