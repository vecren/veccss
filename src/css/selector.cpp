module veccss;
import :ascii;
import :model;
import :css;
import :css.tokenizer;
import :css.selector;
import rstd;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::css {
namespace {
auto attribute_condition(Tokenizer &cursor) -> Option<Condition> {
    cursor.skip_space();
    const bool any_namespace = cursor.take('*');
    if (!cursor.take('|') && any_namespace)
        return None();
    auto name = cursor.identifier();
    if (!name)
        return None();
    cursor.skip_space();
    if (cursor.take(']'))
        return Some(Condition { Match::Attribute, rstd::move(name).unwrap(), {}, any_namespace });
    auto match = Match::Exact;
    if (cursor.take('~'))
        match = Match::Includes;
    else if (cursor.take('|'))
        match = Match::Dash;
    else if (cursor.take('^'))
        match = Match::Prefix;
    else if (cursor.take('$'))
        match = Match::Suffix;
    else if (cursor.take('*'))
        match = Match::Substring;
    if (!cursor.take('='))
        return None();
    cursor.skip_space();
    auto value = cursor.peek() == '"' || cursor.peek() == '\'' ? cursor.quoted() : cursor.identifier();
    if (!value)
        return None();
    cursor.skip_space();
    if (!cursor.take(']'))
        return None();
    return Some(Condition { match, rstd::move(name).unwrap(), rstd::move(value).unwrap(), any_namespace });
}

auto parse_anb(Tokenizer &cursor, Predicate &predicate) -> bool {
    cursor.skip_space();
    if (ascii::lower(cursor.peek()) == 'o' || ascii::lower(cursor.peek()) == 'e') {
        const auto keyword = cursor.identifier();
        if (!keyword || !(same_keyword(keyword->as_str(), "odd"_str) || same_keyword(keyword->as_str(), "even"_str)))
            return false;
        predicate.a = 2;
        predicate.b = same_keyword(keyword->as_str(), "odd"_str) ? 1 : 0;
    } else {
        const bool minus = cursor.take('-');
        if (!minus)
            cursor.take('+');
        const bool coefficient = ascii::digit(cursor.peek());
        const auto value = coefficient ? cursor.integer_digits(minus) : minus ? -1
                                                                              : 1;
        if (ascii::lower(cursor.peek()) == 'n') {
            cursor.advance();
            predicate.a = value;
            predicate.b = 0;
            const auto gap = cursor.checkpoint();
            cursor.skip_space();
            const bool negative = cursor.take('-');
            if (negative || cursor.take('+')) {
                cursor.skip_space();
                if (!ascii::digit(cursor.peek()))
                    return false;
                predicate.b = cursor.integer_digits(negative);
            } else {
                cursor.rewind(gap);
            }
        } else if (coefficient) {
            predicate.b = value;
        } else {
            return false;
        }
    }
    const bool gap = cursor.skip_space();
    if (cursor.end())
        return true;
    if (!gap || predicate.of_type)
        return false;
    const auto keyword = cursor.identifier();
    if (!keyword || !same_keyword(keyword->as_str(), "of"_str))
        return false;
    cursor.skip_space();
    return !cursor.end();
}

auto combinator(Tokenizer &cursor) -> Option<Relation> {
    if (cursor.take('>'))
        return Some(Relation::Child);
    if (cursor.take('+'))
        return Some(Relation::Adjacent);
    if (cursor.take('~'))
        return Some(Relation::Subsequent);
    return None();
}

auto generated_pseudo(ref<str> word) -> Option<GeneratedPseudo> {
    if (same_keyword(word, "before"_str))
        return Some(GeneratedPseudo::Before);
    if (same_keyword(word, "after"_str))
        return Some(GeneratedPseudo::After);
    return None();
}

auto parse_selector(Tokenizer &cursor, unsigned depth = 0, bool inside_has = false, bool relative = false,
                    bool strict = false) -> Option<Selector> {
    if (depth > 16)
        return None();
    Selector selector;
    auto relation = Relation::Descendant;
    if (relative) {
        relation = combinator(cursor).unwrap_or(Relation::Descendant);
        cursor.skip_space();
    }
    for (;;) {
        Compound compound;
        compound.relation = relation;
        const bool any_namespace = cursor.peek() == '*' && cursor.peek(usize(1)) == '|';
        if (any_namespace) {
            cursor.advance();
            cursor.advance();
        }
        const bool no_namespace = !any_namespace && cursor.take('|');
        if (no_namespace)
            compound.conditions.push({ Match::NoNamespace });
        bool present = cursor.take('*');
        if (!present && cursor.starts_identifier()) {
            auto type = cursor.identifier();
            if (!type)
                return None();
            compound.conditions.push({ Match::Tag, rstd::move(type).unwrap() });
            ++selector.weight.tags;
            present = true;
        }
        if (!present && (any_namespace || no_namespace))
            return None();
        for (;;) {
            if (cursor.take('[')) {
                auto condition = attribute_condition(cursor);
                if (!condition)
                    return None();
                compound.conditions.push(rstd::move(condition).unwrap());
                ++selector.weight.classes;
            } else if (cursor.take(':')) {
                const bool pseudo = cursor.take(':');
                auto name = cursor.identifier();
                if (!name)
                    return None();
                const auto word = name->as_str();
                if (auto side = generated_pseudo(word))
                    selector.pseudo = *side == GeneratedPseudo::After ? PseudoElement::After : PseudoElement::Before;
                else if (pseudo && same_keyword(word, "-webkit-progress-bar"_str))
                    selector.pseudo = PseudoElement::ProgressBar;
                else if (pseudo && same_keyword(word, "-webkit-progress-value"_str))
                    selector.pseudo = PseudoElement::ProgressValue;
                if (selector.pseudo != PseudoElement::None) {
                    ++selector.weight.tags;
                    present = true;
                    break;
                }
                if (pseudo)
                    return None();
                if (same_keyword(word, "host"_str) && cursor.peek() != '(' && selector.compounds.is_empty() && !present) {
                    compound.host = true;
                    ++selector.weight.classes;
                    present = true;
                    break;
                }
                if (cursor.take('(')) {
                    Predicate predicate { Function::Nth };
                    if (same_keyword(word, "not"_str))
                        predicate.kind = Function::Not;
                    else if (same_keyword(word, "is"_str))
                        predicate.kind = Function::Is;
                    else if (same_keyword(word, "where"_str))
                        predicate.kind = Function::Where;
                    else if (same_keyword(word, "has"_str) && !inside_has)
                        predicate.kind = Function::Has;
                    else if ((same_keyword(word, "host"_str) || same_keyword(word, "host-context"_str)) &&
                             selector.compounds.is_empty() && !present) {
                        predicate.kind = same_keyword(word, "host"_str) ? Function::Host : Function::HostContext;
                        compound.host = true;
                        ++selector.weight.classes;
                    } else if (same_keyword(word, "nth-last-child"_str))
                        predicate.from_end = true;
                    else if (same_keyword(word, "nth-of-type"_str))
                        predicate.of_type = true;
                    else if (same_keyword(word, "nth-last-of-type"_str))
                        predicate.from_end = predicate.of_type = true;
                    else if (!same_keyword(word, "nth-child"_str))
                        return None();
                    Tokenizer arguments { cursor.read_components(")"_str) };
                    if (!cursor.take(')'))
                        return None();
                    const bool nth = predicate.kind == Function::Nth;
                    const bool has = predicate.kind == Function::Has;
                    const bool forgiving = !strict && (predicate.kind == Function::Is || predicate.kind == Function::Where);
                    if (nth) {
                        if (!parse_anb(arguments, predicate))
                            return None();
                        ++selector.weight.classes;
                    }
                    Specificity highest;
                    if (!(nth && arguments.end())) {
                        do {
                            Tokenizer branch { trim(arguments.read_components(","_str)) };
                            auto item = parse_selector(branch, depth + 1, inside_has || has, has, strict);
                            if (!item || !branch.end() || item->pseudo != PseudoElement::None) {
                                if (forgiving)
                                    continue;
                                return None();
                            }
                            if (compound.host && (!predicate.arguments.is_empty() || item->compounds.len() != usize(1)))
                                return None();
                            if (item->weight > highest && predicate.kind != Function::Where)
                                highest = item->weight;
                            predicate.arguments.push(rstd::move(item).unwrap());
                        } while (arguments.take(','));
                    }
                    selector.weight.ids += highest.ids;
                    selector.weight.classes += highest.classes;
                    selector.weight.tags += highest.tags;
                    compound.predicates.push(rstd::move(predicate));
                    present = true;
                    continue;
                }
                if (same_keyword(word, "first-child"_str))
                    compound.conditions.push({ Match::FirstChild });
                else if (same_keyword(word, "last-child"_str))
                    compound.conditions.push({ Match::LastChild });
                else if (same_keyword(word, "first-of-type"_str) || same_keyword(word, "last-of-type"_str) ||
                         same_keyword(word, "only-child"_str) || same_keyword(word, "only-of-type"_str)) {
                    Predicate predicate { Function::Nth };
                    predicate.from_end = same_keyword(word, "last-of-type"_str);
                    predicate.of_type = !same_keyword(word, "only-child"_str);
                    predicate.only = same_keyword(word, "only-child"_str) || same_keyword(word, "only-of-type"_str);
                    compound.predicates.push(rstd::move(predicate));
                } else if (same_keyword(word, "empty"_str))
                    compound.conditions.push({ Match::Empty });
                else if (same_keyword(word, "modal"_str))
                    compound.conditions.push({ Match::Modal });
                else if (same_keyword(word, "popover-open"_str))
                    compound.conditions.push({ Match::PopoverOpen });
                else if (same_keyword(word, "valid"_str))
                    compound.conditions.push({ Match::Valid });
                else if (same_keyword(word, "invalid"_str))
                    compound.conditions.push({ Match::Invalid });
                else if (same_keyword(word, "target"_str))
                    compound.conditions.push({ Match::Target });
                else if (same_keyword(word, "focus"_str))
                    compound.conditions.push({ Match::Focus });
                else if (same_keyword(word, "focus-visible"_str))
                    compound.conditions.push({ Match::FocusVisible });
                else if (same_keyword(word, "focus-within"_str))
                    compound.conditions.push({ Match::FocusWithin });
                else if (same_keyword(word, "hover"_str))
                    compound.conditions.push({ Match::Hover });
                else if (same_keyword(word, "active"_str))
                    compound.conditions.push({ Match::Active });
                else if (same_keyword(word, "checked"_str))
                    compound.conditions.push({ Match::Checked });
                else if (same_keyword(word, "indeterminate"_str))
                    compound.conditions.push({ Match::Indeterminate });
                else if (same_keyword(word, "disabled"_str))
                    compound.conditions.push({ Match::Disabled });
                else if (same_keyword(word, "enabled"_str))
                    compound.conditions.push({ Match::Enabled });
                else if (same_keyword(word, "root"_str))
                    compound.conditions.push({ Match::Root });
                else if (same_keyword(word, "scope"_str))
                    compound.conditions.push({ Match::Scope });
                else if (same_keyword(word, "visited"_str))
                    compound.conditions.push({ Match::Visited });
                else if (same_keyword(word, "link"_str) || same_keyword(word, "any-link"_str))
                    compound.conditions.push({ Match::Link });
                else
                    return None();
                ++selector.weight.classes;
            } else if (cursor.peek() == '#' || cursor.peek() == '.') {
                const auto match = cursor.peek() == '#' ? Match::Id : Match::Class;
                cursor.advance();
                auto name = cursor.identifier();
                if (!name)
                    return None();
                compound.conditions.push({ match, rstd::move(name).unwrap() });
                if (match == Match::Id)
                    ++selector.weight.ids;
                else
                    ++selector.weight.classes;
            } else {
                break;
            }
            present = true;
        }
        if (!present || selector.compounds.len() >= usize(64))
            return None();
        selector.compounds.push(rstd::move(compound));
        const auto separated = cursor.skip_space();
        if (cursor.end() || cursor.peek() == ',')
            return Some(rstd::move(selector));
        if (selector.pseudo != PseudoElement::None)
            return None();
        if (const auto next = combinator(cursor))
            relation = *next;
        else if (separated)
            relation = Relation::Descendant;
        else
            return None();
        cursor.skip_space();
    }
}

auto includes_word(ref<str> input, ref<str> target) -> bool {
    AttributeTokens cursor(input);
    while (auto word = cursor.next())
        if (*word == target)
            return true;
    return false;
}
} // namespace

auto edge_child(const Document &doc, NodeId parent, bool last) -> NodeId {
    const auto &children = doc.node(parent).children;
    for (usize i {}; i < children.len(); ++i) {
        const auto child = children[last ? children.len() - i - usize(1) : i];
        if (doc.node(child).kind == NodeKind::Element)
            return child;
    }
    return no_node;
}

// :focus crosses tree scopes at their hosts. :focus-within follows the flat tree up to the top layer.
auto focus_parent(const Document &doc, NodeId id, bool within) -> NodeId {
    if (within)
        return doc.interaction_parent(id);
    return doc.node(doc.tree_root(id)).host;
}

namespace {
auto previous_element(const Document &doc, NodeId id) -> NodeId {
    const auto parent = doc.node(id).parent;
    if (parent == no_node)
        return no_node;
    NodeId previous = no_node;
    for (const auto child : doc.node(parent).children) {
        if (child == id)
            return previous;
        if (doc.node(child).kind == NodeKind::Element)
            previous = child;
    }
    return no_node;
}
auto matches_attribute(Match match, ref<str> value, ref<str> wanted) -> bool {
    switch (match) {
    case Match::Attribute:
        return true;
    case Match::Exact:
        return value == wanted;
    case Match::Includes:
        return includes_word(value, wanted);
    case Match::Prefix:
        return !wanted->is_empty() && value->starts_with(wanted);
    case Match::Suffix:
        return !wanted->is_empty() && value->ends_with(wanted);
    case Match::Substring:
        return !wanted->is_empty() && value->contains(wanted);
    case Match::Dash:
        return value == wanted || (value->len() > wanted->len() && byte_at(value, wanted->len()) == '-' &&
                                   part(value, {}, wanted->len()) == wanted);
    default:
        return false;
    }
}

auto accept(const Condition &condition, const Document &doc, NodeId id, NodeId scope) -> bool {
    const auto &node = doc.node(id);
    const auto name = condition.name.as_str();
    const auto wanted = condition.value.as_str();
    switch (condition.match) {
    case Match::Tag:
        return doc.matches_name(id, name);
    case Match::Class:
        if (auto set = doc.unqualified_attribute(id, "class"_str))
            return includes_word(*set, name);
        return false;
    case Match::Id:
        if (auto value = doc.unqualified_attribute(id, "id"_str))
            return *value == name;
        return false;
    case Match::Attribute:
    case Match::Exact:
    case Match::Includes:
    case Match::Prefix:
    case Match::Suffix:
    case Match::Substring:
    case Match::Dash:
        for (const auto &attr : node.attributes)
            if ((condition.any_namespace || attr.namespace_uri()->is_empty()) &&
                doc.names_equal(id, attr.local_name(), name) && matches_attribute(condition.match, attr.value.as_str(), wanted))
                return true;
        return false;
    case Match::FirstChild:
        return node.parent == no_node || edge_child(doc, node.parent, false) == id;
    case Match::LastChild:
        return node.parent == no_node || edge_child(doc, node.parent, true) == id;
    case Match::Empty:
        for (auto child : node.children) {
            const auto &item = doc.node(child);
            if (item.kind == NodeKind::Element || (item.is_text() && !item.text.is_empty()))
                return false;
        }
        return true;
    case Match::Modal:
        return node.top_layer == TopLayerKind::Modal;
    case Match::PopoverOpen:
        return node.top_layer == TopLayerKind::Popover;
    case Match::Valid:
    case Match::Invalid:
        if (auto valid = doc.validity(id))
            return *valid == (condition.match == Match::Valid);
        return false;
    case Match::Hover:
    case Match::Active:
        for (auto item : condition.match == Match::Hover ? doc.hovered_elements() : doc.pressed_elements())
            if (item == id)
                return true;
        return false;
    case Match::Target:
        return id == doc.target_element();
    case Match::FocusVisible:
        if (!doc.focus_visible())
            return false;
        [[fallthrough]];
    case Match::Focus:
    case Match::FocusWithin: {
        const bool within = condition.match == Match::FocusWithin;
        if (!within && node.shadow_root == no_node)
            return id == doc.focused_element();
        for (auto at = doc.focused_element(); at != no_node; at = focus_parent(doc, at, within))
            if (at == id)
                return true;
        return false;
    }
    case Match::Indeterminate:
        return doc.matches_indeterminate(id);
    case Match::Checked:
        if (auto kind = doc.control_kind(id); kind == ControlKind::Checkbox || kind == ControlKind::Radio)
            return doc.control_checked(id);
        if (const auto parent = doc.option_select(id); parent != no_node)
            return doc.selected_option(parent) == id;
        return false;
    case Match::Disabled:
    case Match::Enabled:
        if (!node.is_html())
            return false;
        if (doc.control_kind(id) == ControlKind::None && node.name.as_str() != "option"_str &&
            node.name.as_str() != "optgroup"_str && node.name.as_str() != "fieldset"_str)
            return false;
        return doc.control_disabled(id) == (condition.match == Match::Disabled);
    case Match::Scope:
        if (scope != no_node)
            return id == scope || (node.parent == scope && doc.node(scope).kind == NodeKind::Document);
        [[fallthrough]];
    case Match::Root:
        return node.parent != no_node && doc.node(node.parent).kind == NodeKind::Document;
    case Match::NoNamespace:
        return node.namespace_uri()->is_empty();
    case Match::Visited:
        // Query APIs must not expose navigation history. The cascade computes unvisited styles.
        return false;
    case Match::Link:
        if (node.is_html() && (node.name.as_str() == "a"_str || node.name.as_str() == "area"_str))
            return doc.unqualified_attribute(id, "href"_str).is_some();
        if (node.ns == Namespace::Svg && node.name.as_str() == "a"_str)
            return doc.unqualified_attribute(id, "href"_str) || doc.attribute_ns(id, namespace_uri(Namespace::XLink), "href"_str);
        return !node.link.is_empty();
    }
    return false;
}

struct MatchingContext {
    const Document &doc;
    NodeId scope, shadow;
    RelativeMatches *relative {};
    unsigned remaining { 65536 };

    auto matches(const Selector &selector, NodeId id, NodeId anchor = no_node) -> bool {
        return matches_at(selector, selector.compounds.len() - usize(1), id, anchor) && remaining;
    }

    auto any(const Vec<Selector> &selectors, NodeId id) -> bool {
        for (const auto &selector : selectors)
            if (matches(selector, id))
                return true;
        return false;
    }

    auto nth(const Predicate &test, NodeId id) -> bool {
        const auto &node = doc.node(id);
        const auto included = [&](NodeId item) {
            const auto &sibling = doc.node(item);
            if (sibling.kind != NodeKind::Element)
                return false;
            if (test.of_type && !node.same_element_type(sibling))
                return false;
            return test.arguments.is_empty() || any(test.arguments, item);
        };
        if (!included(id))
            return false;
        long long position = 1;
        if (node.parent != no_node) {
            const auto &siblings = doc.node(node.parent).children;
            for (usize i {}; i < siblings.len() && remaining; ++i) {
                const auto sibling = siblings[test.from_end ? siblings.len() - usize(1) - i : i];
                if (sibling == id) {
                    if (!test.only)
                        break;
                } else if (included(sibling)) {
                    if (test.only)
                        return false;
                    ++position;
                }
            }
        }
        const auto delta = position - test.b;
        return test.a ? (delta % test.a == 0 && delta / test.a >= 0) : delta == 0;
    }

    auto anchored(NodeId id, NodeId anchor, Relation relation) const -> bool {
        if (relation == Relation::Child)
            return doc.node(id).parent == anchor;
        if (relation == Relation::Adjacent)
            return previous_element(doc, id) == anchor;
        if (relation == Relation::Subsequent) {
            const auto parent = doc.node(id).parent;
            if (parent == no_node || doc.node(anchor).parent != parent)
                return false;
            for (auto sibling : doc.node(parent).children) {
                if (sibling == id)
                    return false;
                if (sibling == anchor)
                    return true;
            }
            return false;
        }
        for (auto parent = doc.node(id).parent; parent != no_node; parent = doc.node(parent).parent)
            if (parent == anchor)
                return true;
        return false;
    }

    auto has(const Selector &selector, NodeId anchor) -> bool {
        if (!relative)
            return search(selector, anchor);
        // Consecutive descendants frequently test the same :has() on a common ancestor.
        if (auto cached = relative->cache.get(&selector);
            cached && (*cached)->anchor == anchor && (*cached)->shadow == shadow)
            return (*cached)->result;
        const bool result = search(selector, anchor);
#if LITO_FEAT_INCREMENTAL_STYLE
        // A failed :has() test also depends on future mutations at this anchor.
        if (relative->anchors)
            relative->anchors->observe(anchor, selector, shadow, result, !remaining);
#endif
        if (remaining)
            relative->cache.insert(&selector, RelativeMatch { anchor, shadow, result });
        return result;
    }

    auto search(const Selector &selector, NodeId anchor) -> bool {
        const auto relation = selector.compounds[usize()].relation;
        const bool sibling = relation == Relation::Adjacent || relation == Relation::Subsequent;
        const auto root = sibling ? doc.node(anchor).parent : anchor;
        if (root == no_node)
            return false;
        const bool direct = selector.compounds.len() == usize(1) && relation != Relation::Descendant;
        bool following = !sibling;
        for (auto child : doc.node(root).children) {
            if (!following) {
                following = child == anchor;
                continue;
            }
            if (!remaining)
                return false;
            if (doc.node(child).kind != NodeKind::Element)
                continue;
            if (direct) {
                if (matches(selector, child, anchor))
                    return true;
                if (relation == Relation::Adjacent)
                    return false;
            } else {
                auto walk = doc.subtree(child);
                while (auto candidate = walk.next()) {
                    if (!remaining)
                        return false;
                    if (matches(selector, *candidate, anchor))
                        return true;
                }
            }
        }
        return false;
    }

    auto evaluate(const Predicate &test, NodeId id) -> bool {
        switch (test.kind) {
        case Function::Host:
        case Function::Is:
        case Function::Where:
            return any(test.arguments, id);
        case Function::HostContext:
            for (auto current = id; current != no_node && remaining; current = doc.node(current).parent_or_host())
                if (any(test.arguments, current))
                    return true;
            return false;
        case Function::Not:
            return !any(test.arguments, id);
        case Function::Nth:
            return nth(test, id);
        case Function::Has:
            for (const auto &selector : test.arguments)
                if (has(selector, id))
                    return true;
            return false;
        }
    }

    auto matches_at(const Selector &selector, usize index, NodeId id, NodeId anchor) -> bool {
        const auto &compound = selector.compounds[index];
        if (compound.host) {
            if (shadow == no_node || (id != shadow && id != doc.node(shadow).host))
                return false;
            id = doc.node(shadow).host;
        }
        if (id == no_node || !remaining || doc.node(id).kind != NodeKind::Element)
            return false;
        --remaining;
        for (const auto &condition : compound.conditions)
            if (!accept(condition, doc, id, scope))
                return false;
        for (const auto &predicate : compound.predicates)
            if (!evaluate(predicate, id))
                return false;
        if (index == usize())
            return anchor == no_node || anchored(id, anchor, compound.relation);
        const auto preceding = index - usize(1);
        if (compound.relation == Relation::Adjacent)
            return matches_at(selector, preceding, previous_element(doc, id), anchor);
        auto parent = doc.node(id).parent;
        if (compound.relation == Relation::Subsequent) {
            if (parent == no_node)
                return false;
            for (auto sibling : doc.node(parent).children) {
                if (sibling == id || !remaining)
                    break;
                if (matches_at(selector, preceding, sibling, anchor))
                    return true;
            }
            return false;
        }
        if (compound.relation == Relation::Child)
            return matches_at(selector, preceding, parent, anchor);
        while (parent != no_node && remaining) {
            if (matches_at(selector, preceding, parent, anchor))
                return true;
            parent = doc.node(parent).parent;
        }
        return false;
    }
};

auto matches(const Selector &selector, const Document &doc, NodeId id, NodeId scope) -> bool {
    return selector.pseudo == PseudoElement::None && MatchingContext { doc, scope, no_node }.matches(selector, id);
}

} // namespace

auto parse_selector_list(ref<str> source) -> Vec<Selector> {
    Tokenizer cursor { source };
    Vec<Selector> selectors;
    do {
        cursor.skip_space();
        auto selector = parse_selector(cursor);
        if (!selector)
            return {};
        selectors.push(rstd::move(selector).unwrap());
        if (cursor.end())
            return selectors;
    } while (cursor.take(','));
    return {};
}

auto supports_selector(Tokenizer &cursor) -> bool {
    return parse_selector(cursor, 0, false, false, true).is_some() && cursor.end();
}

auto matches_subject(const Selector &selector, const Document &doc, NodeId id, NodeId shadow,
                     RelativeMatches &relative) -> bool {
    return MatchingContext { doc, no_node, shadow, &relative }.matches(selector, id);
}

#if LITO_FEAT_INCREMENTAL_STYLE
auto could_match_anchor(const Compound &anchor, const Document &document, NodeId id) -> bool {
    for (const auto &condition : anchor.conditions) {
        if ((condition.match == Match::Tag || condition.match == Match::Id || condition.match == Match::Class) &&
            !accept(condition, document, id, no_node))
            return false;
    }
    return true;
}

void RelativeAnchors::observe(NodeId id, const Selector &selector, NodeId shadow, bool result, bool exhausted) {
    auto entry = nodes.get_mut(id);
    if (!entry) {
        nodes.insert(NodeId(id), Dependency {});
        entry = nodes.get_mut(id);
    }
    auto &node = **entry;
    node.exhausted |= exhausted;
    for (auto &test : node.tests)
        if (test.selector == &selector && test.shadow == shadow) {
            test.result = result;
            return;
        }
    const auto relation = selector.compounds[usize()].relation;
    if (relation == Relation::Adjacent || relation == Relation::Subsequent)
        node.siblings = siblings = true;
    else
        node.descendants = true;
    node.tests.push({ &selector, shadow, result });
}

auto RelativeAnchors::changed(const Document &document, NodeId id, bool sibling, rstd::uint64_t revision) -> bool {
    auto entry = nodes.get_mut(id);
    if (!entry)
        return false;
    auto &node = **entry;
    if (node.checked == revision || !(sibling ? node.siblings : node.descendants))
        return false;
    node.checked = revision;
    for (const auto &test : node.tests) {
        MatchingContext matcher { document, no_node, test.shadow };
        if (node.exhausted || matcher.search(*test.selector, id) != test.result || !matcher.remaining)
            return true;
    }
    return false;
}

#endif

} // namespace veccss::css

