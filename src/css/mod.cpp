module veccss;
import :css;
import :css.tokenizer;
import :model;
import licolor;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
struct Length::Expression {
    enum class Operation { Sum,
                           Minimum,
                           Maximum };
    Operation operation;
    Vec<Length> operands;

    static auto combine(Operation op, Scalar left, Scalar right) -> Scalar {
        if (op == Operation::Minimum)
            return rstd::cmp::min(left, right);
        if (op == Operation::Maximum)
            return rstd::cmp::max(left, right);
        return left + right;
    }
    static auto make(Operation op, Vec<Length> operands) -> Length {
        if (operands.len() == usize(1))
            return operands.pop().unwrap();
        return Length(SharedExpression::make(Expression { op, rstd::move(operands) }));
    }
    static auto compute(Operation op, slice<Length> operands, Scalar em_size, Scalar root_em, Size viewport) -> Length;
};

Length::Length(SharedExpression expression)
    : value(1), unit(LengthUnit::Percent), calculated_(true), expression_(rstd::move(expression)) {}

void Length::copy_expression(const Length &other) {
    rstd::construct_at(&expression_, other.expression_.clone());
}

void Length::drop_expression() {
    expression_.~SharedExpression();
}

auto Length::same_expression(const Length &other) const -> bool {
    if (SharedExpression::ptr_eq(expression_, other.expression_))
        return true;
    const auto &a = *expression_, &b = *other.expression_;
    if (a.operation != b.operation || a.operands.len() != b.operands.len())
        return false;
    for (usize i {}; i < a.operands.len(); ++i)
        if (a.operands[i] != b.operands[i])
            return false;
    return true;
}

auto Length::evaluate(Scalar basis, Scalar font) const -> Scalar {
    const auto &terms = expression_->operands;
    Scalar result = terms[usize()].used(basis, font);
    for (usize i(1); i < terms.len(); ++i)
        result = Expression::combine(expression_->operation, result, terms[i].used(basis, font));
    return value * result;
}

auto Length::has_percentage() const -> bool {
    if (!calculated_)
        return unit == LengthUnit::Percent;
    for (const auto &term : expression_->operands)
        if (term.has_percentage())
            return true;
    return false;
}

auto Length::computed_value() const -> String {
    if (unit == LengthUnit::Px)
        return rstd::format("{}px", value);
    if (unit == LengthUnit::Auto)
        return String::make("auto"_str);
    if (unit == LengthUnit::MinContent)
        return String::make("min-content"_str);
    if (unit == LengthUnit::MaxContent)
        return String::make("max-content"_str);
    if (unit == LengthUnit::FitContent)
        return String::make("fit-content"_str);
    if (unit != LengthUnit::Percent || calculated_)
        return {};
    if (offset_ < 0)
        return rstd::format("calc({}% - {}px)", value, -offset_);
    if (offset_ > 0)
        return rstd::format("calc({}% + {}px)", value, offset_);
    return rstd::format("{}%", value);
}

