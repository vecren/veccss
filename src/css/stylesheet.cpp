module veccss;
import :ascii;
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

namespace veccss::css {
namespace {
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

} // namespace

} // namespace veccss::css

namespace veccss {
using namespace css;

auto parse_font_sources(ref<str> value) -> Option<Vec<String>> { return font_sources(value); }

auto MediaQuery::parse(ref<str> source) -> Option<MediaQuery> {
    Tokenizer cursor { source };
    cursor.skip_space();
    return cursor.end() ? Some(MediaQuery {}) : media_conditions(cursor, {});
}

auto FontDescriptor::distance(ref<str> name, unsigned requested, bool slanted) const -> Option<unsigned> {
    if (!ascii::equal(family.as_str(), name))
        return None();
    const auto diff = weight >= requested ? weight - requested : requested - weight;
    unsigned order {};
    if (requested >= 400 && requested <= 500)
        order = weight > 500 ? 2 : unsigned(weight < requested);
    else
        order = unsigned(requested < 400 ? weight > requested : weight < requested);
    return Some((italic == slanted ? 0u : 3000u) + order * 1000 + diff);
}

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
        if (!entry.inserted)
            return false;
        for (const auto &selector : entry.prelude(**entry.inserted).selectors)
            added.push(&selector);
    }
    return previous == before.order.len();
}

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

} // namespace veccss