namespace veccss {
using namespace css;

namespace {
auto parse_query_selectors(ref<str> selector) -> Vec<Selector> {
    const auto normalized = css::without_comments(selector);
    return parse_selector_list(normalized ? normalized->as_str() : selector);
}

auto query(const Document &document, NodeId scope, ref<str> selector, Vec<NodeId> *all) -> Result<Option<NodeId>, Error> {
    const auto selectors = parse_query_selectors(selector);
    if (selectors.is_empty())
        return Err(Error::InvalidInput);
    auto cursor = document.subtree(scope);
    while (auto id = cursor.next()) {
        if (*id != scope)
            for (const auto &candidate : selectors)
                if (matches(candidate, document, *id, scope)) {
                    if (!all)
                        return Ok(rstd::move(id));
                    all->push(NodeId(*id));
                    break;
                }
    }
    return Ok(None<NodeId>());
}
} // namespace

auto try_query_selector(const Document &document, NodeId scope, ref<str> selector) -> Result<Option<NodeId>, Error> {
    return query(document, scope, selector, nullptr);
}

auto try_query_selector_all(const Document &document, NodeId scope, ref<str> selector) -> Result<Vec<NodeId>, Error> {
    Vec<NodeId> result;
    if (auto matched = query(document, scope, selector, &result); !matched)
        return Err(matched.unwrap_err());
    return Ok(rstd::move(result));
}

auto try_matches_selector(const Document &document, NodeId id, ref<str> selector) -> Result<bool, Error> {
    const auto selectors = parse_query_selectors(selector);
    if (selectors.is_empty() || !document.contains(id))
        return Err(Error::InvalidInput);
    for (const auto &candidate : selectors)
        if (matches(candidate, document, id, id))
            return Ok(true);
    return Ok(false);
}

auto try_closest(const Document &document, NodeId id, ref<str> selector) -> Result<Option<NodeId>, Error> {
    const auto selectors = parse_query_selectors(selector);
    if (selectors.is_empty() || !document.contains(id))
        return Err(Error::InvalidInput);
    for (auto current = id; current != no_node; current = document.node(current).parent)
        for (const auto &candidate : selectors)
            if (matches(candidate, document, current, id))
                return Ok(Some(NodeId(current)));
    return Ok(None<NodeId>());
}

auto query_selector(const Document &document, NodeId scope, ref<str> selector) -> Option<NodeId> {
    return try_query_selector(document, scope, selector).unwrap_or(None<NodeId>());
}

auto query_selector_all(const Document &document, NodeId scope, ref<str> selector) -> Vec<NodeId> {
    return try_query_selector_all(document, scope, selector).unwrap_or(Vec<NodeId> {});
}

auto matches_selector(const Document &document, NodeId id, ref<str> selector) -> bool {
    return try_matches_selector(document, id, selector).unwrap_or(false);
}

auto parse_generated_pseudo(ref<str> source) -> Option<GeneratedPseudo> {
    Tokenizer cursor { source };
    if (!cursor.take(':'))
        return None();
    cursor.take(':');
    const auto name = cursor.identifier();
    if (!name || !cursor.end())
        return None();
    return generated_pseudo(name->as_str());
}

} // namespace veccss