namespace {
using Position = usize;

using css::Tokenizer;
using css::digit;
using css::lower;
using css::space;

auto byte_at(ref<str> value, Position i) -> unsigned char { return value->as_bytes()[i].to_primitive(); }
auto part(ref<str> value, Position first, Position last) -> ref<str> {
    return value[Range<usize> { first, last }];
}
auto trim(ref<str> value) -> ref<str> {
    Position first {}, last = value->len();
    while (first < last && space(byte_at(value, first)))
        ++first;
    while (last > first && space(byte_at(value, last - usize(1))))
        --last;
    return part(value, first, last);
}
auto same_keyword(ref<str> value, ref<str> word) -> bool {
    if (value->len() != word->len())
        return false;
    for (Position i {}; i < value->len(); ++i)
        if (lower(byte_at(value, i)) != byte_at(word, i))
            return false;
    return true;
}

enum class Match { Tag,
                   Class,
                   Id,
                   Attribute,
                   Exact,
                   Includes,
                   Dash,
                   Prefix,
                   Suffix,
                   Substring,
                   FirstChild,
                   LastChild,
                   Empty,
                   Modal,
                   PopoverOpen,
                   Focus,
                   FocusVisible,
                   FocusWithin,
                   Hover,
                   Active,
                   Checked,
                   Valid,
                   Invalid,
                   Disabled,
                   Enabled,
                   Root,
                   Scope,
                   NoNamespace,
                   Visited,
                   Link };
enum class Relation { Descendant,
                      Child,
                      Adjacent,
                      Subsequent };
struct Condition {
    Match match;
    String name, value;
    bool any_namespace {};
};
struct Selector;
enum class Function { Is,
                      Where,
                      Not,
                      Has,
                      Nth,
                      Host,
                      HostContext };
struct Predicate {
    Function kind;
    Vec<Selector> arguments;
    int a {}, b { 1 };
    bool from_end {}, of_type {}, only {};
};

struct Compound {
    Vec<Condition> conditions;
    Vec<Predicate> predicates;
    Relation relation { Relation::Descendant };
    bool host {};
};
struct Specificity {
    unsigned ids {}, classes {}, tags {};
    auto operator==(const Specificity &) const -> bool = default;
    auto operator>(const Specificity &other) const -> bool {
        if (ids != other.ids)
            return ids > other.ids;
        if (classes != other.classes)
            return classes > other.classes;
        return tags > other.tags;
    }
};
enum class PseudoElement { Before,
                           After,
                           ProgressBar,
                           ProgressValue,
                           None };
struct Selector {
    Vec<Compound> compounds;
    Specificity weight;
    PseudoElement pseudo { PseudoElement::None };
};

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

auto integer_digits(Tokenizer &cursor, bool negative) -> int {
    const auto limit = negative ? 2147483648LL : 2147483647LL;
    long long value {};
    while (digit(cursor.peek())) {
        value = rstd::cmp::min(limit, value * 10 + cursor.peek() - '0');
        cursor.advance();
    }
    return int(negative ? -value : value);
}

auto integer(ref<str> text) -> Option<int> {
    Tokenizer cursor { text };
    const bool negative = cursor.take('-');
    if (!negative)
        cursor.take('+');
    if (!digit(cursor.peek()))
        return None();
    const auto value = integer_digits(cursor, negative);
    return cursor.end() ? Some(int(value)) : None<int>();
}

auto parse_anb(Tokenizer &cursor, Predicate &predicate) -> bool {
    cursor.skip_space();
    if (lower(cursor.peek()) == 'o' || lower(cursor.peek()) == 'e') {
        const auto keyword = cursor.identifier();
        if (!keyword || !(same_keyword(keyword->as_str(), "odd"_str) || same_keyword(keyword->as_str(), "even"_str)))
            return false;
        predicate.a = 2;
        predicate.b = same_keyword(keyword->as_str(), "odd"_str) ? 1 : 0;
    } else {
        const bool minus = cursor.take('-');
        if (!minus)
            cursor.take('+');
        const bool coefficient = digit(cursor.peek());
        const auto value = coefficient ? integer_digits(cursor, minus) : minus ? -1
                                                                               : 1;
        if (lower(cursor.peek()) == 'n') {
            cursor.advance();
            predicate.a = value;
            predicate.b = 0;
            const auto gap = cursor.checkpoint();
            cursor.skip_space();
            const bool negative = cursor.take('-');
            if (negative || cursor.take('+')) {
                cursor.skip_space();
                if (!digit(cursor.peek()))
                    return false;
                predicate.b = integer_digits(cursor, negative);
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

auto any_word(ref<str> input, auto accept) -> bool {
    AttributeTokens cursor(input);
    while (auto word = cursor.next())
        if (accept(*word))
            return true;
    return false;
}
auto includes_word(ref<str> input, ref<str> target) -> bool {
    return any_word(input, [&](ref<str> word) {
        return word == target;
    });
}
auto edge_child(const Document &doc, NodeId parent, bool last) -> NodeId {
    const auto &children = doc.node(parent).children;
    for (usize i {}; i < children.len(); ++i) {
        const auto child = children[last ? children.len() - i - usize(1) : i];
        if (doc.node(child).kind == NodeKind::Element)
            return child;
    }
    return no_node;
}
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

// :focus crosses tree scopes at their hosts. :focus-within follows the flat tree up to the top layer.
auto focus_parent(const Document &doc, NodeId id, bool within) -> NodeId {
    if (within)
        return doc.interaction_parent(id);
    return doc.node(doc.tree_root(id)).host;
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

struct RelativeMatch {
    NodeId anchor, shadow;
    bool result;
};
struct RelativeAnchors {
    struct Test {
        const Selector *selector;
        NodeId shadow;
        bool result;
    };
    struct Dependency {
        Vec<Test> tests;
        rstd::uint64_t checked {};
        bool descendants {}, siblings {}, exhausted {};
    };
    rstd::collections::HashMap<NodeId, Dependency> nodes;
    bool siblings {};

    void observe(NodeId id, const Selector &selector, NodeId shadow, bool result, bool exhausted) {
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
};
struct RelativeMatches {
    RelativeAnchors &anchors;
    rstd::collections::HashMap<const Selector *, RelativeMatch> cache;
};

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
        // A failed :has() test also depends on future mutations at this anchor.
        relative->anchors.observe(anchor, selector, shadow, result, !remaining);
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

auto matches_subject(const Selector &selector, const Document &doc, NodeId id, NodeId shadow,
                     RelativeMatches &relative) -> bool {
    return MatchingContext { doc, no_node, shadow, &relative }.matches(selector, id);
}
auto matches(const Selector &selector, const Document &doc, NodeId id, NodeId scope) -> bool {
    return selector.pseudo == PseudoElement::None && MatchingContext { doc, scope, no_node }.matches(selector, id);
}

enum class Property {
    Display,
    Content,
    Clear,
    BoxSizing,
    BorderCollapse,
    TableLayout,
    BorderSpacing,
    Position,
    PointerEvents,
    Visibility,
    Float,
    MinWidth,
    MinHeight,
    Top,
    Right,
    Bottom,
    Left,
    Order,
    ZIndex,
    OverflowX,
    OverflowY,
    TextOverflow,
    Transform,
    TransformOrigin,
    Opacity,
    TransitionProperty,
    TransitionDuration,
    TransitionDelay,
    TransitionTimingFunction,
    FlexDirection,
    FlexWrap,
    FlexGrow,
    FlexShrink,
    FlexBasis,
    GridRow,
    GridRowEnd,
    GridColumn,
    GridColumnEnd,
    GridAutoRows,
    GridTemplateRows,
    GridTemplateColumns,
    JustifyContent,
    AlignItems,
    AlignContent,
    AlignSelf,
    RowGap,
    ColumnGap,
    Color,
    Fill,
    Stroke,
    PathData,
    Background,
    BorderTopColor,
    BorderRightColor,
    BorderBottomColor,
    BorderLeftColor,
    BorderRadius,
    BoxShadow,
    TextShadow,
    BackdropFilter,
    Width,
    Height,
    MaxWidth,
    MaxHeight,
    AspectRatio,
    ObjectFit,
    ObjectPosition,
    ImageRendering,
    Contain,
    OutlineStyle,
    BackgroundOrigin,
    BackgroundClip,
    BackgroundImage,
    BackgroundRepeat,
    BackgroundPosition,
    BackgroundSize,
    MaskOrigin,
    MaskClip,
    MaskImage,
    MaskRepeat,
    MaskPosition,
    MaskSize,
    Indent,
    ScrollMarginTop,
    ScrollMarginRight,
    ScrollMarginBottom,
    ScrollMarginLeft,
    ScrollPaddingTop,
    ScrollPaddingRight,
    ScrollPaddingBottom,
    ScrollPaddingLeft,
    MarginTop,
    MarginRight,
    MarginBottom,
    MarginLeft,
    PaddingTop,
    PaddingRight,
    PaddingBottom,
    PaddingLeft,
    BorderTop,
    BorderRight,
    BorderBottom,
    BorderLeft,
    BorderTopStyle,
    BorderRightStyle,
    BorderBottomStyle,
    BorderLeftStyle,
    Family,
    FeatureSettings,
    Size,
    Weight,
    Italic,
    LineHeight,
    LetterSpacing,
    WhiteSpace,
    OverflowWrap,
    Align,
    Direction,
    WritingMode,
    VerticalAlign,
    Decoration,
    ListStyle,
    InlineSize,
    BlockSize,
    MinInlineSize,
    MinBlockSize,
    MaxInlineSize,
    MaxBlockSize,
    MarginInlineStart,
    MarginInlineEnd,
    MarginBlockStart,
    MarginBlockEnd,
    PaddingInlineStart,
    PaddingInlineEnd,
    PaddingBlockStart,
    PaddingBlockEnd,
    BorderInlineStartWidth,
    BorderInlineEndWidth,
    BorderBlockStartWidth,
    BorderBlockEndWidth,
    BorderInlineStartStyle,
    BorderInlineEndStyle,
    BorderBlockStartStyle,
    BorderBlockEndStyle,
    BorderInlineStartColor,
    BorderInlineEndColor,
    BorderBlockStartColor,
    BorderBlockEndColor,
    Count,
    Custom,
};
using P = Property;
constexpr unsigned property_count = static_cast<unsigned>(P::Count);
auto physical_property(Property property, WritingMode mode, Direction direction) -> Property {
    if (property < P::InlineSize || property >= P::Count)
        return property;
    const bool vertical = mode != WritingMode::HorizontalTb;
    if (property < P::MarginInlineStart) {
        constexpr Property dimensions[] { P::Width, P::Height, P::MinWidth, P::MinHeight, P::MaxWidth, P::MaxHeight };
        return dimensions[(unsigned(property) - unsigned(P::InlineSize)) ^ unsigned(vertical)];
    }
    constexpr Property edges[] { P::MarginTop, P::PaddingTop, P::BorderTop, P::BorderTopStyle, P::BorderTopColor };
    const auto offset = unsigned(property) - unsigned(P::MarginInlineStart);
    const bool block = (offset & 2) != 0, end = (offset & 1) != 0;
    const bool reverse = block ? mode == WritingMode::VerticalRl : direction == Direction::Rtl;
    const auto side = block == vertical ? (end != reverse ? 1u : 3u) : (end != reverse ? 2u : 0u);
    return Property(unsigned(edges[offset / 4]) + side);
}
struct LayerProperties {
    Property image, origin, clip, repeat, position, size;
};
constexpr LayerProperties background_properties { P::BackgroundImage, P::BackgroundOrigin, P::BackgroundClip, P::BackgroundRepeat, P::BackgroundPosition, P::BackgroundSize };
constexpr LayerProperties mask_properties { P::MaskImage, P::MaskOrigin, P::MaskClip, P::MaskRepeat, P::MaskPosition, P::MaskSize };

template <class T>
struct Keyword {
    ref<str> name;
    T value;
};
template <class T, decltype(sizeof(0)) N>
auto lookup(ref<str> text, const Keyword<T> (&table)[N]) -> Option<T> {
    for (const auto &entry : table)
        if (same_keyword(text, entry.name))
            return Some(T(entry.value));
    return None();
}

constexpr Keyword<Property> properties[] {
    { "display"_str, P::Display },
    { "content"_str, P::Content },
    { "clear"_str, P::Clear },
    { "box-sizing"_str, P::BoxSizing },
    { "border-collapse"_str, P::BorderCollapse },
    { "table-layout"_str, P::TableLayout },
    { "border-spacing"_str, P::BorderSpacing },
    { "position"_str, P::Position },
    { "pointer-events"_str, P::PointerEvents },
    { "visibility"_str, P::Visibility },
    { "float"_str, P::Float },
    { "min-width"_str, P::MinWidth },
    { "min-height"_str, P::MinHeight },
    { "top"_str, P::Top },
    { "right"_str, P::Right },
    { "bottom"_str, P::Bottom },
    { "left"_str, P::Left },
    { "order"_str, P::Order },
    { "z-index"_str, P::ZIndex },
    { "overflow-x"_str, P::OverflowX },
    { "overflow-y"_str, P::OverflowY },
    { "text-overflow"_str, P::TextOverflow },
    { "transform"_str, P::Transform },
    { "transform-origin"_str, P::TransformOrigin },
    { "opacity"_str, P::Opacity },
    { "transition-property"_str, P::TransitionProperty },
    { "transition-duration"_str, P::TransitionDuration },
    { "transition-delay"_str, P::TransitionDelay },
    { "transition-timing-function"_str, P::TransitionTimingFunction },
    { "flex-direction"_str, P::FlexDirection },
    { "flex-wrap"_str, P::FlexWrap },
    { "flex-grow"_str, P::FlexGrow },
    { "flex-shrink"_str, P::FlexShrink },
    { "flex-basis"_str, P::FlexBasis },
    { "grid-row-start"_str, P::GridRow },
    { "grid-row-end"_str, P::GridRowEnd },
    { "grid-column-start"_str, P::GridColumn },
    { "grid-column-end"_str, P::GridColumnEnd },
    { "grid-auto-rows"_str, P::GridAutoRows },
    { "grid-template-rows"_str, P::GridTemplateRows },
    { "grid-template-columns"_str, P::GridTemplateColumns },
    { "justify-content"_str, P::JustifyContent },
    { "align-items"_str, P::AlignItems },
    { "align-content"_str, P::AlignContent },
    { "align-self"_str, P::AlignSelf },
    { "row-gap"_str, P::RowGap },
    { "column-gap"_str, P::ColumnGap },
    { "grid-row-gap"_str, P::RowGap },
    { "grid-column-gap"_str, P::ColumnGap },
    { "color"_str, P::Color },
    { "fill"_str, P::Fill },
    { "stroke"_str, P::Stroke },
    { "d"_str, P::PathData },
    { "background-color"_str, P::Background },
    { "border-top-color"_str, P::BorderTopColor },
    { "border-right-color"_str, P::BorderRightColor },
    { "border-bottom-color"_str, P::BorderBottomColor },
    { "border-left-color"_str, P::BorderLeftColor },
    { "border-radius"_str, P::BorderRadius },
    { "backdrop-filter"_str, P::BackdropFilter },
    { "box-shadow"_str, P::BoxShadow },
    { "text-shadow"_str, P::TextShadow },
    { "width"_str, P::Width },
    { "height"_str, P::Height },
    { "max-width"_str, P::MaxWidth },
    { "max-height"_str, P::MaxHeight },
    { "aspect-ratio"_str, P::AspectRatio },
    { "object-fit"_str, P::ObjectFit },
    { "object-position"_str, P::ObjectPosition },
    { "image-rendering"_str, P::ImageRendering },
    { "contain"_str, P::Contain },
    { "outline-style"_str, P::OutlineStyle },
    { "background-origin"_str, P::BackgroundOrigin },
    { "background-clip"_str, P::BackgroundClip },
    { "background-image"_str, P::BackgroundImage },
    { "background-repeat"_str, P::BackgroundRepeat },
    { "background-position"_str, P::BackgroundPosition },
    { "background-size"_str, P::BackgroundSize },
    { "mask-origin"_str, P::MaskOrigin },
    { "mask-clip"_str, P::MaskClip },
    { "mask-image"_str, P::MaskImage },
    { "mask-repeat"_str, P::MaskRepeat },
    { "mask-position"_str, P::MaskPosition },
    { "mask-size"_str, P::MaskSize },
    { "-webkit-mask-origin"_str, P::MaskOrigin },
    { "-webkit-mask-clip"_str, P::MaskClip },
    { "-webkit-mask-image"_str, P::MaskImage },
    { "-webkit-mask-repeat"_str, P::MaskRepeat },
    { "-webkit-mask-position"_str, P::MaskPosition },
    { "-webkit-mask-size"_str, P::MaskSize },
    { "text-indent"_str, P::Indent },
    { "scroll-margin-top"_str, P::ScrollMarginTop },
    { "scroll-margin-right"_str, P::ScrollMarginRight },
    { "scroll-margin-bottom"_str, P::ScrollMarginBottom },
    { "scroll-margin-left"_str, P::ScrollMarginLeft },
    { "scroll-padding-top"_str, P::ScrollPaddingTop },
    { "scroll-padding-right"_str, P::ScrollPaddingRight },
    { "scroll-padding-bottom"_str, P::ScrollPaddingBottom },
    { "scroll-padding-left"_str, P::ScrollPaddingLeft },
    { "margin-top"_str, P::MarginTop },
    { "margin-right"_str, P::MarginRight },
    { "margin-bottom"_str, P::MarginBottom },
    { "margin-left"_str, P::MarginLeft },
    { "padding-top"_str, P::PaddingTop },
    { "padding-right"_str, P::PaddingRight },
    { "padding-bottom"_str, P::PaddingBottom },
    { "padding-left"_str, P::PaddingLeft },
    { "border-top-width"_str, P::BorderTop },
    { "border-right-width"_str, P::BorderRight },
    { "border-bottom-width"_str, P::BorderBottom },
    { "border-left-width"_str, P::BorderLeft },
    { "border-top-style"_str, P::BorderTopStyle },
    { "border-right-style"_str, P::BorderRightStyle },
    { "border-bottom-style"_str, P::BorderBottomStyle },
    { "border-left-style"_str, P::BorderLeftStyle },
    { "inline-size"_str, P::InlineSize },
    { "block-size"_str, P::BlockSize },
    { "min-inline-size"_str, P::MinInlineSize },
    { "min-block-size"_str, P::MinBlockSize },
    { "max-inline-size"_str, P::MaxInlineSize },
    { "max-block-size"_str, P::MaxBlockSize },
    { "margin-inline-start"_str, P::MarginInlineStart },
    { "margin-inline-end"_str, P::MarginInlineEnd },
    { "margin-block-start"_str, P::MarginBlockStart },
    { "margin-block-end"_str, P::MarginBlockEnd },
    { "padding-inline-start"_str, P::PaddingInlineStart },
    { "padding-inline-end"_str, P::PaddingInlineEnd },
    { "padding-block-start"_str, P::PaddingBlockStart },
    { "padding-block-end"_str, P::PaddingBlockEnd },
    { "border-inline-start-width"_str, P::BorderInlineStartWidth },
    { "border-inline-end-width"_str, P::BorderInlineEndWidth },
    { "border-block-start-width"_str, P::BorderBlockStartWidth },
    { "border-block-end-width"_str, P::BorderBlockEndWidth },
    { "border-inline-start-style"_str, P::BorderInlineStartStyle },
    { "border-inline-end-style"_str, P::BorderInlineEndStyle },
    { "border-block-start-style"_str, P::BorderBlockStartStyle },
    { "border-block-end-style"_str, P::BorderBlockEndStyle },
    { "border-inline-start-color"_str, P::BorderInlineStartColor },
    { "border-inline-end-color"_str, P::BorderInlineEndColor },
    { "border-block-start-color"_str, P::BorderBlockStartColor },
    { "border-block-end-color"_str, P::BorderBlockEndColor },
    { "font-family"_str, P::Family },
    { "font-feature-settings"_str, P::FeatureSettings },
    { "font-size"_str, P::Size },
    { "font-weight"_str, P::Weight },
    { "font-style"_str, P::Italic },
    { "line-height"_str, P::LineHeight },
    { "letter-spacing"_str, P::LetterSpacing },
    { "white-space"_str, P::WhiteSpace },
    { "overflow-wrap"_str, P::OverflowWrap },
    { "word-wrap"_str, P::OverflowWrap },
    { "text-align"_str, P::Align },
    { "direction"_str, P::Direction },
    { "writing-mode"_str, P::WritingMode },
    { "vertical-align"_str, P::VerticalAlign },
    { "text-decoration"_str, P::Decoration },
    { "list-style-type"_str, P::ListStyle },
};
constexpr Keyword<Display> displays[] {
    { "none"_str, Display::None },
    { "contents"_str, Display::Contents },
    { "inline"_str, Display::Inline },
    { "inline-block"_str, Display::InlineBlock },
    { "block"_str, Display::Block },
    { "flex"_str, Display::Flex },
    { "inline-flex"_str, Display::InlineFlex },
    { "grid"_str, Display::Grid },
    { "inline-grid"_str, Display::InlineGrid },
    { "list-item"_str, Display::ListItem },
    { "table"_str, Display::Table },
    { "inline-table"_str, Display::InlineTable },
    { "table-row"_str, Display::TableRow },
    { "table-column-group"_str, Display::TableColumnGroup },
    { "table-column"_str, Display::TableColumn },
    { "table-cell"_str, Display::TableCell },
    { "table-row-group"_str, Display::TableRowGroup },
    { "table-header-group"_str, Display::TableHeaderGroup },
    { "table-footer-group"_str, Display::TableFooterGroup },
    { "table-caption"_str, Display::TableCaption },
};
constexpr Keyword<bool> border_collapse[] {
    { "separate"_str, false },
    { "collapse"_str, true },
};
constexpr Keyword<bool> table_layout[] {
    { "auto"_str, false },
    { "fixed"_str, true },
};
constexpr Keyword<bool> box_sizing[] {
    { "border-box"_str, true },
    { "content-box"_str, false },
};
constexpr Keyword<BoxPosition> positions[] {
    { "static"_str, BoxPosition::Static },
    { "relative"_str, BoxPosition::Relative },
    { "sticky"_str, BoxPosition::Sticky },
    { "absolute"_str, BoxPosition::Absolute },
    { "fixed"_str, BoxPosition::Fixed },
};
constexpr Keyword<FloatSide> float_sides[] {
    { "none"_str, FloatSide::None },
    { "left"_str, FloatSide::Left },
    { "right"_str, FloatSide::Right },
};
constexpr Keyword<ClearSide> clear_sides[] {
    { "none"_str, ClearSide::None },
    { "left"_str, ClearSide::Left },
    { "right"_str, ClearSide::Right },
    { "both"_str, ClearSide::Both },
    { "inline-start"_str, ClearSide::InlineStart },
    { "inline-end"_str, ClearSide::InlineEnd },
};
constexpr Keyword<Visibility> visibilities[] {
    { "visible"_str, Visibility::Visible },
    { "hidden"_str, Visibility::Hidden },
    { "collapse"_str, Visibility::Collapse },
};
constexpr Keyword<Overflow> overflows[] {
    { "visible"_str, Overflow::Visible },
    { "hidden"_str, Overflow::Hidden },
    { "clip"_str, Overflow::Clip },
    { "scroll"_str, Overflow::Scroll },
    { "auto"_str, Overflow::Auto },
};
constexpr Keyword<TextOverflow> text_overflows[] {
    { "clip"_str, TextOverflow::Clip },
    { "ellipsis"_str, TextOverflow::Ellipsis },
};
constexpr Keyword<TransitionProperty> transition_properties[] {
    { "all"_str, TransitionProperty::All },
    { "none"_str, TransitionProperty::None },
    { "opacity"_str, TransitionProperty::Opacity },
    { "transform"_str, TransitionProperty::Transform },
};
constexpr Keyword<TimingFunction> timing_functions[] {
    { "ease"_str, TimingFunction::Ease },
    { "linear"_str, TimingFunction::Linear },
    { "ease-in"_str, TimingFunction::EaseIn },
    { "ease-out"_str, TimingFunction::EaseOut },
    { "ease-in-out"_str, TimingFunction::EaseInOut },
    { "step-start"_str, TimingFunction::StepStart },
    { "step-end"_str, TimingFunction::StepEnd },
};
constexpr Keyword<FlexDirection> flex_directions[] {
    { "row"_str, FlexDirection::Row },
    { "column"_str, FlexDirection::Column },
    { "row-reverse"_str, FlexDirection::RowReverse },
    { "column-reverse"_str, FlexDirection::ColumnReverse },
};
enum class Wrap { None,
                  Forward,
                  Reverse };
constexpr Keyword<Wrap> flex_wrap[] {
    { "nowrap"_str, Wrap::None },
    { "wrap"_str, Wrap::Forward },
    { "wrap-reverse"_str, Wrap::Reverse },
};
constexpr Keyword<FlexAlign> align_items[] {
    { "start"_str, FlexAlign::Start },
    { "flex-start"_str, FlexAlign::Start },
    { "end"_str, FlexAlign::End },
    { "flex-end"_str, FlexAlign::End },
    { "center"_str, FlexAlign::Center },
    { "stretch"_str, FlexAlign::Stretch },
    { "normal"_str, FlexAlign::Stretch },
};
constexpr Keyword<FlexAlign> justify_contents[] {
    { "start"_str, FlexAlign::Start },
    { "flex-start"_str, FlexAlign::Start },
    { "end"_str, FlexAlign::End },
    { "flex-end"_str, FlexAlign::End },
    { "normal"_str, FlexAlign::Stretch },
    { "stretch"_str, FlexAlign::Stretch },
    { "center"_str, FlexAlign::Center },
    { "space-between"_str, FlexAlign::SpaceBetween },
    { "space-around"_str, FlexAlign::SpaceAround },
    { "space-evenly"_str, FlexAlign::SpaceEvenly },
};
constexpr Keyword<OverflowWrap> overflow_wrap_modes[] {
    { "normal"_str, OverflowWrap::Normal },
    { "break-word"_str, OverflowWrap::BreakWord },
    { "anywhere"_str, OverflowWrap::Anywhere },
};
constexpr Keyword<WhiteSpace> whitespace_modes[] {
    { "normal"_str, WhiteSpace::Normal },
    { "pre"_str, WhiteSpace::Pre },
    { "nowrap"_str, WhiteSpace::NoWrap },
    { "pre-wrap"_str, WhiteSpace::PreWrap },
};
constexpr Keyword<ObjectFit> object_fits[] {
    { "fill"_str, ObjectFit::Fill },
    { "contain"_str, ObjectFit::Contain },
    { "cover"_str, ObjectFit::Cover },
    { "none"_str, ObjectFit::None },
    { "scale-down"_str, ObjectFit::ScaleDown },
};
constexpr Keyword<ImageRendering> image_renderings[] {
    { "auto"_str, ImageRendering::Auto },
    { "crisp-edges"_str, ImageRendering::CrispEdges },
    { "pixelated"_str, ImageRendering::Pixelated },
};
constexpr Keyword<BackgroundOrigin> background_boxes[] {
    { "border-box"_str, BackgroundOrigin::BorderBox },
    { "padding-box"_str, BackgroundOrigin::PaddingBox },
    { "content-box"_str, BackgroundOrigin::ContentBox },
};
constexpr Keyword<BackgroundRepeat> repeat_keywords[] {
    { "repeat"_str, BackgroundRepeat::Repeat },
    { "repeat-x"_str, BackgroundRepeat::RepeatX },
    { "repeat-y"_str, BackgroundRepeat::RepeatY },
    { "no-repeat"_str, BackgroundRepeat::NoRepeat },
};
constexpr Keyword<TextAlign> alignments[] {
    { "start"_str, TextAlign::Start },
    { "end"_str, TextAlign::End },
    { "left"_str, TextAlign::Left },
    { "right"_str, TextAlign::Right },
    { "center"_str, TextAlign::Center },
    { "justify"_str, TextAlign::Justify },
};
constexpr Keyword<WritingMode> writing_modes[] {
    { "horizontal-tb"_str, WritingMode::HorizontalTb },
    { "vertical-rl"_str, WritingMode::VerticalRl },
    { "vertical-lr"_str, WritingMode::VerticalLr },
};
constexpr Keyword<Direction> directions[] {
    { "auto"_str, Direction::Auto },
    { "ltr"_str, Direction::Ltr },
    { "rtl"_str, Direction::Rtl },
};
constexpr Keyword<VerticalAlign> verticals[] {
    { "baseline"_str, VerticalAlign::Baseline },
    { "middle"_str, VerticalAlign::Middle },
    { "top"_str, VerticalAlign::Top },
    { "bottom"_str, VerticalAlign::Bottom },
    { "sub"_str, VerticalAlign::Sub },
    { "super"_str, VerticalAlign::Super },
};
constexpr Keyword<ListStyle> marker_styles[] {
    { "none"_str, ListStyle::None },
    { "disc"_str, ListStyle::Disc },
    { "circle"_str, ListStyle::Circle },
    { "square"_str, ListStyle::Square },
    { "decimal"_str, ListStyle::Decimal },
    { "lower-alpha"_str, ListStyle::LowerAlpha },
    { "upper-alpha"_str, ListStyle::UpperAlpha },
    { "lower-latin"_str, ListStyle::LowerAlpha },
    { "upper-latin"_str, ListStyle::UpperAlpha },
    { "lower-roman"_str, ListStyle::LowerRoman },
    { "upper-roman"_str, ListStyle::UpperRoman },
};
constexpr Keyword<bool> italic_values[] {
    { "normal"_str, false },
    { "italic"_str, true },
    { "oblique"_str, true },
};
constexpr Keyword<BorderStyle> border_styles[] {
    { "none"_str, BorderStyle::None },
    { "hidden"_str, BorderStyle::Hidden },
    { "inset"_str, BorderStyle::Inset },
    { "outset"_str, BorderStyle::Outset },
    { "solid"_str, BorderStyle::Solid },
    { "dashed"_str, BorderStyle::Dashed },
    { "dotted"_str, BorderStyle::Dotted },
};
constexpr Keyword<Scalar> font_sizes[] {
    { "xx-small"_str, 9 },
    { "x-small"_str, 10 },
    { "small"_str, 13 },
    { "medium"_str, 16 },
    { "large"_str, 18 },
    { "x-large"_str, 24 },
    { "xx-large"_str, 32 },
};
constexpr Keyword<Scalar> border_widths[] { { "thin"_str, 1 }, { "medium"_str, 3 }, { "thick"_str, 5 } };
constexpr Keyword<Scalar> physical_units[] {
    { "px"_str, 1 },
    { "in"_str, 96 },
    { "cm"_str, 96.0 / 2.54 },
    { "mm"_str, 96.0 / 25.4 },
    { "pt"_str, 96.0 / 72 },
    { "pc"_str, 16 },
};

auto inherited(Property property) -> bool {
    return property == P::Color || property == P::Fill || property == P::Stroke || property == P::TextShadow ||
           property == P::ImageRendering || property == P::PointerEvents ||
           property == P::Visibility || property == P::BorderCollapse || property == P::BorderSpacing ||
           (property >= P::Family && property != P::VerticalAlign && property != P::Decoration);
}

enum class Resolution { Specified,
                        Inherit,
                        Initial,
                        Unset };
auto resolution(ref<str> value) -> Resolution {
    if (same_keyword(value, "inherit"_str))
        return Resolution::Inherit;
    if (same_keyword(value, "initial"_str))
        return Resolution::Initial;
    if (same_keyword(value, "unset"_str))
        return Resolution::Unset;
    return Resolution::Specified;
}

struct Decimal {
    Scalar number {};
    Position length {};
};
auto valid_number(Scalar number) -> bool {
    return __builtin_isfinite(number) && __builtin_fabs(number) <= 16'777'216;
}
auto numeric(ref<str> value) -> Option<Decimal> {
    Tokenizer cursor { value };
    cursor.take('+') || cursor.take('-');
    const auto start = cursor.position();
    while (digit(cursor.peek()))
        cursor.advance();
    const bool integral = cursor.position() != start;
    if (cursor.take('.')) {
        const auto fraction = cursor.position();
        while (digit(cursor.peek()))
            cursor.advance();
        if (!integral && cursor.position() == fraction)
            return None();
    } else if (!integral) {
        return None();
    }
    const auto exponent = cursor.checkpoint();
    if (lower(cursor.peek()) == 'e') {
        cursor.advance();
        cursor.take('+') || cursor.take('-');
        const auto first = cursor.position();
        while (digit(cursor.peek()))
            cursor.advance();
        if (cursor.position() == first)
            cursor.rewind(exponent);
    }
    // from_str accepts a leading sign; disallow partial conversions here.
    auto scalar = rstd::from_str<f64>(cursor.view({}, cursor.position()));
    if (scalar.is_err())
        return None();
    const auto length = scalar.unwrap().to_primitive();
    if (!valid_number(length))
        return None();
    return Some(Decimal { length, cursor.position() });
}
auto milliseconds(ref<str> value) -> Option<Scalar> {
    const auto number = numeric(value);
    if (!number)
        return None();
    auto unit = part(value, number->length, value->len());
    if (same_keyword(unit, "ms"_str))
        return Some(Scalar(number->number));
    if (same_keyword(unit, "s"_str))
        return Some(number->number * 1000);
    return None();
}

auto dimension(Scalar number, ref<str> unit) -> Option<Length> {
    if (unit->is_empty())
        return number == 0 ? Some(Length {}) : None<Length>();
    if (same_keyword(unit, "%"_str))
        return Some(Length { number, LengthUnit::Percent });
    if (same_keyword(unit, "em"_str))
        return Some(Length { number, LengthUnit::Em });
    // Style resolution has no font metrics yet. CSS Values defines 0.5em as the x-height fallback.
    if (same_keyword(unit, "ex"_str))
        return Some(Length { number * 0.5, LengthUnit::Em });
    if (same_keyword(unit, "rem"_str))
        return Some(Length { number, LengthUnit::Rem });
    if (same_keyword(unit, "vh"_str))
        return Some(Length { number, LengthUnit::Vh });
    if (same_keyword(unit, "vw"_str))
        return Some(Length { number, LengthUnit::Vw });
    if (auto ratio = lookup(unit, physical_units))
        return Some(Length { number * *ratio });
    return None();
}
auto length(ref<str> value, bool allow_auto = false) -> Option<Length> {
    if (allow_auto && same_keyword(value, "auto"_str))
        return Some(Length { 0, LengthUnit::Auto });
    const auto number = numeric(value);
    return number ? dimension(number->number, part(value, number->length, value->len())) : None<Length>();
}
auto computed_length(Length input, Scalar em_size, Scalar root_em, Size viewport = {}) -> Length {
    if (input.unit == LengthUnit::Vw)
        return { input.value * viewport.width / 100, LengthUnit::Px };
    if (input.unit == LengthUnit::Vh)
        return { input.value * viewport.height / 100, LengthUnit::Px };
    if (input.unit == LengthUnit::Em)
        return { input.value * em_size, LengthUnit::Px };
    if (input.unit == LengthUnit::Rem)
        return { input.value * root_em, LengthUnit::Px };
    return input;
}
auto computed_sum(slice<Length> terms, Scalar em_size, Scalar root_em, Size viewport) -> Length {
    return Length::Expression::compute(Length::Expression::Operation::Sum, terms, em_size, root_em, viewport);
}
auto as_border_width(ref<str> value) -> Option<Length> {
    if (auto width = lookup(value, border_widths))
        return Some(Length { *width });
    if (auto width = length(value); width && width->value >= 0 && width->unit != LengthUnit::Percent)
        return width;
    return None();
}
auto nonnegative_number(ref<str> value) -> Option<Scalar> {
    if (auto amount = numeric(value); amount && amount->length == value->len() && amount->number >= 0)
        return Some(Scalar(amount->number));
    return None();
}
struct AspectRatio {
    Scalar value {};
    bool fallback {};
};
auto aspect_ratio(ref<str> value) -> Option<AspectRatio> {
    Tokenizer cursor { value };
    auto token = cursor.read_components("/"_str, true);
    bool automatic = same_keyword(token, "auto"_str);
    if (automatic) {
        if (cursor.end())
            return Some(AspectRatio {});
        cursor.skip_space();
        token = cursor.read_components("/"_str, true);
    }
    auto width = nonnegative_number(token);
    if (!width)
        return None();
    cursor.skip_space();
    Scalar height = 1;
    if (cursor.take('/')) {
        cursor.skip_space();
        auto denominator = nonnegative_number(cursor.read_components(""_str, true));
        if (!denominator)
            return None();
        height = *denominator;
        cursor.skip_space();
    }
    if (!cursor.end()) {
        if (automatic || !same_keyword(cursor.read_components(""_str), "auto"_str))
            return None();
        automatic = true;
    }
    if (*width == 0 || height == 0)
        return Some(AspectRatio {});
    const auto ratio = *width / height;
    if (!rstd::f64(ratio).is_finite())
        return None();
    return Some(AspectRatio { ratio, automatic });
}
auto object_position(ref<str> value, Property property = P::ObjectPosition) -> Option<ObjectPosition> {
    Tokenizer cursor { value };
    ref<str> words[] { ""_str, ""_str, ""_str, ""_str };
    unsigned count {};
    while (!cursor.end()) {
        cursor.skip_space();
        if (cursor.end())
            break;
        if (count == 4)
            return None();
        words[count++] = cursor.read_components(""_str, true);
    }
    if (count == 0 || (count == 3 && property != P::BackgroundPosition) || (count > 2 && property == P::TransformOrigin))
        return None();
    auto horizontal = [](ref<str> word) {
        return same_keyword(word, "left"_str) || same_keyword(word, "right"_str);
    };
    auto vertical = [](ref<str> word) {
        return same_keyword(word, "top"_str) || same_keyword(word, "bottom"_str);
    };
    const bool reversed = vertical(words[0]) || (count >= 2 && horizontal(words[1]));
    ObjectPosition position;
    unsigned component {};
    for (unsigned i {}; i < count; ++i) {
        if (component >= 2)
            return None();
        const bool x = (component++ == 0) != reversed;
        auto &axis = x ? position.x : position.y;
        const auto word = words[i];
        if (x ? horizontal(word) : vertical(word)) {
            axis.from_end = same_keyword(word, x ? "right"_str : "bottom"_str);
            axis.offset = property == P::TransformOrigin ? Length { 0, LengthUnit::Percent } : Length {};
            if (count >= 3 && i + 1 < count)
                if (const auto offset = length(words[i + 1])) {
                    axis.offset = *offset;
                    ++i;
                }
        } else if (!same_keyword(word, "center"_str)) {
            const auto offset = length(word);
            if (!offset || reversed || count >= 3)
                return None();
            axis.offset = *offset;
        }
    }
    return Some(rstd::move(position));
}
auto background_size(ref<str> value) -> Option<BackgroundSize> {
    BackgroundSize size;
    if (auto fit = lookup(value, object_fits); fit && (*fit == ObjectFit::Cover || *fit == ObjectFit::Contain)) {
        size.fit = *fit;
        return Some(rstd::move(size));
    }
    Tokenizer cursor { value };
    auto width = length(cursor.read_components(""_str, true), true);
    if (!width || width->value < 0)
        return None();
    size.width = *width;
    if (cursor.skip_space() && !cursor.end()) {
        auto height = length(cursor.read_components(""_str, true), true);
        if (!height || height->value < 0 || !cursor.end())
            return None();
        size.height = *height;
    }
    return Some(rstd::move(size));
}
auto url(Tokenizer &cursor) -> Option<String> {
    auto name = cursor.identifier();
    if (!name || !same_keyword(name->as_str(), "url"_str) || !cursor.take('('))
        return None();
    auto source = cursor.url_body();
    cursor.skip_space();
    if (!source || !cursor.take(')'))
        return None();
    return source;
}
void fixup_stops(LinearGradient &gradient) {
    auto &stops = gradient.stops;
    if (stops.is_empty())
        return;
    if (stops[usize()].offset < 0)
        stops[usize()].offset = 0;
    if (auto &last = stops[stops.len() - usize(1)]; last.offset < 0)
        last.offset = 1;
    usize previous {};
    for (usize i { 1 }; i < stops.len(); ++i) {
        if (stops[i].offset < 0)
            continue;
        const auto start = stops[previous].offset;
        stops[i].offset = rstd::cmp::max(stops[i].offset, start);
        const auto step = (stops[i].offset - start) / Scalar((i - previous).to_primitive());
        for (auto j = previous + usize(1); j < i; ++j)
            stops[j].offset = start + step * Scalar((j - previous).to_primitive());
        previous = i;
    }
    const auto end = stops[stops.len() - usize(1)].offset;
    if (end > 1) {
        gradient.extent = end;
        for (auto &stop : stops)
            stop.offset /= end;
    }
}

auto linear_gradient(Tokenizer &cursor) -> Option<LinearGradient> {
    LinearGradient gradient;
    auto component = trim(cursor.read_components(",)"_str));
    bool direction = true;
    if (auto angle = numeric(component); angle &&
                                         same_keyword(part(component, angle->length, component->len()), "deg"_str)) {
        const f64 radians(angle->number * 0.017453292519943295);
        gradient.direction = { radians.sin().to_primitive(), -radians.cos().to_primitive() };
    } else if (same_keyword(component, "to right"_str))
        gradient.direction = { 1, 0 };
    else if (same_keyword(component, "to left"_str))
        gradient.direction = { -1, 0 };
    else if (same_keyword(component, "to top"_str))
        gradient.direction = { 0, -1 };
    else if (!same_keyword(component, "to bottom"_str))
        direction = false;
    if (direction) {
        if (!cursor.take(','))
            return None();
        component = trim(cursor.read_components(",)"_str));
    }
    auto &stops = gradient.stops;
    for (;;) {
        if (stops.len() >= usize(256))
            return None();
        Tokenizer item { component };
        const auto text = item.read_components(""_str, true);
        const auto color = parse_color(text);
        if (!color)
            return None();
        Scalar offset = -1;
        bool pixels {};
        if (item.skip_space()) {
            auto position = length(trim(item.read_components(""_str)));
            if (!position || (position->unit != LengthUnit::Percent && position->unit != LengthUnit::Px) || position->value < 0)
                return None();
            pixels = position->unit == LengthUnit::Px;
            gradient.needs_size |= pixels;
            offset = pixels ? position->value : position->value / 100;
        }
        stops.push({ offset, *color, same_keyword(text, "currentcolor"_str), pixels });
        if (!cursor.take(','))
            break;
        component = trim(cursor.read_components(",)"_str));
    }
    if (stops.len() < usize(2) || !cursor.take(')') || !cursor.end())
        return None();
    if (!gradient.needs_size)
        fixup_stops(gradient);
    return Some(rstd::move(gradient));
}

auto copy_images(slice<BackgroundImage> source) -> Vec<BackgroundImage> {
    Vec<BackgroundImage> result;
    result.reserve(source.len());
    for (const auto &image : source)
        result.push(image.clone());
    return result;
}

auto background_image(ref<str> value) -> Option<BackgroundImage> {
    if (same_keyword(value, "none"_str))
        return Some(BackgroundImage {});
    Tokenizer cursor { value };
    const auto start = cursor.checkpoint();
    auto function = cursor.identifier();
    if (function && same_keyword(function->as_str(), "linear-gradient"_str) && cursor.take('(')) {
        auto gradient = linear_gradient(cursor);
        if (!gradient)
            return None();
        return Some(BackgroundImage { String::make(value), Some(rstd::sync::Arc<LinearGradient>::make(gradient.unwrap())) });
    }
    cursor.rewind(start);
    auto source = url(cursor);
    if (!source || !cursor.end())
        return None();
    return Some(BackgroundImage { source.unwrap() });
}
auto sequential_weight(ref<str> value) -> Option<unsigned> {
    if (auto amount = numeric(value); amount && amount->length == value->len() && amount->number >= 1 &&
                                      amount->number <= 1000 && __builtin_floor(amount->number) == amount->number)
        return Some(static_cast<unsigned>(amount->number));
    return None();
}

auto angle_degrees(ref<str> angle, bool unitless_zero = false) -> Option<Scalar> {
    auto amount = numeric(angle);
    if (!amount)
        return None();
    const auto unit = part(angle, amount->length, angle->len());
    auto degrees = amount->number;
    if (same_keyword(unit, "rad"_str))
        degrees *= 57.29577951308232;
    else if (same_keyword(unit, "grad"_str))
        degrees *= 0.9;
    else if (same_keyword(unit, "turn"_str))
        degrees *= 360;
    else if (!same_keyword(unit, "deg"_str) && !(unitless_zero && !degrees && unit->is_empty()))
        return None();
    return Some(Scalar(degrees));
}

auto oblique_degrees(ref<str> value) -> Option<float> {
    Tokenizer cursor { value };
    auto keyword = cursor.identifier();
    if (!keyword || !same_keyword(keyword->as_str(), "oblique"_str) || !cursor.skip_space())
        return None();
    const auto degrees = angle_degrees(trim(cursor.read_components(""_str)));
    if (!degrees || !(*degrees >= -90 && *degrees <= 90))
        return None();
    return Some(float(*degrees));
}

auto family_name(ref<str> value) -> Option<String> {
    Tokenizer cursor { value };
    cursor.skip_space();
    if (cursor.peek() == '\'' || cursor.peek() == '"') {
        auto word = cursor.quoted();
        cursor.skip_space();
        if (word && !word->is_empty() && cursor.end())
            return word;
        return None();
    }
    String result;
    do {
        auto word = cursor.identifier();
        if (!word)
            return None();
        if (!result.is_empty())
            result.push_ascii(' ');
        result.push_str(word->as_str());
        if (!cursor.skip_space())
            break;
    } while (!cursor.end() && cursor.peek() != ',');
    if (cursor.end())
        return Some(rstd::move(result));
    return None();
}

struct FontFamilies {
    String first;
    Vec<String> fallbacks;
};

auto family(ref<str> value) -> Option<FontFamilies> {
    Tokenizer list { value };
    FontFamilies names;
    do {
        auto parsed = family_name(trim(list.read_components(","_str)));
        if (!parsed)
            return None();
        if (names.first.is_empty())
            names.first = rstd::move(parsed).unwrap();
        else
            names.fallbacks.push(rstd::move(parsed).unwrap());
    } while (list.take(','));
    return Some(rstd::move(names));
}

struct Decorations {
    bool underline {}, strike {};
};
auto decorations(ref<str> value) -> Option<Decorations> {
    if (same_keyword(value, "none"_str))
        return Some(Decorations {});
    Tokenizer cursor { value };
    Decorations result;
    bool any {};
    while (!cursor.end()) {
        cursor.skip_space();
        const auto word = cursor.read_components(""_str, true);
        if (same_keyword(word, "underline"_str))
            result.underline = true;
        else if (same_keyword(word, "line-through"_str))
            result.strike = true;
        else if (!same_keyword(word, "overline"_str) && !same_keyword(word, "blink"_str))
            return None();
        any = true;
    }
    return any ? Some(result) : None<Decorations>();
}

auto intrinsic_width(ref<str> value) -> Option<Length> {
    if (same_keyword(value, "min-content"_str))
        return Some(Length { 0, LengthUnit::MinContent });
    if (same_keyword(value, "max-content"_str))
        return Some(Length { 0, LengthUnit::MaxContent });
    if (same_keyword(value, "fit-content"_str))
        return Some(Length { 0, LengthUnit::FitContent });
    return {};
}

auto valid(Property property, ref<str> value) -> bool {
    if (value->is_empty())
        return false;
    if (resolution(value) != Resolution::Specified)
        return true;
    switch (property) {
    case P::Display:
        return lookup(value, displays).is_some();
    case P::Content:
        return same_keyword(value, "none"_str) || same_keyword(value, "normal"_str);
    case P::Clear:
        return lookup(value, clear_sides).is_some();
    case P::BorderCollapse:
        return lookup(value, border_collapse).is_some();
    case P::TableLayout:
        return lookup(value, table_layout).is_some();
    case P::BoxSizing:
        return lookup(value, box_sizing).is_some();
    case P::Visibility:
        return lookup(value, visibilities).is_some();
    case P::PointerEvents:
        return same_keyword(value, "auto"_str) || same_keyword(value, "none"_str);
    case P::Position:
        return lookup(value, positions).is_some();
    case P::Float:
        return lookup(value, float_sides).is_some();
    case P::Order:
        return integer(value).is_some();
    case P::ZIndex:
        return same_keyword(value, "auto"_str) || integer(value).is_some();
    case P::OverflowX:
    case P::OverflowY:
        return lookup(value, overflows).is_some();
    case P::TextOverflow:
        return lookup(value, text_overflows).is_some();
    case P::TransitionProperty:
        return lookup(value, transition_properties).is_some();
    case P::TransitionTimingFunction:
        return lookup(value, timing_functions).is_some();
    case P::TransitionDuration:
    case P::TransitionDelay:
    case P::BoxShadow:
    case P::TextShadow:
    case P::BackdropFilter:
    case P::FeatureSettings:
    case P::Transform:
    case P::TransformOrigin:
    case P::BorderSpacing:
    case P::Opacity:
        return false;
    case P::Top:
    case P::Right:
    case P::Bottom:
    case P::Left:
        return length(value, true).is_some();
    case P::FlexDirection:
        return lookup(value, flex_directions).is_some();
    case P::FlexWrap:
        return lookup(value, flex_wrap).is_some();
    case P::FlexGrow:
    case P::FlexShrink:
        return nonnegative_number(value).is_some();
    case P::GridRow:
    case P::GridRowEnd:
    case P::GridColumn:
    case P::GridColumnEnd:
    case P::GridAutoRows:
    case P::GridTemplateRows:
    case P::GridTemplateColumns:
        return false;
    case P::AlignContent:
    case P::JustifyContent:
        return lookup(value, justify_contents).is_some();
    case P::AlignSelf:
        if (same_keyword(value, "auto"_str))
            return true;
        [[fallthrough]];
    case P::AlignItems:
        return lookup(value, align_items).is_some();
    case P::PathData:
        return same_keyword(value, "none"_str);
    case P::Fill:
    case P::Stroke:
        if (same_keyword(value, "none"_str))
            return true;
        [[fallthrough]];
    case P::Color:
    case P::Background:
    case P::BorderTopColor:
    case P::BorderRightColor:
    case P::BorderBottomColor:
    case P::BorderLeftColor: {
        auto parsed = licolor::css::parse_color(value);
        return parsed.is_ok() && !parsed->system;
    }
    case P::ScrollMarginTop:
    case P::ScrollMarginRight:
    case P::ScrollMarginBottom:
    case P::ScrollMarginLeft:
    case P::ScrollPaddingTop:
    case P::ScrollPaddingRight:
    case P::ScrollPaddingBottom:
    case P::ScrollPaddingLeft:
        return false;
    case P::MarginTop:
    case P::MarginRight:
    case P::MarginBottom:
    case P::MarginLeft:
        return length(value, true).is_some();
    case P::Indent:
        return length(value).is_some();
    case P::LetterSpacing: {
        const auto spacing = length(value);
        return same_keyword(value, "normal"_str) || (spacing && spacing->unit != LengthUnit::Percent);
    }
    case P::AspectRatio:
        return false;
    case P::ObjectFit:
        return lookup(value, object_fits).is_some();
    case P::ObjectPosition:
        return object_position(value).is_some();
    case P::ImageRendering:
        return lookup(value, image_renderings).is_some();
    case P::Contain: {
        if (same_keyword(value, "none"_str) || same_keyword(value, "strict"_str) || same_keyword(value, "content"_str))
            return true;
        constexpr Keyword<unsigned> types[] {
            { "size"_str, 1 },
            { "inline-size"_str, 1 },
            { "layout"_str, 2 },
            { "style"_str, 4 },
            { "paint"_str, 8 },
        };
        Tokenizer cursor { value };
        unsigned mask {};
        while (cursor.skip_space(), !cursor.end()) {
            const auto bit = lookup(cursor.read_components(""_str, true), types);
            if (!bit || (mask & *bit))
                return false;
            mask |= *bit;
        }
        return mask != 0;
    }
    case P::OutlineStyle:
        return same_keyword(value, "none"_str) || same_keyword(value, "auto"_str);
    case P::BackgroundOrigin:
    case P::BackgroundClip:
    case P::BackgroundImage:
    case P::BackgroundRepeat:
    case P::BackgroundPosition:
    case P::BackgroundSize:
    case P::MaskOrigin:
    case P::MaskClip:
    case P::MaskImage:
    case P::MaskRepeat:
    case P::MaskPosition:
    case P::MaskSize:
        return false;
    case P::MaxWidth:
    case P::MaxHeight:
        if (same_keyword(value, "none"_str))
            return true;
        [[fallthrough]];
    case P::Width:
    case P::Height:
    case P::MinWidth:
    case P::MinHeight:
    case P::FlexBasis:
    case P::RowGap:
    case P::ColumnGap:
    case P::BorderRadius:
    case P::PaddingTop:
    case P::PaddingRight:
    case P::PaddingBottom:
    case P::PaddingLeft: {
        if ((property == P::Width || property == P::Height) && intrinsic_width(value))
            return true;
        if (property == P::FlexBasis && same_keyword(value, "content"_str))
            return true;
        auto parsed = length(value, property == P::Width || property == P::Height || property == P::FlexBasis || property == P::MinWidth || property == P::MinHeight);
        return parsed && parsed->value >= 0;
    }
    case P::BorderTop:
    case P::BorderRight:
    case P::BorderBottom:
    case P::BorderLeft:
        return as_border_width(value).is_some();
    case P::BorderTopStyle:
    case P::BorderRightStyle:
    case P::BorderBottomStyle:
    case P::BorderLeftStyle:
        return lookup(value, border_styles).is_some();
    case P::Family:
        return family(value).is_some();
    case P::Size: {
        if (lookup(value, font_sizes) || same_keyword(value, "larger"_str) || same_keyword(value, "smaller"_str))
            return true;
        auto parsed = length(value);
        return parsed && parsed->value >= 0;
    }
    case P::Weight:
        return same_keyword(value, "normal"_str) || same_keyword(value, "bold"_str) ||
               same_keyword(value, "bolder"_str) || same_keyword(value, "lighter"_str) || sequential_weight(value).is_some();
    case P::Italic:
        return lookup(value, italic_values).is_some() || oblique_degrees(value).is_some();
    case P::LineHeight: {
        if (same_keyword(value, "normal"_str) || nonnegative_number(value))
            return true;
        auto parsed = length(value);
        return parsed && parsed->value >= 0;
    }
    case P::OverflowWrap:
        return lookup(value, overflow_wrap_modes).is_some();
    case P::WhiteSpace:
        return lookup(value, whitespace_modes).is_some();
    case P::Align:
        return lookup(value, alignments).is_some();
    case P::WritingMode:
        return lookup(value, writing_modes).is_some();
    case P::Direction:
        return lookup(value, directions).is_some();
    case P::VerticalAlign:
        return lookup(value, verticals).is_some() || length(value).is_some();
    case P::Decoration:
        return decorations(value).is_some();
    case P::ListStyle:
        return lookup(value, marker_styles).is_some();
    default:
        return false;
    }
}

struct Transform {
    Scalar scale { 1 };
    Vec<Length> x, y;
};

using BackgroundLayers = rstd::sync::Arc<Vec<BackgroundLayer>>;

struct SpecifiedShadow {
    Length lengths[4];
    Option<Color> color;
    bool inset {};
};

struct Declaration {
    Property property;
    String value;
    bool important {};
    Resolution resolved { resolution(value.as_str()) };
    int grid_line {};
    Index grid_span {};
    GridLineName grid_name;
    GridRepeat grid_repeat;
    GridLineList grid_lines;
    Vec<GridTrack> tracks;
    Vec<Length> terms;
    Option<Scalar> number;
    Option<Box<Transform>> transform;
    AspectRatio ratio;
    bool quoted {};
    String name;
    Vec<BackgroundImage> images;
    Option<BackgroundLayers> layers;
    Vec<SpecifiedShadow> shadows;
    Vec<FontFeature> features;

    auto same_property(const Declaration &other) const -> bool {
        return property == other.property && (property != P::Custom || name == other.name);
    }
};

auto grid_length(ref<str> value, bool allow_auto = false) -> Option<Length>;

auto grid_breadth(ref<str> word) -> Option<GridTrack> {
    if (same_keyword(word, "min-content"_str))
        return Some(GridTrack { .intrinsic = Some(GridTrack::Intrinsic::MinContent) });
    if (same_keyword(word, "max-content"_str))
        return Some(GridTrack { .intrinsic = Some(GridTrack::Intrinsic::MaxContent) });
    if (auto size = grid_length(word, true))
        return Some(GridTrack { *size, 0, {}, size->unit != LengthUnit::Auto });
    const auto factor = numeric(word);
    if (!factor || factor->number < 0 || !same_keyword(part(word, factor->length, word->len()), "fr"_str))
        return None();
    return Some(GridTrack { {}, factor->number });
}

auto grid_track(ref<str> word) -> Option<GridTrack> {
    if (!word->contains("("_str))
        return grid_breadth(word);
    Tokenizer function(word);
    const auto name = function.identifier();
    if (!name || !same_keyword(name->as_str(), "minmax"_str) || !function.take('('))
        return grid_breadth(word);
    const auto minimum = grid_length(trim(function.read_components(","_str)));
    if (!minimum || !function.take(','))
        return None();
    const auto maximum = grid_breadth(trim(function.read_components(")"_str)));
    if (!maximum || !function.take(')') || !function.end() || maximum->size.unit == LengthUnit::Auto)
        return None();
    GridTrack track { *minimum, maximum->fraction, {}, true };
    if (maximum->fixed_minimum)
        track.maximum = Some(Length(maximum->size));
    return Some(rstd::move(track));
}

auto grid_name(ref<str> name) -> bool {
    return resolution(name) == Resolution::Specified && !same_keyword(name, "auto"_str) && !same_keyword(name, "span"_str) &&
           !same_keyword(name, "default"_str) && !same_keyword(name, "revert"_str) && !same_keyword(name, "revert-layer"_str);
}

auto grid_edge_text(int number, Index span, const GridLineName &name) -> String {
    String result;
    if (span)
        result = span == 1 && name ? String::make("span"_str) : rstd::format("span {}", span);
    else if (number)
        result = rstd::format("{}", number);
    else if (!name)
        return String::make("auto"_str);
    if (name) {
        if (!result.is_empty())
            result.push_ascii(' ');
        result.push_str(css::serialize_identifier((*name)->as_str()).as_str());
    }
    return result;
}

auto grid_tracks(ref<str> value, Vec<GridTrack> &tracks, Vec<GridLineNames> &lines, GridRepeat *repeat) -> bool {
    if (repeat && same_keyword(value, "none"_str))
        return true;
    Tokenizer cursor(value);
    while (cursor.skip_space(), !cursor.end()) {
        if (cursor.take('[')) {
            Vec<String> names;
            while (cursor.skip_space(), !cursor.take(']')) {
                auto name = cursor.identifier();
                if (!name || !grid_name(name->as_str()))
                    return false;
                names.push(rstd::move(name).unwrap());
            }
            if (!names.is_empty())
                lines.push({ Index(tracks.len().to_primitive()), rstd::sync::Arc<Vec<String>>::make(rstd::move(names)) });
            cursor.skip_space();
            if (cursor.end())
                break;
        }
        const auto word = cursor.read_components("["_str, true);
        if (word->is_empty() || tracks.len() == usize(GridStyle::track_limit))
            return false;
        if (auto track = grid_track(word)) {
            tracks.push(rstd::move(*track));
            continue;
        }
        Tokenizer function(word);
        const auto name = function.identifier();
        if (!repeat || !name || !same_keyword(name->as_str(), "repeat"_str) || !function.take('('))
            return false;
        const auto repetitions = trim(function.read_components(","_str));
        if (!function.take(','))
            return false;
        Vec<GridTrack> pattern;
        Vec<GridLineNames> pattern_lines;
        if (!grid_tracks(trim(function.read_components(")"_str)), pattern, pattern_lines, nullptr) || !function.take(')') || !function.end())
            return false;
        const bool fit = same_keyword(repetitions, "auto-fit"_str);
        const bool automatic = fit || same_keyword(repetitions, "auto-fill"_str);
        Index count = 1;
        if (automatic) {
            if (repeat->count)
                return false;
            *repeat = { Index(tracks.len().to_primitive()), Index(pattern.len().to_primitive()), fit };
        } else {
            const auto number = rstd::from_str<u32>(repetitions);
            if (!number || *number == u32())
                return false;
            count = number->to_primitive();
        }
        if (usize(count) > (usize(GridStyle::track_limit) - tracks.len()) / pattern.len())
            return false;
        for (Index i {}; i < count; ++i) {
            for (const auto &line : pattern_lines)
                lines.push({ Index(tracks.len().to_primitive()) + line.offset, line.names.clone(), automatic });
            for (const auto &track : pattern)
                tracks.push(track.clone());
        }
    }
    if (repeat && repeat->count)
        for (const auto &track : tracks)
            if (!track.fixed_minimum)
                return false;
    return !tracks.is_empty();
}

auto add_term(Vec<Length> &terms, Length term, Scalar factor) -> bool {
    term.value *= factor;
    if (term.is_simple()) {
        for (auto &existing : terms) {
            if (existing.unit == term.unit && existing.is_simple()) {
                existing.value += term.value;
                return valid_number(existing.value);
            }
        }
    }
    if (!valid_number(term.value))
        return false;
    terms.push(rstd::move(term));
    return true;
}

struct Calculation {
    // Preserve the type and percentage basis even when a coefficient becomes zero.
    Vec<Length> terms;
    Scalar number {};
    auto is_number() const -> bool { return terms.is_empty(); }

    auto multiply(Scalar factor) -> bool {
        if (is_number()) {
            number *= factor;
            return valid_number(number);
        }
        for (auto &term : terms) {
            term.value *= factor;
            if (!valid_number(term.value))
                return false;
        }
        return true;
    }

    auto add(const Calculation &other, Scalar sign) -> bool {
        if (is_number() != other.is_number())
            return false;
        if (is_number()) {
            number += sign * other.number;
            return valid_number(number);
        }
        for (const auto &term : other.terms)
            if (!add_term(terms, term, sign))
                return false;
        return true;
    }
};

struct CalculationParser {
    Tokenizer cursor;

    auto function(unsigned depth, bool parentheses = false) -> Option<Calculation> {
        using Operation = Length::Expression::Operation;
        Operation op = Operation::Sum;
        if (!parentheses) {
            const auto name = cursor.identifier();
            if (!name)
                return None();
            if (same_keyword(name->as_str(), "min"_str))
                op = Operation::Minimum;
            else if (same_keyword(name->as_str(), "max"_str))
                op = Operation::Maximum;
            else if (!same_keyword(name->as_str(), "calc"_str))
                return None();
        }
        if (depth > 64 || !cursor.take('('))
            return None();
        auto result = sum(depth);
        if (!result || cursor.take(')'))
            return result;
        if (op == Operation::Sum)
            return None();
        const bool numeric = result->is_number();
        Vec<Length> choices;
        if (!numeric)
            choices.push(Length::Expression::make(Operation::Sum, rstd::move(result->terms)));
        while (cursor.take(',')) {
            auto next = sum(depth);
            if (!next || numeric != next->is_number())
                return None();
            if (numeric)
                result->number = Length::Expression::combine(op, result->number, next->number);
            else
                choices.push(Length::Expression::make(Operation::Sum, rstd::move(next->terms)));
        }
        if (!cursor.take(')'))
            return None();
        if (!numeric)
            result->terms.push(Length::Expression::make(op, rstd::move(choices)));
        return result;
    }
    auto operand(unsigned depth) -> Option<Calculation> {
        cursor.skip_space();
        if (cursor.peek() == '(' || cursor.starts_identifier())
            return function(depth + 1, cursor.peek() == '(');
        const auto token = cursor.read_components("*/,)"_str, true);
        const auto amount = numeric(token);
        if (!amount)
            return None();
        if (amount->length == token->len())
            return Some(Calculation { .number = amount->number });
        const auto term = dimension(amount->number, part(token, amount->length, token->len()));
        if (!term)
            return None();
        Calculation result;
        result.terms.push(Length(*term));
        return Some(rstd::move(result));
    }
    auto product(unsigned depth) -> Option<Calculation> {
        auto result = operand(depth);
        if (!result)
            return None();
        for (;;) {
            const auto end = cursor.checkpoint();
            cursor.skip_space();
            const bool divide = cursor.take('/');
            if (!divide && !cursor.take('*')) {
                cursor.rewind(end);
                return result;
            }
            auto rhs = operand(depth);
            if (!rhs)
                return None();
            if (rhs->is_number()) {
                if ((divide && rhs->number == 0) || !result->multiply(divide ? 1 / rhs->number : rhs->number))
                    return None();
            } else {
                if (divide || !result->is_number() || !rhs->multiply(result->number))
                    return None();
                result = rstd::move(rhs);
            }
        }
    }
    auto sum(unsigned depth) -> Option<Calculation> {
        auto result = product(depth);
        if (!result)
            return None();
        for (;;) {
            const bool separated = cursor.skip_space();
            if (cursor.peek() == ')' || cursor.peek() == ',')
                return result;
            const bool subtract = cursor.take('-');
            if (!separated || (!subtract && !cursor.take('+')) || !cursor.skip_space())
                return None();
            const auto rhs = product(depth);
            if (!rhs || !result->add(*rhs, subtract ? -1 : 1))
                return None();
        }
    }
};

auto calculation(ref<str> value) -> Option<Calculation> {
    CalculationParser parser { Tokenizer(value) };
    auto result = parser.function(1);
    if (!parser.cursor.end())
        return None();
    return result;
}

auto grid_length(ref<str> value, bool allow_auto) -> Option<Length> {
    if (auto simple = length(value, allow_auto))
        return simple->value >= 0 ? rstd::move(simple) : None<Length>();
    auto parsed = calculation(value);
    if (!parsed || parsed->is_number())
        return None();
    return Some(Length::Expression::make(Length::Expression::Operation::Sum, rstd::move(parsed->terms)));
}

auto number_or_percent(ref<str> value) -> Option<Scalar> {
    const auto number = numeric(value);
    if (!number)
        return None();
    const auto suffix = part(value, number->length, value->len());
    if (suffix->is_empty())
        return Some(Scalar(number->number));
    return suffix == "%"_str ? Some(number->number / 100) : None<Scalar>();
}

struct TransformStep {
    TransformMatrix matrix;
    Vec<Length> x, y;
};

auto transform_step(Tokenizer &cursor) -> Option<TransformStep> {
    const auto function = cursor.identifier();
    if (!function || !cursor.take('('))
        return None();
    const auto name = function->as_str();
    auto is = [&](ref<str> keyword) {
        return same_keyword(name, keyword);
    };
    TransformStep step;
    auto &m = step.matrix.values;
    auto argument = [&] {
        return trim(cursor.read_components(",)"_str));
    };
    auto translate = [&](Vec<Length> &axis) {
        const auto token = argument();
        if (const auto offset = length(token))
            return add_term(axis, *offset, 1);
        auto offset = calculation(token);
        if (!offset || offset->is_number())
            return false;
        axis = rstd::move(offset->terms);
        return true;
    };
    if (is("matrix"_str) || is("matrix3d"_str)) {
        step.matrix.spatial = is("matrix3d"_str);
        constexpr unsigned planar[] { 0, 1, 4, 5, 12, 13 };
        for (unsigned i = 0; i < (step.matrix.spatial ? 16u : 6u); ++i) {
            if (i && !cursor.take(','))
                return None();
            auto token = argument();
            auto value = numeric(token);
            if (!value || value->length != token->len())
                return None();
            m[step.matrix.spatial ? i : planar[i]] = value->number;
        }
    } else if (is("rotate"_str) || is("rotatez"_str) || is("rotatex"_str) || is("rotatey"_str)) {
        const auto degrees = angle_degrees(argument(), true);
        if (!degrees || !valid_number(*degrees))
            return None();
        step.matrix.spatial = !is("rotate"_str);
        const auto radians = f64(*degrees * 0.017453292519943295);
        const auto turns = *degrees / 180;
        const bool half = turns == int(turns);
        const auto c = half ? (int(turns) % 2 ? -1. : 1.) : radians.cos().to_primitive();
        const auto s = half ? 0. : radians.sin().to_primitive();
        const auto a = is("rotatex"_str) ? 1 : is("rotatey"_str) ? 2
                                                                 : 0;
        const auto b = (a + 1) % 3;
        m[a * 5] = m[b * 5] = c;
        m[a * 4 + b] = s;
        m[b * 4 + a] = -s;
    } else if (is("scale"_str) || is("scalex"_str) || is("scaley"_str) || is("scalez"_str) || is("scale3d"_str)) {
        const auto first = number_or_percent(argument());
        if (!first)
            return None();
        step.matrix.spatial = is("scale3d"_str) || is("scalez"_str);
        m[is("scaley"_str) ? 5 : is("scalez"_str) ? 10
                                                  : 0] = *first;
        if (is("scale"_str) || is("scale3d"_str)) {
            if (cursor.take(',')) {
                auto second = number_or_percent(argument());
                if (!second)
                    return None();
                m[5] = *second;
            } else if (step.matrix.spatial)
                return None();
            else
                m[5] = *first;
            if (step.matrix.spatial) {
                if (!cursor.take(','))
                    return None();
                auto third = number_or_percent(argument());
                if (!third)
                    return None();
                m[10] = *third;
            }
        }
    } else {
        const bool horizontal = is("translatex"_str);
        const bool vertical = is("translatey"_str);
        const bool spatial = is("translate3d"_str);
        const bool depth = is("translatez"_str);
        if (!horizontal && !vertical && !spatial && !depth && !is("translate"_str))
            return None();
        if (!depth && !translate(vertical ? step.y : step.x))
            return None();
        if (spatial) {
            if (!cursor.take(',') || !translate(step.y) || !cursor.take(','))
                return None();
        } else if (!horizontal && !vertical && !depth && cursor.take(',') && !translate(step.y))
            return None();
        if (spatial || depth) {
            const auto z = length(argument());
            if (!z || (z->unit != LengthUnit::Px && (z->value != 0 || z->unit == LengthUnit::Percent || z->unit == LengthUnit::Auto || z->is_intrinsic())))
                return None();
            step.matrix.spatial = true;
            m[14] = z->value;
        }
    }
    if (!cursor.take(')'))
        return None();
    cursor.skip_space();
    return Some(rstd::move(step));
}

auto transform_list(ref<str> value) -> Option<Transform> {
    Tokenizer cursor(value);
    Transform result;
    do {
        auto step = transform_step(cursor);
        if (!step)
            return None();
        // The layout and hit-test transforms support translations and uniform signed scale.
        const auto &m = step->matrix.values;
        if (m[0] != m[5] || m[10] != 1 || m[15] != 1 || m[1] || m[2] || m[3] || m[4] || m[6] || m[7] || m[8] || m[9] || m[11] || m[14])
            return None();
        auto offset = [&](Vec<Length> &axis, const Vec<Length> &terms, Scalar pixels) {
            if (pixels && !add_term(axis, Length { pixels }, result.scale))
                return false;
            for (const auto &term : terms)
                if (!add_term(axis, term, result.scale))
                    return false;
            return true;
        };
        if (!offset(result.x, step->x, m[12]) || !offset(result.y, step->y, m[13]))
            return None();
        result.scale *= m[0];
        if (!valid_number(result.scale))
            return None();
    } while (!cursor.end());
    return Some(rstd::move(result));
}

auto parse_features(Declaration &result, ref<str> value) -> bool {
    if (same_keyword(value, "normal"_str))
        return true;
    Tokenizer cursor { value };
    do {
        cursor.skip_space();
        auto name = cursor.quoted();
        if (!name || name->len() != usize(4))
            return false;
        Index tag {};
        for (const auto byte : name->as_str()->as_bytes()) {
            auto ch = byte.to_primitive();
            if (ch < 32 || ch > 126)
                return false;
            tag = (tag << 8) | ch;
        }
        const auto setting = trim(cursor.read_components(","_str));
        Index enabled = 1;
        if (same_keyword(setting, "off"_str))
            enabled = 0;
        else if (!setting->is_empty() && !same_keyword(setting, "on"_str)) {
            const auto n = integer(setting);
            if (!n || *n < 0)
                return false;
            enabled = Index(*n);
        }
        result.features.push({ tag, enabled });
    } while (cursor.take(','));
    return cursor.end();
}

auto parse_shadows(Declaration &result, ref<str> value) -> bool {
    const bool box = result.property == P::BoxShadow;
    if (same_keyword(value, "none"_str)) {
        result.value = String::make("none"_str);
        return true;
    }
    Tokenizer list { value };
    do {
        Tokenizer cursor { trim(list.read_components(","_str)) };
        SpecifiedShadow shadow;
        Option<ref<str>> color;
        String lengths;
        unsigned count {};
        bool complete {};
        while (cursor.skip_space(), !cursor.end()) {
            const auto token = cursor.read_components(""_str, true);
            auto term = length(token);
            const bool expression = !term && token->contains("("_str);
            if (expression) {
                if (auto sum = calculation(token); sum && !sum->is_number())
                    term = Some(Length::Expression::make(Length::Expression::Operation::Sum, rstd::move(sum->terms)));
            }
            if (term) {
                if (complete || count == (box ? 4u : 3u) || term->has_percentage() || (count == 2 && !expression && term->value < 0))
                    return false;
                if (count)
                    lengths.push_ascii(' ');
                if (!expression && term->unit == LengthUnit::Px)
                    lengths.push_str(term->computed_value().as_str());
                else
                    lengths.push_str(token);
                shadow.lengths[count++] = term.unwrap();
                continue;
            }
            complete = count != 0;
            if (box && !shadow.inset && same_keyword(token, "inset"_str))
                shadow.inset = true;
            else if (!color) {
                if (!same_keyword(token, "currentcolor"_str)) {
                    shadow.color = parse_color(token);
                    if (!shadow.color)
                        return false;
                }
                color = Some(ref<str>(token));
            } else
                return false;
        }
        if (count < 2)
            return false;
        if (!result.shadows.is_empty())
            result.value.push_str(", "_str);
        if (color) {
            result.value.push_str(*color);
            result.value.push_ascii(' ');
        }
        result.value.push_str(lengths.as_str());
        if (shadow.inset)
            result.value.push_str(" inset"_str);
        result.shadows.push(rstd::move(shadow));
    } while (list.take(','));
    return list.end();
}

void declare(Vec<Declaration> &output, Property property, ref<str> value, bool important) {
    if (property >= P::InlineSize && property < P::Count) {
        const auto first = output.len();
        declare(output, physical_property(property, WritingMode::HorizontalTb, Direction::Ltr), value, important);
        if (output.len() > first)
            output[first].property = property;
        return;
    }
    if (resolution(value) != Resolution::Specified) {
        output.push({ property, String::make(value), important });
    } else if (property == P::PathData && !same_keyword(value, "none"_str)) {
        Tokenizer cursor { value };
        auto name = cursor.identifier();
        if (!name || !same_keyword(name->as_str(), "path"_str) || !cursor.take('('))
            return;
        cursor.skip_space();
        auto string = cursor.quoted();
        cursor.skip_space();
        if (string && cursor.take(')') && cursor.end())
            output.push({ .property = property, .value = rstd::move(string).unwrap(), .important = important, .resolved = Resolution::Specified, .quoted = true });
    } else if (property == P::FeatureSettings) {
        Declaration result { .property = property, .important = important, .resolved = Resolution::Specified };
        if (parse_features(result, value))
            output.push(rstd::move(result));
    } else if (property == P::BackdropFilter) {
        Declaration result { property, String::make(value), important };
        if (!same_keyword(value, "none"_str)) {
            Tokenizer cursor { value };
            auto function = cursor.identifier();
            if (!function || !same_keyword(function->as_str(), "blur"_str) || !cursor.take('('))
                return;
            const auto arg = trim(cursor.read_components(")"_str));
            if (!cursor.take(')') || !cursor.end())
                return;
            if (arg->is_empty()) {
                result.terms.push(Length {});
            } else if (auto term = length(arg)) {
                if (term->unit == LengthUnit::Percent || term->value < 0)
                    return;
                result.terms.push(Length(*term));
            } else {
                auto calc = calculation(arg);
                if (!calc || calc->is_number())
                    return;
                for (const auto &term : calc->terms)
                    if (term.unit == LengthUnit::Percent)
                        return;
                result.terms = rstd::move(calc->terms);
            }
        }
        output.push(rstd::move(result));
    } else if (property == P::BoxShadow || property == P::TextShadow) {
        Declaration result { .property = property, .important = important, .resolved = Resolution::Specified };
        if (parse_shadows(result, value))
            output.push(rstd::move(result));
    } else if (property == P::AspectRatio) {
        if (auto ratio = aspect_ratio(value))
            output.push({ .property = property, .value = String::make(value), .important = important, .ratio = *ratio });
    } else if (property == P::BorderSpacing) {
        Declaration result { property, String::make(value), important };
        Tokenizer cursor { value };
        while (cursor.skip_space(), !cursor.end()) {
            const auto term = length(cursor.read_components(""_str, true));
            if (!term || term->unit == LengthUnit::Percent || term->value < 0 || result.terms.len() == usize(2))
                return;
            result.terms.push(Length(*term));
        }
        if (!result.terms.is_empty())
            output.push(rstd::move(result));
    } else if (property == P::Transform) {
        Declaration result { property, String::make(value), important };
        if (!same_keyword(value, "none"_str)) {
            auto transform = transform_list(value);
            if (!transform)
                return;
            result.transform = Some(Box<Transform>::make(rstd::move(*transform)));
        }
        output.push(rstd::move(result));
    } else if (property == P::TransformOrigin) {
        const auto origin = object_position(value, property);
        if (!origin)
            return;
        Declaration result { property, String::make(value), important };
        for (const auto &axis : { origin->x, origin->y })
            result.terms.push(axis.from_end ? Length { 100, LengthUnit::Percent } : Length(axis.offset));
        output.push(rstd::move(result));
    } else if (property == P::TransitionDuration || property == P::TransitionDelay) {
        auto time = milliseconds(value);
        if (time && (property == P::TransitionDelay || *time >= 0))
            output.push({ .property = property, .value = String::make(value), .important = important, .number = time });
    } else if (property == P::Opacity) {
        const auto opacity = parse_opacity(value);
        if (!opacity)
            return;
        output.push({ .property = property, .value = String::make(value), .important = important, .number = Some(rstd::cmp::min(1., rstd::cmp::max(0., *opacity))) });
    } else if (property >= P::GridRow && property <= P::GridColumnEnd) {
        Declaration result { property, String::make(value), important };
        if (!same_keyword(value, "auto"_str)) {
            Tokenizer cursor(value);
            bool span {};
            while (cursor.skip_space(), !cursor.end()) {
                if (auto name = cursor.identifier()) {
                    if (!span && same_keyword(name->as_str(), "span"_str)) {
                        if ((result.grid_line || result.grid_name) && !cursor.end())
                            return;
                        span = true;
                    } else if (!result.grid_name && grid_name(name->as_str())) {
                        result.grid_name = Some(rstd::sync::Arc<String>::make(rstd::move(name).unwrap()));
                    } else {
                        return;
                    }
                    if (!cursor.end() && !cursor.skip_space())
                        return;
                } else {
                    const auto line = rstd::from_str<i32>(cursor.read_components(""_str, true));
                    if (result.grid_line || !line || *line == i32())
                        return;
                    const int limit = int(GridStyle::track_limit);
                    result.grid_line = rstd::cmp::max(-limit, rstd::cmp::min(limit, line->to_primitive()));
                }
            }
            if (!result.grid_line && !result.grid_name)
                return;
            if (span) {
                if (result.grid_line < 0)
                    return;
                result.grid_span = result.grid_line ? Index(result.grid_line) : 1u;
                result.grid_line = 0;
            }
        }
        result.value = grid_edge_text(result.grid_line, result.grid_span, result.grid_name);
        output.push(rstd::move(result));
    } else if (property == P::GridAutoRows) {
        if (auto track = grid_track(value)) {
            Declaration result { property, String::make(value), important };
            result.tracks.push(rstd::move(*track));
            output.push(rstd::move(result));
        }
    } else if (property == P::GridTemplateRows || property == P::GridTemplateColumns) {
        Declaration result { property, String::make(value), important };
        Vec<GridLineNames> lines;
        if (grid_tracks(value, result.tracks, lines, &result.grid_repeat)) {
            if (!lines.is_empty())
                result.grid_lines = Some(rstd::sync::Arc<Vec<GridLineNames>>::make(rstd::move(lines)));
            output.push(rstd::move(result));
        }
    } else if ((property == P::Width || property == P::Height || property == P::MaxWidth ||
                property == P::MinWidth || property == P::MinHeight || property == P::MaxHeight ||
                property == P::RowGap || property == P::ColumnGap || property == P::FlexBasis ||
                property == P::Size || property == P::LineHeight || property == P::LetterSpacing ||
                property == P::BorderRadius || property == P::Indent ||
                (property >= P::Top && property <= P::Left) || (property >= P::ScrollMarginTop && property <= P::PaddingLeft)) &&
               value->contains("("_str)) {
        auto sum = calculation(value);
        if (!sum || (sum->is_number() && property != P::LineHeight))
            return;
        if (property == P::LetterSpacing || (property >= P::ScrollMarginTop && property <= P::ScrollMarginLeft))
            for (const auto &term : sum->terms)
                if (term.has_percentage())
                    return;
        Declaration result { property, String::make(value), important };
        if (sum->is_number())
            result.number = Some(rstd::cmp::max(0., sum->number));
        else {
            result.terms = rstd::move(sum->terms);
            bool percentage {}, pixels {}, linear = true;
            for (const auto &term : result.terms) {
                percentage |= term.unit == LengthUnit::Percent;
                pixels |= term.unit == LengthUnit::Px;
                linear &= term.is_simple() && (term.unit == LengthUnit::Percent || term.unit == LengthUnit::Px);
            }
            if (linear && percentage && pixels)
                result.value = computed_sum(result.terms.as_slice(), 0, 0, {}).computed_value();
        }
        output.push(rstd::move(result));
    } else if (property >= P::ScrollMarginTop && property <= P::ScrollPaddingLeft) {
        const bool padding = property >= P::ScrollPaddingTop;
        auto parsed = length(value, padding);
        if (!parsed || (padding ? parsed->value < 0 : parsed->unit == LengthUnit::Percent))
            return;
        Declaration result { property, parsed->unit == LengthUnit::Px ? parsed->computed_value() : String::make(value), important };
        if (parsed->unit != LengthUnit::Auto)
            result.terms.push(parsed.unwrap());
        output.push(rstd::move(result));
    } else if (property >= P::BackgroundOrigin && property <= P::MaskSize) {
        const bool mask = property >= P::MaskOrigin;
        const auto &fields = mask ? mask_properties : background_properties;
        Declaration result { property, String::make(value), important };
        Vec<BackgroundLayer> layers;
        Tokenizer cursor { value };
        do {
            const auto part = trim(cursor.read_components(","_str));
            if (mask && !cursor.end())
                return;
            BackgroundLayer layer;
            if (property == fields.image) {
                auto image = background_image(part);
                if (!image)
                    return;
                result.images.push(image.unwrap());
                continue;
            } else if (property == fields.origin || property == fields.clip) {
                auto box = lookup(part, background_boxes);
                if (!box)
                    return;
                (property == fields.clip ? layer.clip : layer.origin) = *box;
            } else if (property == fields.repeat) {
                auto repeat = lookup(part, repeat_keywords);
                if (!repeat)
                    return;
                layer.repeat = *repeat;
            } else if (property == fields.position) {
                auto position = object_position(part, P::BackgroundPosition);
                if (!position)
                    return;
                layer.position = *position;
            } else {
                auto size = background_size(part);
                if (!size)
                    return;
                layer.size = *size;
            }
            layers.push(rstd::move(layer));
        } while (cursor.take(','));
        if (!cursor.end())
            return;
        if (!layers.is_empty())
            result.layers = Some(BackgroundLayers::make(rstd::move(layers)));
        output.push(rstd::move(result));
    } else if (property == P::Content && !value->is_empty() && (byte_at(value, {}) == '"' || byte_at(value, {}) == '\'')) {
        Tokenizer cursor { value };
        auto string = cursor.quoted();
        if (string && cursor.end())
            output.push({ .property = property, .value = rstd::move(string).unwrap(), .important = important, .resolved = Resolution::Specified, .quoted = true });
    } else if (valid(property, value))
        output.push({ property, String::make(value), important });
}

auto words(ref<str> source) -> Vec<ref<str>> {
    Tokenizer cursor { source };
    Vec<ref<str>> result;
    while (cursor.skip_space(), !cursor.end()) {
        result.push(cursor.read_components(""_str, true));
    }
    return result;
}

void edges(Vec<Declaration> &output, Property top, ref<str> value, bool important) {
    const auto list = words(value);
    const auto count = list.len().to_primitive();
    if (!count || count > 4)
        return;
    const usize positions[] { usize(0), usize(count == 1 ? 0 : 1), usize(count >= 3 ? 2 : 0), usize(count == 4 ? 3 : count == 1 ? 0
                                                                                                                                : 1) };
    const auto before = output.len();
    for (unsigned i {}; i < 4; ++i)
        declare(output, Property(static_cast<unsigned>(top) + i), list[positions[i]], important);
    if (output.len() != before + usize(4))
        output.truncate(before);
}

void border(Vec<Declaration> &output, ref<str> value, bool important, unsigned first, unsigned count, bool logical = false) {
    auto width = "medium"_str, style = "none"_str, color = "currentColor"_str;
    if (resolution(value) != Resolution::Specified) {
        width = style = color = value;
    } else {
        bool width_set {}, style_set {}, color_set {};
        for (auto word : words(value)) {
            if (!width_set && as_border_width(word)) {
                width = word;
                width_set = true;
            } else if (!style_set && lookup(word, border_styles)) {
                style = word;
                style_set = true;
            } else if (!color_set && resolution(word) == Resolution::Specified && valid(P::BorderTopColor, word)) {
                color = word;
                color_set = true;
            } else {
                return;
            }
        }
        if (!width_set && !style_set && !color_set)
            return;
    }
    for (unsigned i = first; i < first + count; ++i) {
        declare(output, Property(unsigned(logical ? P::BorderInlineStartWidth : P::BorderTop) + i), width, important);
        declare(output, Property(unsigned(logical ? P::BorderInlineStartStyle : P::BorderTopStyle) + i), style, important);
        declare(output, Property(unsigned(logical ? P::BorderInlineStartColor : P::BorderTopColor) + i), color, important);
    }
}

void font(Vec<Declaration> &output, ref<str> value, bool important) {
    constexpr Property fields[] { P::Italic, P::Weight, P::Size, P::LineHeight, P::Family, P::FeatureSettings };
    if (resolution(value) != Resolution::Specified) {
        for (auto field : fields)
            declare(output, field, value, important);
        return;
    }
    auto italic = "normal"_str, weight = "normal"_str, size = ""_str, height = "normal"_str;
    bool italic_set {}, weight_set {};
    Tokenizer cursor { value };
    while (cursor.skip_space(), !cursor.end()) {
        const auto word = cursor.read_components("/"_str, true);
        if (resolution(word) != Resolution::Specified)
            return;
        if (same_keyword(word, "normal"_str))
            continue;
        if (!italic_set && lookup(word, italic_values)) {
            italic = word;
            italic_set = true;
        } else if (!weight_set && valid(P::Weight, word)) {
            weight = word;
            weight_set = true;
        } else {
            size = word;
            break;
        }
    }
    if (size->is_empty())
        return;
    cursor.skip_space();
    if (cursor.take('/')) {
        cursor.skip_space();
        height = cursor.read_components(""_str, true);
        if (resolution(height) != Resolution::Specified)
            return;
    }
    cursor.skip_space();
    auto families = cursor.view(cursor.position(), value->len());
    if (resolution(families) != Resolution::Specified)
        return;
    const ref<str> values[] { italic, weight, size, height, families, "normal"_str };
    const auto before = output.len();
    for (unsigned i {}; i < sizeof(fields) / sizeof(*fields); ++i)
        declare(output, fields[i], values[i], important);
    if (output.len() != before + usize(sizeof(fields) / sizeof(*fields)))
        output.truncate(before);
}

void flex_shorthand(Vec<Declaration> &output, ref<str> value, bool important) {
    auto grow = "1"_str, shrink = "1"_str, basis = "0%"_str;
    if (resolution(value) != Resolution::Specified) {
        grow = shrink = basis = value;
    } else if (same_keyword(value, "none"_str)) {
        grow = shrink = "0"_str;
        basis = "auto"_str;
    } else {
        bool have_basis {}, have_grow {}, have_shrink {};
        for (auto token : words(value)) {
            if (nonnegative_number(token) && !have_grow) {
                grow = token;
                have_grow = true;
            } else if (nonnegative_number(token) && !have_shrink) {
                shrink = token;
                have_shrink = true;
            } else if (!have_basis && resolution(token) == Resolution::Specified) {
                basis = token;
                have_basis = true;
            } else {
                return;
            }
        }
        if (!have_grow && !have_basis)
            return;
    }
    const auto before = output.len();
    declare(output, P::FlexGrow, grow, important);
    declare(output, P::FlexShrink, shrink, important);
    declare(output, P::FlexBasis, basis, important);
    if (output.len() != before + usize(3))
        output.truncate(before);
}

void flex_flow(Vec<Declaration> &output, ref<str> value, bool important) {
    auto direction = "row"_str, wrap = "nowrap"_str;
    if (resolution(value) != Resolution::Specified) {
        direction = wrap = value;
    } else {
        bool have_direction {}, have_wrap {};
        for (auto token : words(value)) {
            if (!have_direction && lookup(token, flex_directions)) {
                direction = token;
                have_direction = true;
            } else if (!have_wrap && lookup(token, flex_wrap)) {
                wrap = token;
                have_wrap = true;
            } else {
                return;
            }
        }
        if (!have_direction && !have_wrap)
            return;
    }
    declare(output, P::FlexDirection, direction, important);
    declare(output, P::FlexWrap, wrap, important);
}

void image_shorthand(Vec<Declaration> &output, ref<str> value, bool important, bool mask) {
    const auto &fields = mask ? mask_properties : background_properties;
    if (resolution(value) != Resolution::Specified) {
        if (!mask)
            declare(output, P::Background, value, important);
        for (const auto property : { fields.image, fields.origin, fields.clip, fields.repeat, fields.position, fields.size })
            declare(output, property, value, important);
        return;
    }
    Declaration images { .property = fields.image, .important = important, .resolved = Resolution::Specified };
    Vec<BackgroundLayer> layers;
    String origins, clips, repeats, positions, sizes;
    const auto append = [](String &values, ref<str> item) {
        if (!values.is_empty())
            values.push_str(", "_str);
        values.push_str(item);
    };
    Option<ref<str>> color;
    Tokenizer list { value };
    do {
        BackgroundLayer layer { mask ? BackgroundOrigin::BorderBox : BackgroundOrigin::PaddingBox };
        Option<ref<str>> repeat, origin, clip;
        Option<BackgroundImage> image;
        String position, size;
        Tokenizer cursor { trim(list.read_components(","_str)) };
        if (mask && !list.end())
            return;
        bool after_slash {}, scroll {};
        while (cursor.skip_space(), !cursor.end()) {
            if (cursor.take('/')) {
                if (after_slash || position.is_empty())
                    return;
                after_slash = true;
                continue;
            }
            const auto word = cursor.read_components("/"_str, true);
            if (resolution(word) != Resolution::Specified)
                return;
            if (auto mode = lookup(word, repeat_keywords)) {
                if (repeat)
                    return;
                repeat = Some(ref<str>(word));
                layer.repeat = *mode;
            } else if (!mask && same_keyword(word, "scroll"_str)) {
                if (scroll)
                    return;
                scroll = true;
            } else if (auto box = lookup(word, background_boxes)) {
                if (clip)
                    return;
                if (!origin) {
                    origin = Some(ref<str>(word));
                    layer.origin = *box;
                } else
                    clip = Some(ref<str>(word));
                layer.clip = *box;
            } else if (auto url = background_image(word)) {
                if (image)
                    return;
                image = rstd::move(url);
            } else if (!mask && !color && valid(P::Background, word)) {
                if (!list.end())
                    return;
                color = Some(ref<str>(word));
            } else {
                auto &field = after_slash ? size : position;
                if (!field.is_empty())
                    field.push_ascii(' ');
                field.push_str(word);
            }
        }
        if ((after_slash && size.is_empty()) || (!repeat && !image && !origin && !color && !scroll && position.is_empty()))
            return;
        if (!position.is_empty()) {
            auto parsed = object_position(position.as_str(), P::BackgroundPosition);
            if (!parsed)
                return;
            layer.position = *parsed;
        }
        if (after_slash) {
            auto parsed = background_size(size.as_str());
            if (!parsed)
                return;
            layer.size = *parsed;
        }
        layers.push(rstd::move(layer));
        images.images.push(rstd::move(image).unwrap_or(BackgroundImage {}));
        append(origins, origin ? *origin : mask ? "border-box"_str
                                                : "padding-box"_str);
        append(clips, clip ? *clip : origin ? *origin
                                            : "border-box"_str);
        append(repeats, repeat ? *repeat : "repeat"_str);
        append(positions, position.is_empty() ? "0% 0%"_str : position.as_str());
        append(sizes, size.is_empty() ? "auto"_str : size.as_str());
    } while (list.take(','));
    if (!list.end())
        return;
    if (!mask)
        declare(output, P::Background, color ? *color : "transparent"_str, important);
    output.push(rstd::move(images));
    const auto shared = BackgroundLayers::make(rstd::move(layers));
    const auto emit = [&](Property property, String &text) {
        output.push({ .property = property, .value = rstd::move(text), .important = important, .layers = Some(shared.clone()) });
    };
    emit(fields.origin, origins);
    emit(fields.clip, clips);
    emit(fields.repeat, repeats);
    emit(fields.position, positions);
    emit(fields.size, sizes);
}

auto grid_placement(ref<str> name) -> bool {
    return same_keyword(name, "grid-column"_str) || same_keyword(name, "grid-row"_str) || same_keyword(name, "grid-area"_str);
}

auto grid_implicit_edge(const Declaration &edge) -> bool {
    return edge.resolved != Resolution::Specified || (edge.grid_name && !edge.grid_line && !edge.grid_span);
}

auto grid_shorthand_text(usize count, auto text, auto implicit_edge) -> String {
    while (count > usize(1)) {
        const auto first = count == usize(4) ? usize(1) : usize();
        if (text(count - usize(1)) != (implicit_edge(first) ? text(first) : "auto"_str))
            break;
        --count;
    }
    String result;
    for (usize i {}; i < count; ++i) {
        if (i != usize())
            result.push_str(" / "_str);
        result.push_str(text(i));
    }
    return result;
}

void grid_shorthand(Vec<Declaration> &output, ref<str> name, ref<str> value, bool important) {
    const bool area = same_keyword(name, "grid-area"_str);
    const bool row = same_keyword(name, "grid-row"_str);
    const P properties[] { area || row ? P::GridRow : P::GridColumn,
                           area ? P::GridColumn : row ? P::GridRowEnd
                                                      : P::GridColumnEnd,
                           P::GridRowEnd,
                           P::GridColumnEnd };
    const unsigned count = area ? 4 : 2;
    const auto first = output.len();
    Tokenizer cursor(value);
    for (unsigned i {}; i < count; ++i) {
        if (!i || cursor.take('/')) {
            auto part = trim(cursor.read_components("/"_str));
            if ((i || !cursor.end()) && resolution(part) != Resolution::Specified) {
                output.truncate(first);
                return;
            }
            declare(output, properties[i], part, important);
            if (output.len() != first + usize(i + 1)) {
                output.truncate(first);
                return;
            }
        } else {
            const auto &start = output[first + usize(i == 3)];
            if (grid_implicit_edge(start))
                output.push({ .property = properties[i], .value = start.value.clone(), .important = important, .grid_name = start.grid_name.clone() });
            else
                output.push({ properties[i], String::make("auto"_str), important });
        }
    }
    if (!cursor.end())
        output.truncate(first);
}

void transition_shorthand(Vec<Declaration> &output, ref<str> value, bool important) {
    if (resolution(value) != Resolution::Specified) {
        for (auto key : { P::TransitionProperty, P::TransitionDuration, P::TransitionDelay, P::TransitionTimingFunction })
            declare(output, key, value, important);
        return;
    }
    Option<ref<str>> property, duration, delay, timing;
    for (auto item : words(value)) {
        if (!property && lookup(item, transition_properties))
            property = Some(item);
        else if (!timing && lookup(item, timing_functions))
            timing = Some(item);
        else if (auto ms = milliseconds(item); ms && !delay) {
            if (duration)
                delay = Some(item);
            else if (*ms >= 0)
                duration = Some(item);
            else
                return;
        } else
            return;
    }
    declare(output, P::TransitionProperty, property.unwrap_or("all"_str), important);
    declare(output, P::TransitionDuration, duration.unwrap_or("0s"_str), important);
    declare(output, P::TransitionDelay, delay.unwrap_or("0s"_str), important);
    declare(output, P::TransitionTimingFunction, timing.unwrap_or("ease"_str), important);
}

void assign_fixed(Vec<Declaration> &output, ref<str> name, ref<str> value, bool important) {
    if (auto property = lookup(name, properties)) {
        declare(output, *property, value, important);
    } else if (same_keyword(name, "transition"_str)) {
        transition_shorthand(output, value, important);
    } else if (grid_placement(name)) {
        grid_shorthand(output, name, value, important);
    } else if (same_keyword(name, "flex"_str)) {
        flex_shorthand(output, value, important);
    } else if (same_keyword(name, "flex-flow"_str)) {
        flex_flow(output, value, important);
    } else if (same_keyword(name, "overflow"_str)) {
        const auto list = words(value);
        if (list.is_empty() || list.len() > usize(2))
            return;
        const auto x = list[usize()], y = list[list.len() - usize(1)];
        if (valid(P::OverflowX, x) && valid(P::OverflowY, y) &&
            (list.len() == usize(1) || (resolution(x) == Resolution::Specified && resolution(y) == Resolution::Specified))) {
            declare(output, P::OverflowX, x, important);
            declare(output, P::OverflowY, y, important);
        }
    } else if (same_keyword(name, "grid-template"_str) || same_keyword(name, "grid"_str)) {
        auto rows = value, columns = value;
        if (resolution(value) == Resolution::Specified && !same_keyword(value, "none"_str)) {
            Tokenizer cursor(value);
            rows = trim(cursor.read_components("/"_str));
            if (!cursor.take('/'))
                return;
            columns = trim(cursor.read_components(""_str));
            if (!cursor.end() || resolution(rows) != Resolution::Specified || resolution(columns) != Resolution::Specified)
                return;
        }
        const auto before = output.len();
        declare(output, P::GridTemplateRows, rows, important);
        declare(output, P::GridTemplateColumns, columns, important);
        if (output.len() != before + usize(2))
            output.truncate(before);
    } else if (same_keyword(name, "gap"_str) || same_keyword(name, "grid-gap"_str)) {
        const auto list = words(value);
        if (list.is_empty() || list.len() > usize(2))
            return;
        const auto row = list[usize()], column = list[list.len() - usize(1)];
        if (list.len() != usize(1) && (resolution(row) != Resolution::Specified || resolution(column) != Resolution::Specified))
            return;
        const auto before = output.len();
        declare(output, P::RowGap, row, important);
        declare(output, P::ColumnGap, column, important);
        if (output.len() != before + usize(2))
            output.truncate(before);
    } else if (same_keyword(name, "inset"_str)) {
        edges(output, P::Top, value, important);
    } else if (same_keyword(name, "scroll-margin"_str)) {
        edges(output, P::ScrollMarginTop, value, important);
    } else if (same_keyword(name, "scroll-padding"_str)) {
        edges(output, P::ScrollPaddingTop, value, important);
    } else if (same_keyword(name, "margin"_str)) {
        edges(output, P::MarginTop, value, important);
    } else if (same_keyword(name, "padding"_str)) {
        edges(output, P::PaddingTop, value, important);
    } else if (same_keyword(name, "margin-inline"_str) || same_keyword(name, "padding-inline"_str) ||
               same_keyword(name, "margin-block"_str) || same_keyword(name, "padding-block"_str)) {
        const auto list = words(value);
        if (list.is_empty() || list.len() > usize(2))
            return;
        const auto start = list[usize()], end = list[list.len() - usize(1)];
        if (list.len() > usize(1) && (resolution(start) != Resolution::Specified || resolution(end) != Resolution::Specified))
            return;
        const auto property = same_keyword(name, "margin-inline"_str) ? P::MarginInlineStart : same_keyword(name, "margin-block"_str) ? P::MarginBlockStart
                                                                                           : same_keyword(name, "padding-inline"_str) ? P::PaddingInlineStart
                                                                                                                                      : P::PaddingBlockStart;
        const auto before = output.len();
        declare(output, property, start, important);
        declare(output, Property(unsigned(property) + 1), end, important);
        if (output.len() != before + usize(2))
            output.truncate(before);
    } else if (same_keyword(name, "border-width"_str)) {
        edges(output, P::BorderTop, value, important);
    } else if (same_keyword(name, "border-style"_str)) {
        edges(output, P::BorderTopStyle, value, important);
    } else if (same_keyword(name, "border-color"_str)) {
        edges(output, P::BorderTopColor, value, important);
    } else if (same_keyword(name, "border"_str)) {
        border(output, value, important, 0, 4);
    } else if (same_keyword(name, "border-inline"_str) || same_keyword(name, "border-block"_str)) {
        border(output, value, important, same_keyword(name, "border-inline"_str) ? 0 : 2, 2, true);
    } else if (same_keyword(name, "border-inline-start"_str) || same_keyword(name, "border-inline-end"_str)) {
        border(output, value, important, same_keyword(name, "border-inline-start"_str) ? 0 : 1, 1, true);
    } else if (same_keyword(name, "border-block-start"_str) || same_keyword(name, "border-block-end"_str)) {
        border(output, value, important, same_keyword(name, "border-block-start"_str) ? 2 : 3, 1, true);
    } else if (same_keyword(name, "border-top"_str)) {
        border(output, value, important, 0, 1);
    } else if (same_keyword(name, "border-right"_str)) {
        border(output, value, important, 1, 1);
    } else if (same_keyword(name, "border-bottom"_str)) {
        border(output, value, important, 2, 1);
    } else if (same_keyword(name, "border-left"_str)) {
        border(output, value, important, 3, 1);
    } else if (same_keyword(name, "outline"_str)) {
        declare(output, P::OutlineStyle, value, important);
    } else if (same_keyword(name, "background"_str)) {
        image_shorthand(output, value, important, false);
    } else if (same_keyword(name, "mask"_str) || same_keyword(name, "-webkit-mask"_str)) {
        image_shorthand(output, value, important, true);
    } else if (same_keyword(name, "list-style"_str)) {
        for (auto word : words(value))
            if (valid(P::ListStyle, word))
                declare(output, P::ListStyle, word, important);
    } else if (same_keyword(name, "font"_str)) {
        font(output, value, important);
    }
}

auto custom_name(ref<str> name) -> bool {
    return name->len() > usize(2) && name->starts_with("--"_str);
}

struct VariableUse {
    usize start;
    bool environment;
};

auto next_variable(Tokenizer &cursor) -> Option<VariableUse> {
    while (!cursor.end()) {
        if (cursor.peek() == '"' || cursor.peek() == '\'') {
            cursor.quoted();
        } else if (cursor.starts_identifier()) {
            const auto start = cursor.position();
            auto word = cursor.identifier();
            if (word && cursor.take('(')) {
                const bool environment = same_keyword(word->as_str(), "env"_str);
                if (environment || same_keyword(word->as_str(), "var"_str))
                    return Some(VariableUse { start, environment });
            }
            if (cursor.position() == start)
                cursor.advance();
        } else {
            cursor.advance();
        }
    }
    return None();
}

auto environment_value(ref<str> name) -> Option<ref<str>> {
    // The layout viewport currently has no cutouts or occluded edges.
    const ref<str> insets[] { "safe-area-inset-top"_str, "safe-area-inset-right"_str, "safe-area-inset-bottom"_str, "safe-area-inset-left"_str, "safe-area-max-inset-top"_str, "safe-area-max-inset-right"_str, "safe-area-max-inset-bottom"_str, "safe-area-max-inset-left"_str };
    for (auto inset : insets)
        if (name == inset)
            return Some("0px"_str);
    return None();
}

void assign(Vec<Declaration> &output, ref<str> name, ref<str> value, bool important) {
    if (custom_name(name)) {
        output.push({ .property = P::Custom, .value = String::make(value), .important = important, .name = String::make(name) });
        return;
    }
    Tokenizer cursor { value };
    if (!value->contains("("_str) || !next_variable(cursor)) {
        assign_fixed(output, name, value, important);
        return;
    }
    // A shorthand competes in the cascade before its variables are substituted.
    const auto first = output.len();
    assign_fixed(output, name, "initial"_str, important);
    for (auto i = first; i < output.len(); ++i) {
        output[i].name = String::make(name);
        output[i].value = String::make(value);
        output[i].resolved = Resolution::Specified;
    }
}

auto property_declarations(ref<str> name, ref<str> value, bool important) -> Vec<Declaration> {
    Vec<Declaration> result;
    const auto normalized = css::without_comments(value);
    Tokenizer cursor { normalized ? normalized->as_str() : value };
    const auto specified = trim(cursor.read_components(";!{}"_str));
    if (cursor.end() && (!specified->is_empty() || custom_name(name)))
        assign(result, name, specified, important);
    return result;
}

auto feature_condition(Tokenizer &cursor, unsigned depth, bool allow_declaration) -> Option<bool> {
    if (depth > 32)
        return None();
    cursor.skip_space();
    const auto start = cursor.checkpoint();
    auto name = cursor.identifier();
    const bool spaced = cursor.skip_space();
    if (allow_declaration && name && cursor.take(':'))
        return Some(!property_declarations(name->as_str(), cursor.read_components(""_str), false).is_empty());
    const bool negate = name && same_keyword(name->as_str(), "not"_str) && spaced;
    if (!negate)
        cursor.rewind(start);
    Option<bool> result, conjunction;
    for (;;) {
        cursor.skip_space();
        const auto fn = cursor.identifier();
        if (!cursor.take('('))
            return None();
        Tokenizer contents { trim(cursor.read_components(")"_str)) };
        if (!cursor.take(')'))
            return None();
        bool supported {};
        if (!fn)
            supported = feature_condition(contents, depth + 1, true).unwrap_or(false);
        else if (same_keyword(fn->as_str(), "selector"_str))
            supported = parse_selector(contents, 0, false, false, true).is_some() && contents.end();
        if (!result)
            result = Some(negate ? !supported : supported);
        else
            *result = *conjunction ? *result && supported : *result || supported;
        cursor.skip_space();
        if (cursor.end())
            return result;
        const auto op = cursor.identifier();
        if (negate || !op || !cursor.skip_space())
            return None();
        const bool and_op = same_keyword(op->as_str(), "and"_str);
        if ((!and_op && !same_keyword(op->as_str(), "or"_str)) || (conjunction && *conjunction != and_op))
            return None();
        conjunction = Some(bool(and_op));
    }
}

auto declarations(Tokenizer &cursor, bool in_rule) -> Vec<Declaration> {
    const auto end = in_rule ? ";}"_str : ";"_str;
    const auto value_end = in_rule ? ";!}"_str : ";!"_str;
    Vec<Declaration> result;
    while (cursor.skip_space(), !cursor.end()) {
        if (in_rule && cursor.take('}'))
            break;
        if (cursor.take(';'))
            continue;

        auto name = cursor.identifier();
        cursor.skip_space();
        if (!name || !cursor.take(':')) {
            cursor.read_components(end);
            cursor.take(';');
            continue;
        }

        const auto value = trim(cursor.read_components(value_end));
        const bool important = cursor.take('!');
        if (important) {
            cursor.skip_space();
            const auto keyword = cursor.identifier();
            cursor.skip_space();
            const bool terminated = cursor.end() || cursor.peek() == ';' || (in_rule && cursor.peek() == '}');
            if (!keyword || !same_keyword(keyword->as_str(), "important"_str) || !terminated) {
                cursor.read_components(end);
                cursor.take(';');
                continue;
            }
        }
        cursor.take(';');
        assign(result, name->as_str(), value, important);
    }
    return result;
}

auto inline_declarations(ref<str> source) -> Vec<Declaration> {
    const auto normalized = css::without_comments(source);
    Tokenizer cursor { normalized ? normalized->as_str() : source };
    return declarations(cursor, false);
}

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

auto media_width(Tokenizer &cursor, MediaQuery &query, const Option<String> &feature) -> bool {
    const auto dimension = [&]() -> Option<Scalar> {
        const auto value = length(trim(cursor.read_components("<>=)"_str)));
        if (!value || value->unit == LengthUnit::Percent || value->unit == LengthUnit::Vh ||
            value->unit == LengthUnit::Vw || value->unit == LengthUnit::Auto || value->is_intrinsic())
            return None();
        return Some(Scalar(computed_length(*value, 16, 16).value));
    };
    const auto constrain = [&](Scalar value, bool lower, bool strict) {
        auto &limit = lower ? query.minimum : query.maximum;
        auto &excluded = lower ? query.exclude_minimum : query.exclude_maximum;
        if (lower ? value > limit : value < limit) {
            limit = value;
            excluded = strict;
        } else if (value == limit) {
            excluded |= strict;
        }
        query.conditional = true;
    };
    const auto comparison = [&]() -> char {
        for (auto op : { '<', '>', '=' })
            if (cursor.take(op))
                return op;
        return 0;
    };
    const auto apply = [&](Scalar value, char op, bool inclusive, bool reversed) {
        if (op == '=' || (op == '>') != reversed)
            constrain(value, true, !inclusive);
        if (op == '=' || (op == '<') != reversed)
            constrain(value, false, !inclusive);
    };
    char left {};
    if (!feature) {
        auto value = dimension();
        left = comparison();
        if (!value || !left)
            return false;
        const bool inclusive = left == '=' || cursor.take('=');
        cursor.skip_space();
        auto name = cursor.identifier();
        if (!name || !same_keyword(name->as_str(), "width"_str))
            return false;
        apply(*value, left, inclusive, true);
        cursor.skip_space();
        if (cursor.peek() == ')')
            return true;
    } else if (cursor.take(':')) {
        const auto name = feature->as_str();
        auto value = dimension();
        if (!value)
            return false;
        if (same_keyword(name, "min-width"_str))
            constrain(*value, true, false);
        else if (same_keyword(name, "max-width"_str))
            constrain(*value, false, false);
        else if (same_keyword(name, "width"_str))
            apply(*value, '=', true, false);
        else
            return false;
        return true;
    } else if (!same_keyword(feature->as_str(), "width"_str)) {
        return false;
    } else if (cursor.peek() == ')') {
        constrain(0., true, true);
        return true;
    }
    const auto op = comparison();
    if (!op || (left && (left != op || left == '=')))
        return false;
    const bool inclusive = op == '=' || cursor.take('=');
    auto value = dimension();
    if (!value)
        return false;
    apply(*value, op, inclusive, false);
    return true;
}

auto media_conditions(Tokenizer &cursor, MediaQuery query) -> Option<MediaQuery> {
    cursor.skip_space();
    if (auto type = cursor.identifier()) {
        const bool negate = same_keyword(type->as_str(), "not"_str);
        if (negate || same_keyword(type->as_str(), "only"_str)) {
            cursor.skip_space();
            type = cursor.identifier();
            if (!type)
                return None();
        }
        const bool screen = same_keyword(type->as_str(), "all"_str) || same_keyword(type->as_str(), "screen"_str);
        if (screen == negate)
            return None();
        cursor.skip_space();
        if (cursor.end())
            return Some(query);
        auto op = cursor.identifier();
        if (!op || !same_keyword(op->as_str(), "and"_str))
            return None();
        cursor.skip_space();
    }
    for (;;) {
        if (!cursor.take('('))
            return None();
        cursor.skip_space();
        const auto feature = cursor.identifier();
        cursor.skip_space();
        if (feature && same_keyword(feature->as_str(), "prefers-color-scheme"_str)) {
            if (cursor.take(':')) {
                cursor.skip_space();
                const auto scheme = cursor.identifier();
                if (scheme && same_keyword(scheme->as_str(), "light"_str))
                    query.dark = false;
                else if (scheme && same_keyword(scheme->as_str(), "dark"_str))
                    query.light = false;
                else
                    return None();
                cursor.skip_space();
            }
        } else if (!media_width(cursor, query, feature)) {
            return None();
        }
        if (!cursor.take(')'))
            return None();
        cursor.skip_space();
        if (cursor.end())
            return Some(query);
        auto op = cursor.identifier();
        if (!op || !same_keyword(op->as_str(), "and"_str))
            return None();
        cursor.skip_space();
    }
}

struct SelectorList {
    Vec<Selector> selectors;
    String text;
};

struct Rule {
    SelectorList prelude;
    Vec<Declaration> declarations;
    MediaQuery query;
};
struct SheetRule {
    StyleSheet::RuleType type;
    usize style_index {};
    usize count {};
    Option<rstd::sync::Arc<Rule>> inserted;
    Option<rstd::sync::Arc<SelectorList>> edited;

    auto rule(slice<Rule> source, usize offset = {}) const -> const Rule & {
        return inserted ? **inserted : source[style_index + offset];
    }
    auto prelude(const Rule &rule) const -> const SelectorList & {
        return edited ? **edited : rule.prelude;
    }
};

auto read_import(Vec<String> &imports, ref<str> prelude) -> bool {
    Tokenizer cursor { prelude };
    if (!cursor.take('@'))
        return false;
    const auto name = cursor.identifier();
    if (!name)
        return false;
    if (!same_keyword(name->as_str(), "import"_str))
        return same_keyword(name->as_str(), "charset"_str) || same_keyword(name->as_str(), "layer"_str);
    cursor.skip_space();
    auto source = cursor.peek() == '"' || cursor.peek() == '\'' ? cursor.quoted() : url(cursor);
    cursor.skip_space();
    if (source && !source->is_empty() && cursor.end())
        imports.push(rstd::move(source).unwrap());
    return true;
}

auto font_sources(ref<str> value) -> Option<Vec<String>> {
    Tokenizer list { value };
    Vec<String> sources;
    bool local {};
    do {
        Tokenizer entry { trim(list.read_components(","_str)) };
        const auto start = entry.checkpoint();
        if (auto fn = entry.identifier(); fn && same_keyword(fn->as_str(), "local"_str) && entry.take('(')) {
            auto name = family_name(trim(entry.read_components(")"_str)));
            if (name && entry.take(')') && entry.end())
                local = true;
            continue;
        }
        entry.rewind(start);
        auto source = url(entry);
        if (!source || source->is_empty())
            continue;
        entry.skip_space();
        if (!entry.end()) {
            auto fn = entry.identifier();
            if (!fn || !same_keyword(fn->as_str(), "format"_str) || !entry.take('('))
                continue;
            entry.skip_space();
            auto format = entry.peek() == '"' || entry.peek() == '\'' ? entry.quoted() : entry.identifier();
            entry.skip_space();
            if (!format || !entry.take(')') || !entry.end())
                continue;
            bool supported {};
            for (auto known : { "woff"_str, "woff2"_str, "opentype"_str, "truetype"_str, "woff-variations"_str, "woff2-variations"_str, "opentype-variations"_str, "truetype-variations"_str })
                supported |= same_keyword(format->as_str(), known);
            if (!supported)
                continue;
        }
        sources.push(source.unwrap());
    } while (list.take(','));
    if (sources.is_empty() && !local)
        return None();
    return Some(rstd::move(sources));
}

auto read_font_face(ref<str> content, MediaQuery media) -> Option<FontFace> {
    FontFace face { .media = media };
    Tokenizer cursor { content };
    while (cursor.skip_space(), !cursor.end()) {
        auto name = cursor.identifier();
        cursor.skip_space();
        if (!name || !cursor.take(':')) {
            cursor.read_components(";"_str);
            cursor.take(';');
            continue;
        }
        const auto value = trim(cursor.read_components(";"_str));
        cursor.take(';');
        if (same_keyword(name->as_str(), "font-family"_str)) {
            if (auto parsed = family_name(value))
                face.descriptor.family = parsed.unwrap();
        } else if (same_keyword(name->as_str(), "src"_str)) {
            auto sources = font_sources(value);
            if (sources)
                face.sources = sources.unwrap();
        } else if (same_keyword(name->as_str(), "font-weight"_str)) {
            if (same_keyword(value, "bold"_str))
                face.descriptor.weight = 700;
            else if (same_keyword(value, "normal"_str))
                face.descriptor.weight = 400;
            else if (auto weight = sequential_weight(value))
                face.descriptor.weight = *weight;
        } else if (same_keyword(name->as_str(), "font-style"_str)) {
            if (same_keyword(value, "normal"_str))
                face.descriptor.italic = false;
            else if (same_keyword(value, "italic"_str) || same_keyword(value, "oblique"_str))
                face.descriptor.italic = true;
        }
    }
    if (face.descriptor.family.is_empty() || face.sources.is_empty())
        return None();
    return Some(rstd::move(face));
}

auto read_style_rule(Tokenizer &cursor, ref<str> prelude, MediaQuery query) -> Option<Rule> {
    auto selectors = parse_selector_list(prelude);
    if (selectors.is_empty()) {
        cursor.read_components("}"_str);
        cursor.take('}');
        return None();
    }
    return Some(Rule { { rstd::move(selectors), String::make(trim(prelude)) }, declarations(cursor, true), query });
}

void read_rules(Vec<Rule> &rules, Vec<FontFace> &faces, ref<str> source, MediaQuery query, unsigned depth,
                Vec<SheetRule> *order = nullptr, Vec<String> *imports = nullptr) {
    Tokenizer cursor { source };
    while (cursor.skip_space(), !cursor.end()) {
        const auto prelude = cursor.read_components("{;}"_str);
        if (!cursor.take('{')) {
            if (imports) {
                const auto before = imports->len();
                if (cursor.peek() == '}' || !read_import(*imports, prelude))
                    imports = nullptr;
                else if (order && imports->len() != before)
                    order->push({ StyleSheet::RuleType::Import });
            }
            cursor.advance();
            continue;
        }

        imports = nullptr;
        if (!prelude->is_empty() && byte_at(prelude, {}) == '@') {
            const auto content = cursor.read_components("}"_str);
            cursor.take('}');
            Tokenizer condition { prelude };
            condition.take('@');
            auto name = condition.identifier();
            if (depth < 16 && name && same_keyword(name->as_str(), "media"_str)) {
                if (auto nested = media_conditions(condition, query)) {
                    const auto first = rules.len();
                    read_rules(rules, faces, content, *nested, depth + 1);
                    if (order)
                        order->push({ StyleSheet::RuleType::Media, first, rules.len() - first });
                }
            } else if (depth < 16 && name && same_keyword(name->as_str(), "supports"_str)) {
                if (auto supported = feature_condition(condition, 0, false)) {
                    const auto first = rules.len();
                    if (*supported)
                        read_rules(rules, faces, content, query, depth + 1);
                    if (order)
                        order->push({ StyleSheet::RuleType::Supports, first, rules.len() - first });
                }
            } else if (name && same_keyword(name->as_str(), "font-face"_str)) {
                condition.skip_space();
                if (condition.end())
                    if (auto face = read_font_face(content, query)) {
                        if (order)
                            order->push({ StyleSheet::RuleType::FontFace });
                        faces.push(face.unwrap());
                    }
            }
            continue;
        }
        if (auto rule = read_style_rule(cursor, prelude, query)) {
            if (order)
                order->push({ StyleSheet::RuleType::Style, rules.len(), usize(1) });
            rules.push(rstd::move(rule).unwrap());
        }
    }
}

auto parse_rules(ref<str> source, Vec<String> &imports, Vec<FontFace> &faces, Vec<SheetRule> &order) -> Vec<Rule> {
    const auto normalized = css::without_comments(source);
    Vec<Rule> rules;
    read_rules(rules, faces, normalized ? normalized->as_str() : source, {}, 0, &order, &imports);
    return rules;
}

struct Winner {
    const Declaration *declaration {};
    Specificity weight;
    unsigned rank {};
    bool in_line {};
    usize order {};
    unsigned position {};

    auto outranks(const Winner &other) const -> bool {
        return !other.declaration || (rank != other.rank ? rank > other.rank : in_line != other.in_line ? in_line
                                                                           : weight != other.weight     ? weight > other.weight
                                                                           : order != other.order       ? order > other.order
                                                                                                        : position >= other.position);
    }
    auto specified() const -> bool { return declaration && declaration->resolved == Resolution::Specified; }
    auto value() const -> ref<str> { return specified() ? declaration->value.as_str() : ""_str; }
};

struct Winners {
    Winner element[property_count];
    Vec<Winner> variables;

    auto target(const Declaration &declaration) -> Winner * {
        if (declaration.property != P::Custom)
            return &element[static_cast<unsigned>(declaration.property)];
        for (auto &winner : variables)
            if (winner.declaration->name == declaration.name)
                return &winner;
        variables.push({});
        return &variables[variables.len() - usize(1)];
    }
};

struct Cascade : Winners {
    Option<Box<Winners>> parts[unsigned(PseudoElement::None)];
};

void offer(Cascade &cascade, const Vec<Declaration> &declarations, unsigned origin, Specificity weight = {},
           bool in_line = false, usize order = {}, PseudoElement pseudo = PseudoElement::None) {
    Winners *winners = &cascade;
    if (pseudo != PseudoElement::None) {
        auto &slot = cascade.parts[unsigned(pseudo)];
        if (!slot)
            slot = Some(Box<Winners>::make());
        winners = &**slot;
    }
    unsigned position {};
    for (const auto &declaration : declarations) {
        auto *target = winners->target(declaration);
        auto &winner = *target;
        const unsigned rank = origin == 0 && declaration.important ? 6
                              : origin == 2                        ? (declaration.important ? 4 : 3)
                              : origin == 3                        ? (declaration.important ? 5 : 2)
                                                                   : origin;
        const Winner candidate { &declaration, weight, rank, in_line, order, position++ };
        if (candidate.outranks(winner))
            winner = candidate;
    }
}

struct LineHeight {
    // A negative factor denotes a fixed line height.
    Scalar line_factor { -1 };
};

auto border_index(Property property) -> unsigned {
    return static_cast<unsigned>(property) - static_cast<unsigned>(P::BorderTopStyle);
}

auto resolved_color(ref<str> text, Color inherited_color, Color current_color, bool foreground = false) -> Option<Color> {
    auto convert = [](Color source) {
        return licolor::css::Color { licolor::css::Space::Srgb,
                                     { f64(source.red / 255.0), f64(source.green / 255.0), f64(source.blue / 255.0) },
                                     f64(source.alpha / 255.0) };
    };
    auto parsed = licolor::css::parse_color(text);
    if (parsed.is_err())
        return None();
    auto value = licolor::css::resolve(parsed.unwrap(), { .current_color = Some(convert(current_color)), .inherited_color = Some(convert(inherited_color)), .for_color_property = foreground });
    if (value.is_err())
        return None();
    auto srgb = licolor::css::convert(value.unwrap(), licolor::css::Space::Srgb);
    auto byte = [](f64 channel) -> unsigned char {
        const auto scalar = channel.to_primitive();
        if (!__builtin_isfinite(scalar) || scalar <= 0)
            return 0;
        if (scalar >= 1)
            return 255;
        return static_cast<unsigned char>(scalar * 255 + .5);
    };
    return Some(Color { byte(srgb.channels[0]), byte(srgb.channels[1]), byte(srgb.channels[2]), byte(srgb.alpha) });
}

auto mask_layer(ComputedStyle &style) -> MaskLayer & {
    if (!style.mask)
        style.mask = Some(Box<MaskLayer>::make());
    return **style.mask;
}

auto scroll_edge(auto &spacing, Property property) -> auto & {
    auto &edges = property >= P::ScrollPaddingTop ? spacing.padding : spacing.margin;
    constexpr Length Edges::*sides[] { &Edges::top, &Edges::right, &Edges::bottom, &Edges::left };
    return edges.*sides[(unsigned(property) - unsigned(P::ScrollMarginTop)) % 4];
}

auto scroll_length(ComputedStyle &style, Property property) -> Length & {
    if (!style.scroll_spacing)
        style.scroll_spacing = Some(Box<ScrollSpacing>::make());
    return scroll_edge(**style.scroll_spacing, property);
}

void copy_property(Property property, ComputedStyle &style, LineHeight &metadata, const ComputedStyle &other,
                   const LineHeight &other_metadata) {
    switch (property) {
    case P::Display:
        style.display = other.display;
        break;
    case P::BorderCollapse:
        style.border_collapse = other.border_collapse;
        break;
    case P::TableLayout:
        style.fixed_table = other.fixed_table;
        break;
    case P::BorderSpacing:
        style.border_spacing = other.border_spacing;
        break;
    case P::BoxSizing:
        style.border_box = other.border_box;
        break;
    case P::Visibility:
        style.visibility = other.visibility;
        break;
    case P::PointerEvents:
        style.pointer_events = other.pointer_events;
        break;
    case P::Position:
        style.position = other.position;
        break;
    case P::Float:
        style.floating = other.floating;
        break;
    case P::MinWidth:
        style.min_width = other.min_width;
        break;
    case P::MinHeight:
        style.min_height = other.min_height;
        break;
    case P::Top:
        style.inset.top = other.inset.top;
        break;
    case P::Right:
        style.inset.right = other.inset.right;
        break;
    case P::Bottom:
        style.inset.bottom = other.inset.bottom;
        break;
    case P::Left:
        style.inset.left = other.inset.left;
        break;
    case P::Order:
        style.order = other.order;
        break;
    case P::ZIndex:
        style.z_index = other.z_index;
        style.z_auto = other.z_auto;
        break;
    case P::OverflowX:
        style.overflow_x = other.overflow_x;
        break;
    case P::OverflowY:
        style.overflow_y = other.overflow_y;
        break;
    case P::TextOverflow:
        style.text_overflow = other.text_overflow;
        break;
    case P::Transform:
        style.transformed = other.transformed;
        style.translate_x = other.translate_x;
        style.translate_y = other.translate_y;
        style.scale = other.scale;
        break;
    case P::TransformOrigin:
        style.transform_origin_x = other.transform_origin_x;
        style.transform_origin_y = other.transform_origin_y;
        break;
    case P::Opacity:
        style.opacity = other.opacity;
        break;
    case P::TransitionDelay:
        style.transition.delay_ms = other.transition.delay_ms;
        break;
    case P::TransitionDuration:
        style.transition.duration_ms = other.transition.duration_ms;
        break;
    case P::TransitionTimingFunction:
        style.transition.timing = other.transition.timing;
        break;
    case P::TransitionProperty:
        style.transition.property = other.transition.property;
        break;
    case P::FlexDirection:
        style.flex.direction = other.flex.direction;
        break;
    case P::FlexWrap:
        style.flex.wrap = other.flex.wrap;
        style.flex.wrap_reverse = other.flex.wrap_reverse;
        break;
    case P::FlexGrow:
        style.flex.grow = other.flex.grow;
        break;
    case P::FlexShrink:
        style.flex.shrink = other.flex.shrink;
        break;
    case P::FlexBasis:
        style.flex.basis = other.flex.basis;
        style.flex.content_basis = other.flex.content_basis;
        break;
    case P::GridRow:
        style.grid.row = other.grid.row;
        style.grid.row_name = other.grid.row_name.clone();
        style.grid.row_start_span = other.grid.row_start_span;
        break;
    case P::GridRowEnd:
        style.grid.row_end = other.grid.row_end;
        style.grid.row_end_name = other.grid.row_end_name.clone();
        style.grid.row_end_span = other.grid.row_end_span;
        break;
    case P::GridColumn:
        style.grid.column = other.grid.column;
        style.grid.column_name = other.grid.column_name.clone();
        style.grid.column_start_span = other.grid.column_start_span;
        break;
    case P::GridColumnEnd:
        style.grid.column_end = other.grid.column_end;
        style.grid.column_end_name = other.grid.column_end_name.clone();
        style.grid.column_end_span = other.grid.column_end_span;
        break;
    case P::GridAutoRows:
        style.grid.auto_rows = other.grid.auto_rows.clone();
        break;
    case P::GridTemplateRows:
        style.grid.rows = other.grid.rows.clone();
        style.grid.row_repeat = other.grid.row_repeat;
        style.grid.row_lines = other.grid.row_lines.clone();
        break;
    case P::GridTemplateColumns:
        style.grid.columns = other.grid.columns.clone();
        style.grid.column_repeat = other.grid.column_repeat;
        style.grid.column_lines = other.grid.column_lines.clone();
        break;
    case P::AlignContent:
        style.flex.align_content = other.flex.align_content;
        break;
    case P::JustifyContent:
        style.flex.justify = other.flex.justify;
        break;
    case P::AlignSelf:
        style.flex.align_self = other.flex.align_self;
        break;
    case P::AlignItems:
        style.flex.align = other.flex.align;
        break;
    case P::RowGap:
        style.flex.row_gap = other.flex.row_gap;
        break;
    case P::ColumnGap:
        style.flex.column_gap = other.flex.column_gap;
        break;
    case P::Color:
        style.color = other.color;
        break;
    case P::Fill:
        style.fill = other.fill;
        break;
    case P::Stroke:
        style.stroke = other.stroke;
        break;
    case P::PathData:
        style.svg_path = other.svg_path.clone();
        break;
    case P::Background:
        style.background = other.background;
        break;
    case P::BorderTopColor:
    case P::BorderRightColor:
    case P::BorderBottomColor:
    case P::BorderLeftColor: {
        const auto side = unsigned(property) - unsigned(P::BorderTopColor);
        style.border_side_colors[side] = Some(other.border_color_at(side));
        break;
    }
    case P::BorderRadius:
        style.border_radius = other.border_radius;
        break;
    case P::BackdropFilter:
        style.backdrop_blur = other.backdrop_blur;
        break;
    case P::BoxShadow:
        style.box_shadows = other.box_shadows.clone();
        break;
    case P::TextShadow:
        style.text_shadows = other.text_shadows.clone();
        break;
    case P::Width:
        style.width = other.width;
        break;
    case P::Height:
        style.height = other.height;
        break;
    case P::MaxWidth:
        style.max_width = other.max_width.clone();
        break;
    case P::MaxHeight:
        style.max_height = other.max_height.clone();
        break;
    case P::AspectRatio:
        style.aspect_ratio = other.aspect_ratio;
        style.aspect_ratio_fallback = other.aspect_ratio_fallback;
        break;
    case P::ObjectFit:
        style.object_fit = other.object_fit;
        break;
    case P::ObjectPosition:
        style.object_position = other.object_position;
        break;
    case P::ImageRendering:
        style.image_rendering = other.image_rendering;
        break;
    case P::Contain:
        style.contained = other.contained;
        break;
    case P::OutlineStyle:
        style.focus_outline = other.focus_outline;
        break;
    case P::BackgroundOrigin:
        style.background_origins = other.background_origins.clone();
        break;
    case P::BackgroundClip:
        style.background_clips = other.background_clips.clone();
        break;
    case P::BackgroundImage:
        style.background_images = copy_images(other.background_images.as_slice());
        break;
    case P::BackgroundPosition:
        style.background_positions.clear();
        for (const auto &value : other.background_positions)
            style.background_positions.push(ObjectPosition(value));
        break;
    case P::BackgroundSize:
        style.background_sizes.clear();
        for (const auto &value : other.background_sizes)
            style.background_sizes.push(BackgroundSize(value));
        break;
    case P::BackgroundRepeat:
        style.background_repeats = other.background_repeats.clone();
        break;
    case P::MaskImage:
        if (other.mask)
            mask_layer(style).image = (*other.mask)->image.clone();
        break;
    case P::MaskOrigin:
        if (other.mask)
            mask_layer(style).geometry.origin = (*other.mask)->geometry.origin;
        break;
    case P::MaskClip:
        if (other.mask)
            mask_layer(style).geometry.clip = (*other.mask)->geometry.clip;
        break;
    case P::MaskRepeat:
        if (other.mask)
            mask_layer(style).geometry.repeat = (*other.mask)->geometry.repeat;
        break;
    case P::MaskPosition:
        if (other.mask)
            mask_layer(style).geometry.position = (*other.mask)->geometry.position;
        break;
    case P::MaskSize:
        if (other.mask)
            mask_layer(style).geometry.size = (*other.mask)->geometry.size;
        break;
    case P::Indent:
        style.text_indent = other.text_indent;
        break;
    case P::ScrollMarginTop:
    case P::ScrollMarginRight:
    case P::ScrollMarginBottom:
    case P::ScrollMarginLeft:
    case P::ScrollPaddingTop:
    case P::ScrollPaddingRight:
    case P::ScrollPaddingBottom:
    case P::ScrollPaddingLeft:
        scroll_length(style, property) = scroll_edge(other.scroll_edges(), property);
        break;
    case P::MarginTop:
        style.margin.top = other.margin.top;
        break;
    case P::MarginRight:
        style.margin.right = other.margin.right;
        break;
    case P::MarginBottom:
        style.margin.bottom = other.margin.bottom;
        break;
    case P::MarginLeft:
        style.margin.left = other.margin.left;
        break;
    case P::PaddingTop:
        style.padding.top = other.padding.top;
        break;
    case P::PaddingRight:
        style.padding.right = other.padding.right;
        break;
    case P::PaddingBottom:
        style.padding.bottom = other.padding.bottom;
        break;
    case P::PaddingLeft:
        style.padding.left = other.padding.left;
        break;
    case P::BorderTop:
        style.border_width.top = other.border_width.top;
        break;
    case P::BorderRight:
        style.border_width.right = other.border_width.right;
        break;
    case P::BorderBottom:
        style.border_width.bottom = other.border_width.bottom;
        break;
    case P::BorderLeft:
        style.border_width.left = other.border_width.left;
        break;
    case P::BorderTopStyle:
    case P::BorderRightStyle:
    case P::BorderBottomStyle:
    case P::BorderLeftStyle:
        style.border_style[border_index(property)] = other.border_style[border_index(property)];
        break;
    case P::FeatureSettings:
        style.font_features = other.font_features.clone();
        break;
    case P::Family:
        style.font_family = other.font_family.clone();
        style.font_fallbacks = other.font_fallbacks.clone();
        break;
    case P::Size:
        style.font_size = other.font_size;
        break;
    case P::Weight:
        style.font_weight = other.font_weight;
        break;
    case P::Italic:
        style.italic = other.italic;
        style.oblique = other.oblique;
        style.oblique_angle = other.oblique_angle;
        break;
    case P::LetterSpacing:
        style.letter_spacing = other.letter_spacing;
        break;
    case P::LineHeight:
        metadata.line_factor = other_metadata.line_factor;
        style.normal_line_height = other.normal_line_height;
        style.line_height = metadata.line_factor < 0 ? other.line_height : metadata.line_factor * style.font_size;
        break;
    case P::OverflowWrap:
        style.overflow_wrap = other.overflow_wrap;
        break;
    case P::WhiteSpace:
        style.white_space = other.white_space;
        break;
    case P::Align:
        style.text_align = other.text_align;
        break;
    case P::WritingMode:
        style.writing_mode = other.writing_mode;
        break;
    case P::Direction:
        style.direction = other.direction;
        break;
    case P::VerticalAlign:
        style.vertical_align = other.vertical_align;
        style.vertical_shift = other.vertical_shift;
        break;
    case P::Decoration:
        style.underline = other.underline;
        style.strike = other.strike;
        break;
    case P::ListStyle:
        style.list_style = other.list_style;
        break;
    case P::Clear:
        style.clear = other.clear;
        break;
    case P::Content:
    default:
        break;
    }
}

void set_property(Property property, ComputedStyle &style, LineHeight &metadata, const Declaration &declaration,
                  const ComputedStyle &parent, Scalar root_em, Size viewport = {}) {
    const auto value = declaration.value.as_str();
    const auto em_size = property == P::Size ? parent.font_size : style.font_size;
    auto dimension = [&] {
        if (!declaration.terms.is_empty()) {
            auto result = computed_sum(declaration.terms.as_slice(), em_size, root_em, viewport);
            const bool signed_length = (property >= P::MarginTop && property <= P::MarginLeft) ||
                                       (property >= P::ScrollMarginTop && property <= P::ScrollMarginLeft) ||
                                       (property >= P::Top && property <= P::Left) || property == P::Indent ||
                                       property == P::LetterSpacing;
            if (!signed_length && result.unit == LengthUnit::Px)
                result.value = rstd::cmp::max(0., result.value);
            return result;
        }
        return computed_length(length(value, true).unwrap(), em_size, root_em, viewport);
    };
    auto font_length = [&] {
        return rstd::cmp::max(0., dimension().used(em_size, em_size));
    };
    auto border_width = [&] {
        return computed_length(as_border_width(value).unwrap(), style.font_size, root_em, viewport);
    };
    auto computed_position = [&](ObjectPosition position) {
        position.x.offset = computed_length(position.x.offset, style.font_size, root_em, viewport);
        position.y.offset = computed_length(position.y.offset, style.font_size, root_em, viewport);
        return position;
    };
    auto computed_size = [&](BackgroundSize size) {
        size.width = computed_length(size.width, style.font_size, root_em, viewport);
        size.height = computed_length(size.height, style.font_size, root_em, viewport);
        return size;
    };
    switch (property) {
    case P::Display:
        style.display = lookup(value, displays).unwrap();
        break;
    case P::BorderCollapse:
        style.border_collapse = lookup(value, border_collapse).unwrap();
        break;
    case P::TableLayout:
        style.fixed_table = lookup(value, table_layout).unwrap();
        break;
    case P::BorderSpacing: {
        const auto &terms = declaration.terms;
        style.border_spacing = {
            computed_length(terms[usize()], style.font_size, root_em, viewport).value,
            computed_length(terms[terms.len() - usize(1)], style.font_size, root_em, viewport).value
        };
        break;
    }
    case P::BoxSizing:
        style.border_box = lookup(value, box_sizing).unwrap();
        break;
    case P::Visibility:
        style.visibility = lookup(value, visibilities).unwrap();
        break;
    case P::PointerEvents:
        style.pointer_events = !same_keyword(value, "none"_str);
        break;
    case P::Position:
        style.position = lookup(value, positions).unwrap();
        break;
    case P::Float:
        style.floating = lookup(value, float_sides).unwrap();
        break;
    case P::MinWidth:
        style.min_width = dimension();
        break;
    case P::MinHeight:
        style.min_height = dimension();
        break;
    case P::Top:
        style.inset.top = dimension();
        break;
    case P::Right:
        style.inset.right = dimension();
        break;
    case P::Bottom:
        style.inset.bottom = dimension();
        break;
    case P::Left:
        style.inset.left = dimension();
        break;
    case P::Order:
        style.order = integer(value).unwrap();
        break;
    case P::ZIndex:
        style.z_auto = same_keyword(value, "auto"_str);
        style.z_index = style.z_auto ? 0 : integer(value).unwrap();
        break;
    case P::OverflowX:
        style.overflow_x = lookup(value, overflows).unwrap();
        break;
    case P::OverflowY:
        style.overflow_y = lookup(value, overflows).unwrap();
        break;
    case P::TextOverflow:
        style.text_overflow = lookup(value, text_overflows).unwrap();
        break;
    case P::Transform:
        style.transformed = declaration.transform.is_some();
        if (declaration.transform) {
            const auto &transform = **declaration.transform;
            style.scale = transform.scale;
            style.translate_x = computed_sum(transform.x.as_slice(), em_size, root_em, viewport);
            style.translate_y = computed_sum(transform.y.as_slice(), em_size, root_em, viewport);
        }
        break;
    case P::TransformOrigin:
        style.transform_origin_x = computed_length(declaration.terms[usize()], em_size, root_em, viewport);
        style.transform_origin_y = computed_length(declaration.terms[usize(1)], em_size, root_em, viewport);
        break;
    case P::Opacity:
        style.opacity = *declaration.number;
        break;
    case P::TransitionDelay:
        style.transition.delay_ms = *declaration.number;
        break;
    case P::TransitionDuration:
        style.transition.duration_ms = *declaration.number;
        break;
    case P::TransitionTimingFunction:
        style.transition.timing = lookup(value, timing_functions).unwrap();
        break;
    case P::TransitionProperty:
        style.transition.property = lookup(value, transition_properties).unwrap();
        break;
    case P::FlexDirection:
        style.flex.direction = lookup(value, flex_directions).unwrap();
        break;
    case P::FlexWrap: {
        const auto wrap = lookup(value, flex_wrap).unwrap();
        style.flex.wrap = wrap != Wrap::None;
        style.flex.wrap_reverse = wrap == Wrap::Reverse;
        break;
    }
    case P::FlexGrow:
        style.flex.grow = nonnegative_number(value).unwrap();
        break;
    case P::FlexShrink:
        style.flex.shrink = nonnegative_number(value).unwrap();
        break;
    case P::FlexBasis:
        style.flex.content_basis = same_keyword(value, "content"_str);
        style.flex.basis = style.flex.content_basis ? Length { 0, LengthUnit::Auto } : dimension();
        break;
    case P::GridRow:
        style.grid.row = declaration.grid_line;
        style.grid.row_name = declaration.grid_name.clone();
        style.grid.row_start_span = declaration.grid_span;
        break;
    case P::GridRowEnd:
        style.grid.row_end = declaration.grid_line;
        style.grid.row_end_name = declaration.grid_name.clone();
        style.grid.row_end_span = declaration.grid_span;
        break;
    case P::GridColumn:
        style.grid.column = declaration.grid_line;
        style.grid.column_name = declaration.grid_name.clone();
        style.grid.column_start_span = declaration.grid_span;
        break;
    case P::GridColumnEnd:
        style.grid.column_end = declaration.grid_line;
        style.grid.column_end_name = declaration.grid_name.clone();
        style.grid.column_end_span = declaration.grid_span;
        break;
    case P::GridAutoRows:
    case P::GridTemplateRows:
    case P::GridTemplateColumns: {
        auto resolve_track = [&](GridTrack &track) {
            auto resolve = [&](Length &size) {
                if (size.unit == LengthUnit::Auto)
                    return;
                const Length terms[] { size };
                size = computed_sum(slice<Length>::from_array(terms), style.font_size, root_em, viewport);
            };
            resolve(track.size);
            if (track.maximum)
                resolve(*track.maximum);
        };
        if (property == P::GridAutoRows) {
            style.grid.auto_rows = declaration.tracks[usize()].clone();
            resolve_track(style.grid.auto_rows);
            break;
        }
        (property == P::GridTemplateRows ? style.grid.row_repeat : style.grid.column_repeat) = declaration.grid_repeat;
        (property == P::GridTemplateRows ? style.grid.row_lines : style.grid.column_lines) = declaration.grid_lines.clone();
        auto &tracks = property == P::GridTemplateRows ? style.grid.rows : style.grid.columns;
        tracks = declaration.tracks.clone();
        for (auto &track : tracks)
            resolve_track(track);
        break;
    }
    case P::AlignContent:
        style.flex.align_content = lookup(value, justify_contents).unwrap();
        break;
    case P::JustifyContent:
        style.flex.justify = lookup(value, justify_contents).unwrap();
        break;
    case P::AlignSelf:
        style.flex.align_self = lookup(value, align_items);
        break;
    case P::AlignItems:
        style.flex.align = lookup(value, align_items).unwrap();
        break;
    case P::RowGap:
        style.flex.row_gap = dimension();
        break;
    case P::ColumnGap:
        style.flex.column_gap = dimension();
        break;
    case P::Color:
        style.color = resolved_color(value, parent.color, style.color, true).unwrap_or(style.color);
        break;
    case P::PathData:
        style.svg_path = declaration.quoted ? declaration.value.clone() : String {};
        break;
    case P::Fill:
    case P::Stroke: {
        auto &paint = property == P::Fill ? style.fill : style.stroke;
        if (same_keyword(value, "none"_str))
            paint = {};
        else if (same_keyword(value, "currentcolor"_str))
            paint = { SvgPaint::Kind::CurrentColor };
        else if (auto color = resolved_color(value, parent.color, style.color))
            paint = { SvgPaint::Kind::Solid, *color };
        break;
    }
    case P::Background:
        style.background = resolved_color(value, parent.color, style.color).unwrap_or(style.color);
        break;
    case P::BorderTopColor:
    case P::BorderRightColor:
    case P::BorderBottomColor:
    case P::BorderLeftColor:
        style.border_side_colors[unsigned(property) - unsigned(P::BorderTopColor)] =
            resolved_color(value, parent.color, style.color);
        break;
    case P::BorderRadius:
        style.border_radius = dimension();
        break;
    case P::BackdropFilter:
        style.backdrop_blur = same_keyword(value, "none"_str) ? None<Scalar>() : Some(dimension().used(0, style.font_size));
        break;
    case P::BoxShadow:
    case P::TextShadow: {
        const auto px = [&](const Length &term) {
            const Length terms[] { term };
            return computed_sum(slice<Length>::from_array(terms), em_size, root_em, viewport).value;
        };
        auto &shadows = property == P::BoxShadow ? style.box_shadows : style.text_shadows;
        shadows.reserve(declaration.shadows.len());
        for (const auto &shadow : declaration.shadows) {
            const auto &v = shadow.lengths;
            shadows.push({ { px(v[0]), px(v[1]) }, rstd::cmp::max(0., px(v[2])), px(v[3]), shadow.color, shadow.inset });
        }
        break;
    }
    case P::Width:
    case P::Height: {
        auto &size = property == P::Width ? style.width : style.height;
        if (auto intrinsic = intrinsic_width(value))
            size = *intrinsic;
        else
            size = dimension();
        break;
    }
    case P::MaxWidth:
        style.max_width = same_keyword(value, "none"_str) ? None<Length>() : Some(dimension());
        break;
    case P::MaxHeight:
        style.max_height = same_keyword(value, "none"_str) ? None<Length>() : Some(dimension());
        break;
    case P::AspectRatio:
        style.aspect_ratio = declaration.ratio.value > 0 ? Some(Scalar(declaration.ratio.value)) : None<Scalar>();
        style.aspect_ratio_fallback = declaration.ratio.fallback;
        break;
    case P::ObjectFit:
        style.object_fit = lookup(value, object_fits).unwrap();
        break;
    case P::ObjectPosition:
        style.object_position = computed_position(object_position(value, property).unwrap());
        break;
    case P::ImageRendering:
        style.image_rendering = lookup(value, image_renderings).unwrap();
        break;
    case P::Contain:
        style.contained = !same_keyword(value, "none"_str);
        break;
    case P::OutlineStyle:
        style.focus_outline = same_keyword(value, "auto"_str);
        break;
    case P::BackgroundOrigin:
    case P::BackgroundClip: {
        auto &boxes = property == P::BackgroundClip ? style.background_clips : style.background_origins;
        boxes.clear();
        for (const auto &layer : **declaration.layers)
            boxes.push(BackgroundOrigin(property == P::BackgroundClip ? layer.clip : layer.origin));
        break;
    }
    case P::BackgroundImage:
        style.background_images = copy_images(declaration.images.as_slice());
        break;
    case P::BackgroundRepeat:
        style.background_repeats.clear();
        for (const auto &layer : **declaration.layers)
            style.background_repeats.push(BackgroundRepeat(layer.repeat));
        break;
    case P::BackgroundPosition:
        style.background_positions.clear();
        for (const auto &layer : **declaration.layers)
            style.background_positions.push(computed_position(layer.position));
        break;
    case P::BackgroundSize:
        style.background_sizes.clear();
        for (const auto &layer : **declaration.layers)
            style.background_sizes.push(computed_size(layer.size));
        break;
    case P::MaskImage:
        mask_layer(style).image = declaration.images[usize()].clone();
        break;
    case P::MaskOrigin:
        mask_layer(style).geometry.origin = (**declaration.layers)[usize()].origin;
        break;
    case P::MaskClip:
        mask_layer(style).geometry.clip = (**declaration.layers)[usize()].clip;
        break;
    case P::MaskRepeat:
        mask_layer(style).geometry.repeat = (**declaration.layers)[usize()].repeat;
        break;
    case P::MaskPosition:
        mask_layer(style).geometry.position = computed_position((**declaration.layers)[usize()].position);
        break;
    case P::MaskSize:
        mask_layer(style).geometry.size = computed_size((**declaration.layers)[usize()].size);
        break;
    case P::Indent:
        style.text_indent = dimension();
        break;
    case P::ScrollMarginTop:
    case P::ScrollMarginRight:
    case P::ScrollMarginBottom:
    case P::ScrollMarginLeft:
    case P::ScrollPaddingTop:
    case P::ScrollPaddingRight:
    case P::ScrollPaddingBottom:
    case P::ScrollPaddingLeft:
        scroll_length(style, property) = dimension();
        break;
    case P::MarginTop:
        style.margin.top = dimension();
        break;
    case P::MarginRight:
        style.margin.right = dimension();
        break;
    case P::MarginBottom:
        style.margin.bottom = dimension();
        break;
    case P::MarginLeft:
        style.margin.left = dimension();
        break;
    case P::PaddingTop:
        style.padding.top = dimension();
        break;
    case P::PaddingRight:
        style.padding.right = dimension();
        break;
    case P::PaddingBottom:
        style.padding.bottom = dimension();
        break;
    case P::PaddingLeft:
        style.padding.left = dimension();
        break;
    case P::BorderTop:
        style.border_width.top = border_width();
        break;
    case P::BorderRight:
        style.border_width.right = border_width();
        break;
    case P::BorderBottom:
        style.border_width.bottom = border_width();
        break;
    case P::BorderLeft:
        style.border_width.left = border_width();
        break;
    case P::BorderTopStyle:
    case P::BorderRightStyle:
    case P::BorderBottomStyle:
    case P::BorderLeftStyle:
        style.border_style[border_index(property)] = lookup(value, border_styles).unwrap();
        break;
    case P::FeatureSettings: {
        auto &features = style.font_features;
        features = declaration.features.clone();
        if (features.len() > usize(1)) {
            rstd::slice_::sort_by_key(features.as_mut_slice().as_mut_ref(), [](const FontFeature &f) {
                return u32(f.tag);
            });
            usize count {};
            for (auto feature : features) {
                if (count != usize() && features[count - usize(1)].tag == feature.tag)
                    --count;
                features[count++] = feature;
            }
            features.truncate(count);
        }
        break;
    }
    case P::Family: {
        auto names = family(value).unwrap();
        style.font_family = rstd::move(names.first);
        style.font_fallbacks = rstd::move(names.fallbacks);
        break;
    }
    case P::Size:
        if (auto fixed = lookup(value, font_sizes))
            style.font_size = *fixed;
        else if (same_keyword(value, "larger"_str))
            style.font_size = parent.font_size * 1.2;
        else if (same_keyword(value, "smaller"_str))
            style.font_size = parent.font_size / 1.2;
        else
            style.font_size = font_length();
        style.font_size = rstd::cmp::min(style.font_size, Scalar(16384));
        break;
    case P::Weight:
        if (same_keyword(value, "normal"_str))
            style.font_weight = 400;
        else if (same_keyword(value, "bold"_str))
            style.font_weight = 700;
        else if (same_keyword(value, "bolder"_str))
            style.font_weight = parent.font_weight < 350 ? 400 : parent.font_weight < 550 ? 700
                                                             : parent.font_weight < 900   ? 900
                                                                                          : parent.font_weight;
        else if (same_keyword(value, "lighter"_str))
            style.font_weight = parent.font_weight <= 100 ? parent.font_weight : parent.font_weight < 550 ? 100
                                                                             : parent.font_weight < 750   ? 400
                                                                                                          : 700;
        else
            style.font_weight = sequential_weight(value).unwrap();
        break;
    case P::Italic:
        style.oblique_angle = oblique_degrees(value);
        style.oblique = style.oblique_angle.is_some() || same_keyword(value, "oblique"_str);
        style.italic = style.oblique_angle ? *style.oblique_angle != 0 : !same_keyword(value, "normal"_str);
        break;
    case P::LetterSpacing:
        style.letter_spacing = same_keyword(value, "normal"_str) ? 0 : dimension().used(0, style.font_size);
        break;
    case P::LineHeight:
        style.normal_line_height = same_keyword(value, "normal"_str);
        if (style.normal_line_height)
            style.line_height = 0;
        else if (auto factor = declaration.number ? declaration.number : nonnegative_number(value)) {
            metadata.line_factor = *factor;
            style.line_height = style.font_size * *factor;
        } else
            style.line_height = font_length();
        break;
    case P::OverflowWrap:
        style.overflow_wrap = lookup(value, overflow_wrap_modes).unwrap();
        break;
    case P::WhiteSpace:
        style.white_space = lookup(value, whitespace_modes).unwrap();
        break;
    case P::Align:
        style.text_align = lookup(value, alignments).unwrap();
        break;
    case P::WritingMode:
        style.writing_mode = lookup(value, writing_modes).unwrap();
        break;
    case P::Direction:
        style.direction = lookup(value, directions).unwrap();
        break;
    case P::VerticalAlign:
        if (auto align = lookup(value, verticals))
            style.vertical_align = *align;
        else
            style.vertical_shift = dimension();
        break;
    case P::Decoration: {
        const auto effects = decorations(value).unwrap();
        style.underline = effects.underline;
        style.strike = effects.strike;
        break;
    }
    case P::ListStyle:
        style.list_style = lookup(value, marker_styles).unwrap();
        break;
    case P::Clear:
        style.clear = lookup(value, clear_sides).unwrap();
        break;
    case P::Content:
    default:
        break;
    }
}
} // namespace

auto Length::Expression::compute(Operation op, slice<Length> operands, Scalar em_size, Scalar root_em, Size viewport) -> Length {
    Vec<Length> pending;
    Scalar pixels {}, percent {};
    bool fixed {}, relative {};
    for (const auto &term : operands) {
        auto part = term.calculated_ ? compute(term.expression_->operation, term.expression_->operands.as_slice(), em_size, root_em, viewport)
                                     : computed_length(term, em_size, root_em, viewport);
        if (term.calculated_) {
            part.value *= term.value;
            if (!part.calculated_)
                part.offset_ *= term.value;
        }
        if (part.unit == LengthUnit::Px) {
            pixels = fixed ? combine(op, pixels, part.value) : part.value;
            fixed = true;
        } else if (op == Operation::Sum && !part.calculated_) {
            percent += part.value;
            pixels += part.offset_;
            relative = fixed = true;
        } else {
            pending.push(rstd::move(part));
        }
    }
    Length linear { relative ? percent : pixels, relative ? LengthUnit::Percent : LengthUnit::Px, relative ? pixels : 0 };
    if (pending.is_empty())
        return linear;
    if (fixed)
        pending.push(rstd::move(linear));
    return make(op, rstd::move(pending));
}

auto supports_declaration(ref<str> property, ref<str> value) -> bool {
    Tokenizer name { property };
    if (!name.identifier() || !name.end())
        return false;
    return !property_declarations(property, value, false).is_empty();
}

auto supports_condition(ref<str> condition) -> bool {
    const auto normalized = css::without_comments(condition);
    Tokenizer cursor { normalized ? normalized->as_str() : condition };
    return feature_condition(cursor, 0, true).unwrap_or(false);
}

auto parse_transform_matrix(ref<str> source) -> Option<TransformMatrix> {
    TransformMatrix result;
    if (source->is_empty())
        return Some(result);
    const auto normalized = css::without_comments(source);
    const auto text = trim(normalized ? normalized->as_str() : source);
    if (same_keyword(text, "none"_str))
        return Some(result);
    Tokenizer cursor(text);
    do {
        auto step = transform_step(cursor);
        if (!step)
            return None();
        auto &matrix = step->matrix;
        auto offset = [&](const Vec<Length> &terms, Scalar &pixels) {
            for (const auto &term : terms) {
                if (!term.is_simple() || term.unit != LengthUnit::Px)
                    return false;
                pixels += term.value;
            }
            return true;
        };
        if (!offset(step->x, matrix.values[12]) || !offset(step->y, matrix.values[13]))
            return None();
        const auto before = result;
        result.spatial |= matrix.spatial;
        for (unsigned column = 0; column < 4; ++column)
            for (unsigned row = 0; row < 4; ++row) {
                Scalar dot {};
                for (unsigned k = 0; k < 4; ++k)
                    dot += before.values[k * 4 + row] * matrix.values[column * 4 + k];
                if (!f64(dot).is_finite())
                    return None();
                result.values[column * 4 + row] = dot;
            }
    } while (!cursor.end());
    return Some(result);
}

auto parse_opacity(ref<str> value) -> Option<Scalar> {
    return number_or_percent(trim(value));
}

auto parse_font_sources(ref<str> value) -> Option<Vec<String>> { return font_sources(value); }

auto parse_font(ref<str> value) -> Option<Font> {
    Vec<Declaration> declarations;
    font(declarations, value, false);
    if (declarations.is_empty())
        return None();
    ComputedStyle style;
    const ComputedStyle parent;
    LineHeight metrics;
    for (const auto &declaration : declarations) {
        if (declaration.resolved != Resolution::Specified)
            return None();
        set_property(declaration.property, style, metrics, declaration, parent, parent.font_size);
    }
    return Some(Font { rstd::move(style.font_family), style.font_size, style.font_weight, style.italic, rstd::move(style.font_fallbacks) });
}

auto MediaQuery::parse(ref<str> source) -> Option<MediaQuery> {
    Tokenizer cursor { source };
    cursor.skip_space();
    return cursor.end() ? Some(MediaQuery {}) : media_conditions(cursor, {});
}

auto parse_color(ref<str> value, Color current) -> Option<Color> {
    return resolved_color(value, current, current);
}

auto FontDescriptor::distance(ref<str> name, unsigned requested, bool slanted) const -> Option<unsigned> {
    if (family.len() != name->len())
        return None();
    for (usize i {}; i < family.len(); ++i)
        if (lower(byte_at(family.as_str(), i)) != lower(byte_at(name, i)))
            return None();
    const auto diff = weight >= requested ? weight - requested : requested - weight;
    unsigned order {};
    if (requested >= 400 && requested <= 500)
        order = weight > 500 ? 2 : unsigned(weight < requested);
    else
        order = unsigned(requested < 400 ? weight > requested : weight < requested);
    return Some((italic == slanted ? 0u : 3000u) + order * 1000 + diff);
}

struct StyleSheet::State {
    struct Contents {
        StyleOrigin origin;
        Source source;
        Vec<Rule> rules;
        Vec<String> imports;
        Vec<FontFace> faces;
    };
    rstd::sync::Arc<Contents> contents;
    Vec<SheetRule> order;

    auto collect_insertions(const State &before, Vec<const Selector *> &added) const -> bool {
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
            if (!entry.inserted)
                return false;
            for (const auto &selector : entry.prelude(**entry.inserted).selectors)
                added.push(&selector);
        }
        return previous == before.order.len();
    }
};

StyleSheet::StyleSheet(rstd::sync::Arc<State> state) : state_(rstd::move(state)) {}
StyleSheet::~StyleSheet() = default;
StyleSheet::StyleSheet(StyleSheet &&) noexcept = default;
auto StyleSheet::operator=(StyleSheet &&) noexcept -> StyleSheet & = default;
auto StyleSheet::source() const -> const Source & { return state_->contents->source; }
auto StyleSheet::imports() const -> slice<String> { return state_->contents->imports.as_slice(); }
auto StyleSheet::font_faces() const -> slice<FontFace> { return state_->contents->faces.as_slice(); }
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
    if (cursor.peek() == '@')
        return Err(RuleError::Unsupported);
    const auto prelude = cursor.read_components("{;}"_str);
    if (!cursor.take('{'))
        return Err(RuleError::Syntax);
    auto rule = read_style_rule(cursor, prelude, {});
    cursor.skip_space();
    if (!rule || !cursor.end())
        return Err(RuleError::Syntax);
    if (index < rule_count() && state_->order[index].type == RuleType::Import)
        return Err(RuleError::Hierarchy);
    detach_rules();
    state_.get_mut().unwrap()->order.insert(index, { RuleType::Style, {}, usize(1), Some(rstd::sync::Arc<Rule>::make(rstd::move(rule).unwrap())) });
    return Ok(empty {});
}

auto StyleSheet::delete_rule(usize index) -> Result<empty, RuleError> {
    if (index >= rule_count())
        return Err(RuleError::Index);
    if (state_->order[index].type != RuleType::Style)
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

auto StyleSheet::shares_contents(const StyleSheet &other) const -> bool {
    return rstd::sync::Arc<State::Contents>::ptr_eq(state_->contents, other.state_->contents);
}

auto StyleSheet::in_shadow(NodeHandle root) const -> StyleSheet {
    StyleSheet result(state_.clone());
    result.scope_ = root;
    return result;
}

auto StyleSheet::parse(ref<str> css, StyleOrigin origin, Option<ref<ResolveUrl>> resolve_url, Source source)
    -> Result<StyleSheet, Error> {
    Vec<String> imports;
    Vec<FontFace> faces;
    Vec<SheetRule> order;
    auto rules = parse_rules(css, imports, faces, order);
    if (resolve_url) {
        auto resolve = *resolve_url;
        for (auto &source : imports)
            source = (*resolve)(source.as_str()).unwrap_or(String {});
        imports.retain([](const String &source) {
            return !source.is_empty();
        });
        for (auto &face : faces) {
            for (auto &source : face.sources)
                source = (*resolve)(source.as_str()).unwrap_or(String {});
            face.sources.retain([](const String &source) {
                return !source.is_empty();
            });
        }
        faces.retain([](const FontFace &face) {
            return !face.sources.is_empty();
        });
        for (auto &rule : rules)
            for (auto &declaration : rule.declarations)
                for (auto &image : declaration.images)
                    if (image.has_url())
                        image.source = (*resolve)(image.source.as_str()).unwrap_or(String {});
    }
    auto contents = rstd::sync::Arc<State::Contents>::make(State::Contents {
        origin,
        rstd::move(source),
        rstd::move(rules),
        rstd::move(imports),
        rstd::move(faces) });
    return Ok(StyleSheet(rstd::sync::Arc<State>::make(State { rstd::move(contents), rstd::move(order) })));
}

namespace {
auto query(const Document &document, NodeId scope, ref<str> selector, Vec<NodeId> *all) -> Result<Option<NodeId>, Error> {
    const auto normalized = css::without_comments(selector);
    const auto selectors = parse_selector_list(normalized ? normalized->as_str() : selector);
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
    const auto normalized = css::without_comments(selector);
    const auto selectors = parse_selector_list(normalized ? normalized->as_str() : selector);
    if (selectors.is_empty() || !document.contains(id))
        return Err(Error::InvalidInput);
    for (const auto &candidate : selectors)
        if (matches(candidate, document, id, id))
            return Ok(true);
    return Ok(false);
}

auto try_closest(const Document &document, NodeId id, ref<str> selector) -> Result<Option<NodeId>, Error> {
    const auto normalized = css::without_comments(selector);
    const auto selectors = parse_selector_list(normalized ? normalized->as_str() : selector);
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

namespace {
auto property_name(Property property) -> ref<str> {
    for (const auto &entry : properties)
        if (property == entry.value)
            return entry.name;
    return ""_str;
}

void serialize_quoted(String &result, ref<str> value) {
    result.push_ascii('"');
    auto chars = value->chars();
    while (auto item = chars.next()) {
        const auto ch = item->to_primitive();
        if (ch == '\n' || ch == '\r' || ch == '\f') {
            result.push_str(ch == '\n' ? "\\a "_str : ch == '\r' ? "\\d "_str
                                                                 : "\\c "_str);
            continue;
        }
        if (ch == '"' || ch == '\\')
            result.push_ascii('\\');
        result.push(char32_t(ch));
    }
    result.push_ascii('"');
}

void serialize_features(String &result, slice<FontFeature> features) {
    if (features.is_empty())
        return result.push_str("normal"_str);
    for (usize i {}; i < features.len(); ++i) {
        if (i != usize())
            result.push_str(", "_str);
        const auto &feature = features[i];
        String tag;
        for (int shift = 24; shift >= 0; shift -= 8)
            tag.push_ascii((feature.tag >> shift) & 255);
        serialize_quoted(result, tag.as_str());
        if (feature.value != 1)
            result.push_str(rstd::format(" {}", feature.value).as_str());
    }
}

void serialize_value(String &result, const Declaration &declaration) {
    if (declaration.property == P::FeatureSettings && declaration.resolved == Resolution::Specified)
        return serialize_features(result, declaration.features.as_slice());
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
} // namespace

static auto shorthand_count(usize count, auto equal) -> usize {
    if (count == usize(4) && equal(1, 3)) {
        count = usize(3);
        if (equal(0, 2))
            count = usize(2);
    }
    if (count == usize(2) && equal(0, 1))
        count = usize(1);
    return count;
}

struct StyleDeclaration::State {
    String source;
    Vec<Declaration> entries;

    explicit State(ref<str> text) : source(String::make(text)) {
        auto parsed = inline_declarations(text);
        for (auto &entry : parsed)
            put(rstd::move(entry), false);
    }

    auto get(Property property) const -> const Declaration * {
        for (const auto &entry : entries)
            if (entry.property == property)
                return &entry;
        return nullptr;
    }

    auto put(Declaration entry, bool replace) -> bool {
        for (auto &existing : entries) {
            if (!existing.same_property(entry))
                continue;
            if (!replace && existing.important && !entry.important)
                return false;
            if (existing.value == entry.value && existing.important == entry.important &&
                existing.resolved == entry.resolved && existing.quoted == entry.quoted && existing.name == entry.name)
                return false;
            existing = rstd::move(entry);
            return true;
        }
        entries.push(rstd::move(entry));
        return true;
    }

    auto edit(ref<str> name, ref<str> value, bool important) -> bool {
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
            changed |= put(rstd::move(entry), true);
        return changed;
    }

    auto read(ref<str> name, String *value) const -> bool {
        if (custom_name(name)) {
            for (const auto &entry : entries) {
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
};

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
namespace {
auto serialize_declarations(slice<Declaration> entries) -> String {
    String result;
    auto previous = ""_str;
    const Declaration *x {}, *y {};
    for (const auto &entry : entries) {
        if (entry.property == P::OverflowX)
            x = &entry;
        if (entry.property == P::OverflowY)
            y = &entry;
    }
    const bool combine = x && y && x->important == y->important && x->resolved == y->resolved &&
                         x->name.is_empty() && y->name.is_empty();
    for (const auto &entry : entries) {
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
} // namespace

auto StyleSheet::style_rule_text(usize index) const -> String {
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
auto StyleDeclaration::css_text() const -> String { return serialize_declarations(state_->entries.as_slice()); }
auto StyleDeclaration::property_value(ref<str> name) const -> String {
    String result;
    state_->read(name, &result);
    return result;
}
auto StyleDeclaration::property_important(ref<str> name) const -> bool { return state_->read(name, nullptr); }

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
        if (auto names = document.unqualified_attribute(id, "class"_str))
            any_word(*names, [&](ref<str> word) {
                lookup(classes, word);
                return false;
            });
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
            bool candidate = true;
            for (const auto &condition : anchor->conditions) {
                if ((condition.match == Match::Tag || condition.match == Match::Id || condition.match == Match::Class) &&
                    !accept(condition, document, id, no_node)) {
                    candidate = false;
                    break;
                }
            }
            if (candidate) {
                invalidate(id);
                return;
            }
        }
    }

    void check_relative(const Document &document, NodeId id, bool sibling) {
        if (flags[usize(id)].dirty)
            return;
        auto entry = anchors.nodes.get_mut(id);
        if (!entry)
            return;
        auto &node = **entry;
        if (node.checked == revision || !(sibling ? node.siblings : node.descendants))
            return;
        node.checked = revision;
        for (const auto &test : node.tests) {
            MatchingContext matcher { document, no_node, test.shadow };
            if (node.exhausted || matcher.search(*test.selector, id) != test.result || !matcher.remaining) {
                invalidate(id);
                return;
            }
        }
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

auto ComputedStyle::svg_presentation(bool root) const -> String {
    String declarations;
    const auto append = [&](ref<str> name, const SvgPaint &paint) {
        declarations.push_str(name);
        declarations.push_ascii(':');
        if (paint.kind == SvgPaint::Kind::CurrentColor)
            declarations.push_str("currentColor"_str);
        else
            declarations.push_str(property_value(name).as_str());
        declarations.push_ascii(';');
    };
    if (explicit_color)
        declarations = rstd::format("color:{};", property_value("color"_str));
    if (explicit_fill || (root && (fill.kind != SvgPaint::Kind::Solid || fill.color != Color { 0, 0, 0, 255 })))
        append("fill"_str, fill);
    if (explicit_stroke || (root && stroke.kind != SvgPaint::Kind::None))
        append("stroke"_str, stroke);
    return declarations;
}

namespace {
auto keyword(const auto &table, auto value) -> String {
    for (const auto &entry : table)
        if (entry.value == value)
            return String::make(entry.name);
    return {};
}
} // namespace

auto Transition::easing() const -> String { return keyword(timing_functions, timing); }

auto LinearGradient::resolve(Size size) const -> LinearGradient {
    const auto line = f64(direction.x).abs().to_primitive() * size.width + f64(direction.y).abs().to_primitive() * size.height;
    LinearGradient result;
    result.direction = direction;
    result.stops.reserve(stops.len());
    for (auto stop : stops) {
        if (stop.pixels) {
            stop.offset = line > 0 ? stop.offset / line : 0.;
            stop.pixels = false;
        }
        result.stops.push(rstd::move(stop));
    }
    fixup_stops(result);
    return result;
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

auto ComputedStyle::pseudo_property_value(GeneratedPseudo side, ref<str> name, Option<Size> containing) const -> String {
    const auto &pseudo = side == GeneratedPseudo::After ? after : before;
    if (name == "content"_str) {
        if (!pseudo || !(*pseudo)->has_content)
            return String::make("none"_str);
        String result;
        serialize_quoted(result, (*pseudo)->text.as_str());
        return result;
    }
    const auto *box = pseudo ? &(*pseudo)->style : nullptr;
    if (!box) {
        if (auto p = lookup(name, properties); p && inherited(*p))
            return property_value(name);
        if (name == "display"_str && (is_grid() || is_flex()))
            return String::make("block"_str);
        return ComputedStyle {}.property_value(name);
    }
    if (name == "display"_str && (is_flex() || is_grid() || out_of_flow(box->position) || box->floating != FloatSide::None))
        return keyword(displays, box->blockified());
    if (containing && (*pseudo)->has_content && box->display != Display::None &&
        (name == "width"_str || name == "height"_str)) {
        const bool horizontal = name == "width"_str;
        const auto &size = horizontal ? box->width : box->height;
        if (size.unit == LengthUnit::Percent)
            return rstd::format("{}px", size.used(horizontal ? containing->width : containing->height, box->font_size));
    }
    return box->property_value(name);
}

auto ComputedStyle::property_value(ref<str> name, Option<Size> reference_box) const -> String {
    if (name == "content"_str)
        return String::make("normal"_str);
    if (name->starts_with("grid-"_str)) {
        struct Edge {
            int number;
            Index span;
            const GridLineName &name;
        };
        const Edge edges[] { { grid.row, grid.row_start_span, grid.row_name },
                             { grid.column, grid.column_start_span, grid.column_name },
                             { grid.row_end, grid.row_end_span, grid.row_end_name },
                             { grid.column_end, grid.column_end_span, grid.column_end_name } };
        const ref<str> properties[] { "grid-row-start"_str, "grid-column-start"_str, "grid-row-end"_str, "grid-column-end"_str };
        for (unsigned i {}; i < 4; ++i)
            if (name == properties[i])
                return grid_edge_text(edges[i].number, edges[i].span, edges[i].name);
        if (grid_placement(name)) {
            const bool area = name == "grid-area"_str;
            const auto count = area ? usize(4) : usize(2);
            const auto edge = [&](usize i) -> const Edge & {
                return edges[area ? i.to_primitive() : i.to_primitive() * 2 + (name == "grid-column"_str)];
            };
            String values[4];
            for (usize i {}; i < count; ++i)
                values[i.to_primitive()] = grid_edge_text(edge(i).number, edge(i).span, edge(i).name);
            return grid_shorthand_text(count, [&](usize i) {
                return values[i.to_primitive()].as_str();
            },
                                       [&](usize i) {
                                           return edge(i).name && !edge(i).span && !edge(i).number;
                                       });
        }
    }
    const auto keywords = [&](const auto &table, const auto &values, auto initial) {
        if (values.is_empty())
            return keyword(table, initial);
        String result;
        for (const auto value : values) {
            if (!result.is_empty())
                result.push_str(", "_str);
            result.push_str(keyword(table, value).as_str());
        }
        return result;
    };
    if (name == "writing-mode"_str)
        return keyword(writing_modes, writing_mode);
    if (name == "float"_str)
        return keyword(float_sides, floating);
    if (name == "clear"_str)
        return keyword(clear_sides, clear);
    if (name == "background-clip"_str)
        return keywords(background_boxes, background_clips, BackgroundOrigin::BorderBox);
    if (name == "background-origin"_str)
        return keywords(background_boxes, background_origins, BackgroundOrigin::PaddingBox);
    if (name == "background-repeat"_str)
        return keywords(repeat_keywords, background_repeats, BackgroundRepeat::Repeat);
    if (name == "display"_str)
        return keyword(displays, display);
    if (name == "position"_str)
        return keyword(positions, position);
    if (name == "box-sizing"_str)
        return keyword(box_sizing, border_box);
    if (name == "border-collapse"_str)
        return String::make(border_collapse ? "collapse"_str : "separate"_str);
    if (name == "table-layout"_str)
        return String::make(fixed_table ? "fixed"_str : "auto"_str);
    if (name == "border-spacing"_str)
        return border_spacing.width == border_spacing.height ? rstd::format("{}px", border_spacing.width)
                                                             : rstd::format("{}px {}px", border_spacing.width, border_spacing.height);
    if (name == "text-align"_str)
        return keyword(alignments, text_align);
    auto dimension = [](const Length &value) {
        return value.computed_value();
    };
    if (name == "vertical-align"_str)
        return vertical_shift != Length {} ? dimension(vertical_shift) : keyword(verticals, vertical_align);
    if (name == "text-indent"_str)
        return dimension(text_indent);
    if (name == "font-feature-settings"_str) {
        String result;
        serialize_features(result, font_features.as_slice());
        return result;
    }
    if (name == "letter-spacing"_str)
        return letter_spacing == 0 ? String::make("normal"_str) : rstd::format("{}px", letter_spacing);
    if (name == "transform"_str) {
        if (!transformed || !reference_box)
            return String::make("none"_str);
        const auto offset = translation(*reference_box);
        return rstd::format("matrix({}, 0, 0, {}, {}, {})", scale, scale, offset.x, offset.y);
    }
    if (name == "transform-origin"_str) {
        if (reference_box) {
            const auto origin = transform_origin(*reference_box);
            return rstd::format("{}px {}px", origin.x, origin.y);
        }
        return rstd::format("{} {}", dimension(transform_origin_x).as_str(), dimension(transform_origin_y).as_str());
    }
    auto sides = [&](const auto &values, auto serialize) -> String {
        const auto count = shorthand_count(usize(4), [&](unsigned i, unsigned j) {
            return values[i] == values[j];
        });
        String output;
        for (unsigned i {}; i < count.to_primitive(); ++i) {
            auto value = serialize(values[i]);
            if (value.is_empty())
                return {};
            if (i)
                output.push_ascii(' ');
            output.push_str(value.as_str());
        }
        return output;
    };
    if (name == "border-style"_str)
        return sides(border_style, [&](BorderStyle value) {
            return keyword(border_styles, value);
        });
    if (name == "scroll-margin"_str || name == "scroll-padding"_str) {
        const auto &edges = name == "scroll-margin"_str ? scroll_edges().margin : scroll_edges().padding;
        const Length values[] { edges.top, edges.right, edges.bottom, edges.left };
        return sides(values, dimension);
    }
    if (name == "padding"_str || name == "border-width"_str || name == "margin"_str) {
        const auto &edges = name == "padding"_str ? padding : name == "margin"_str ? margin
                                                                                   : border_width;
        const Length values[] { edges.top, edges.right, edges.bottom, edges.left };
        return sides(values, dimension);
    }
    const auto p = lookup(name, properties);
    if (p && *p >= P::InlineSize)
        return property_value(property_name(physical_property(*p, writing_mode, direction)), reference_box);
    if (p && *p == P::OverflowWrap)
        return keyword(overflow_wrap_modes, overflow_wrap);
    if (p && (*p == P::Width || *p == P::Height)) {
        const bool horizontal = *p == P::Width;
        if (reference_box)
            return rstd::format("{}px", horizontal ? reference_box->width : reference_box->height);
        return dimension(horizontal ? width : height);
    }
    if (p && *p >= P::ScrollMarginTop && *p <= P::ScrollPaddingLeft)
        return dimension(scroll_edge(scroll_edges(), *p));
    if (p && *p >= P::MaskOrigin && *p <= P::MaskSize) {
        const MaskLayer initial;
        const auto &layer = mask ? **mask : initial;
        if (*p == P::MaskImage) {
            if (!layer.image.has_url())
                return layer.image.gradient ? layer.image.source.clone() : String::make("none"_str);
            String result = String::make("url("_str);
            serialize_quoted(result, layer.image.source.as_str());
            result.push_ascii(')');
            return result;
        }
        if (*p == P::MaskOrigin || *p == P::MaskClip)
            return keyword(background_boxes, *p == P::MaskOrigin ? layer.geometry.origin : layer.geometry.clip);
        if (*p == P::MaskRepeat)
            return keyword(repeat_keywords, layer.geometry.repeat);
        if (*p == P::MaskSize) {
            const auto &size = layer.geometry.size;
            if (size.fit != ObjectFit::None)
                return keyword(object_fits, size.fit);
            if (size.height.unit == LengthUnit::Auto)
                return dimension(size.width);
            return rstd::format("{} {}", dimension(size.width), dimension(size.height));
        }
        const auto position = [&](ObjectPosition::Axis axis) {
            if (axis.from_end)
                return axis.offset == Length {} ? String::make("100%"_str) : rstd::format("calc(100% - {})", dimension(axis.offset));
            return axis.offset == Length {} ? String::make("0%"_str) : dimension(axis.offset);
        };
        return rstd::format("{} {}", position(layer.geometry.position.x), position(layer.geometry.position.y));
    }
    if (p && *p >= P::MarginTop && *p <= P::BorderLeftStyle) {
        if (*p >= P::BorderTopStyle)
            return keyword(border_styles, border_style[border_index(*p)]);
        const auto &edges = *p >= P::BorderTop ? border_width : *p >= P::PaddingTop ? padding
                                                                                    : margin;
        const Length values[] { edges.top, edges.right, edges.bottom, edges.left };
        return dimension(values[(unsigned(*p) - unsigned(P::MarginTop)) % 4]);
    }
    if (name == "overflow-x"_str || name == "overflow-y"_str)
        return keyword(overflows, name == "overflow-x"_str ? overflow_x : overflow_y);
    if (name == "text-overflow"_str)
        return keyword(text_overflows, text_overflow);
    if (name == "visibility"_str)
        return keyword(visibilities, visibility);
    if (name == "pointer-events"_str)
        return String::make(pointer_events ? "auto"_str : "none"_str);
    if (name == "object-fit"_str)
        return keyword(object_fits, object_fit);
    if (name == "white-space"_str)
        return keyword(whitespace_modes, white_space);
    if (name == "flex-direction"_str)
        return keyword(flex_directions, flex.direction);
    if (name == "font-size"_str)
        return rstd::format("{}px", font_size);
    if (name == "line-height"_str)
        return normal_line_height ? String::make("normal"_str) : rstd::format("{}px", line_height);
    if (name == "font-family"_str) {
        String result;
        auto append = [&](ref<str> family) {
            if (family.contains(","_str) || family.contains("\""_str) || family.contains("\\"_str))
                serialize_quoted(result, family);
            else
                result.push_str(family);
        };
        append(font_family.as_str());
        for (const auto &fallback : font_fallbacks) {
            result.push_str(", "_str);
            append(fallback.as_str());
        }
        return result;
    }
    if (name == "font-style"_str) {
        if (!italic)
            return String::make("normal"_str);
        if (oblique_angle)
            return rstd::format("oblique {}deg", double(*oblique_angle));
        return String::make(oblique ? "oblique"_str : "italic"_str);
    }
    if (name == "font-weight"_str)
        return rstd::format("{}", font_weight);
    if (name == "opacity"_str)
        return rstd::format("{}", opacity);
    if (name == "transition-property"_str)
        return keyword(transition_properties, transition.property);
    if (name == "transition-timing-function"_str)
        return transition.easing();
    if (name == "transition-duration"_str || name == "transition-delay"_str)
        return rstd::format("{}s", (name == "transition-duration"_str ? transition.duration_ms : transition.delay_ms) / 1000);
    if (name == "order"_str)
        return rstd::format("{}", order);
    if (name == "z-index"_str)
        return z_auto ? String::make("auto"_str) : rstd::format("{}", z_index);
    auto serialize_color = [](Color c) -> String {
        if (c.alpha == 255)
            return rstd::format("rgb({}, {}, {})", unsigned(c.red), unsigned(c.green), unsigned(c.blue));
        auto a = double((unsigned(c.alpha) * 1000 + 127) / 255) / 1000;
        return rstd::format("rgba({}, {}, {}, {})", unsigned(c.red), unsigned(c.green), unsigned(c.blue), a);
    };
    if (name == "color"_str || name == "background-color"_str)
        return serialize_color(name == "color"_str ? color : background);
    if (name == "backdrop-filter"_str)
        return backdrop_blur ? rstd::format("blur({}px)", *backdrop_blur) : String::make("none"_str);
    if (name == "box-shadow"_str || name == "text-shadow"_str) {
        const bool box = name == "box-shadow"_str;
        const auto &shadows = box ? box_shadows : text_shadows;
        if (shadows.is_empty())
            return String::make("none"_str);
        String result;
        for (const auto &shadow : shadows) {
            if (!result.is_empty())
                result.push_str(", "_str);
            result.push_str(serialize_color(shadow.color ? *shadow.color : color).as_str());
            result.push_str(rstd::format(" {}px {}px {}px", shadow.offset.x, shadow.offset.y, shadow.blur).as_str());
            if (box)
                result.push_str(rstd::format(" {}px", shadow.spread).as_str());
            if (shadow.inset)
                result.push_str(" inset"_str);
        }
        return result;
    }
    if (name == "d"_str) {
        if (svg_path.is_empty())
            return String::make("none"_str);
        auto path = String::make("path("_str);
        serialize_quoted(path, svg_path.as_str());
        path.push_ascii(')');
        return path;
    }
    if (name == "fill"_str || name == "stroke"_str) {
        const auto &paint = name == "fill"_str ? fill : stroke;
        if (paint.kind == SvgPaint::Kind::None)
            return String::make("none"_str);
        return serialize_color(paint.kind == SvgPaint::Kind::CurrentColor ? color : paint.color);
    }
    if (p && *p >= P::BorderTopColor && *p <= P::BorderLeftColor)
        return serialize_color(border_color_at(unsigned(*p) - unsigned(P::BorderTopColor)));
    if (name == "border-color"_str) {
        const Color values[] { border_color_at(0), border_color_at(1), border_color_at(2), border_color_at(3) };
        return sides(values, serialize_color);
    }
    return {};
}
} // namespace veccss
