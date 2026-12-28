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
            face.descriptor.set_weight(value);
        } else if (same_keyword(name->as_str(), "font-stretch"_str) || same_keyword(name->as_str(), "font-width"_str)) {
            face.descriptor.set_stretch(value);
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

} // namespace

auto read_style_rule(Tokenizer &cursor, ref<str> prelude, MediaQuery query) -> Option<Rule> {
    auto selectors = parse_selector_list(prelude);
    if (selectors.is_empty()) {
        cursor.read_components("}"_str);
        cursor.take('}');
        return None();
    }
    SelectorList list { rstd::move(selectors) };
#if LITO_FEAT_CSSOM
    list.text = String::make(trim(prelude));
#endif
    return Some(Rule { rstd::move(list), declarations(cursor, true), query });
}

namespace {
struct RuleOrder {
#if LITO_FEAT_CSSOM
    Vec<SheetRule> entries;

    void add(unsigned depth, RuleType type, usize first = {}, usize count = {}) {
        if (!depth)
            entries.push({ type, first, count });
    }
#else
    constexpr void add(unsigned, RuleType, usize = {}, usize = {}) {}
#endif
};

void read_rules(Vec<Rule> &rules, Vec<FontFace> &faces, ref<str> source, MediaQuery query, unsigned depth,
                RuleOrder &order, Vec<String> *imports = nullptr) {
    Tokenizer cursor { source };
    while (cursor.skip_space(), !cursor.end()) {
        const auto prelude = cursor.read_components("{;}"_str);
        if (!cursor.take('{')) {
            if (imports) {
                const auto before = imports->len();
                if (cursor.peek() == '}' || !read_import(*imports, prelude))
                    imports = nullptr;
                else if (imports->len() != before)
                    order.add(depth, RuleType::Import);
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
                    read_rules(rules, faces, content, *nested, depth + 1, order);
                    order.add(depth, RuleType::Media, first, rules.len() - first);
                }
            } else if (depth < 16 && name && same_keyword(name->as_str(), "supports"_str)) {
                if (auto supported = feature_condition(condition, 0, false)) {
                    const auto first = rules.len();
                    if (*supported)
                        read_rules(rules, faces, content, query, depth + 1, order);
                    order.add(depth, RuleType::Supports, first, rules.len() - first);
                }
            } else if (name && (same_keyword(name->as_str(), "keyframes"_str) || same_keyword(name->as_str(), "-webkit-keyframes"_str))) {
                if (auto rule = read_keyframes(condition.read_components(""_str), content, query)) {
                    order.add(depth, RuleType::Keyframes, rules.len(), usize(1));
                    rules.push(rstd::move(rule).unwrap());
                }
            } else if (name && same_keyword(name->as_str(), "font-face"_str)) {
                condition.skip_space();
                if (condition.end())
                    if (auto face = read_font_face(content, query)) {
                        order.add(depth, RuleType::FontFace);
                        faces.push(face.unwrap());
                    }
            }
            continue;
        }
        if (auto rule = read_style_rule(cursor, prelude, query)) {
            order.add(depth, RuleType::Style, rules.len(), usize(1));
            rules.push(rstd::move(rule).unwrap());
        }
    }
}

auto parse_rules(ref<str> source, Vec<String> &imports, Vec<FontFace> &faces, RuleOrder &order) -> Vec<Rule> {
    const auto normalized = css::without_comments(source);
    Vec<Rule> rules;
    read_rules(rules, faces, normalized ? normalized->as_str() : source, {}, 0, order, &imports);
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

namespace {
template <class T>
auto descriptor_range(ref<str> value, T &low, T &high, auto parse) -> bool {
    Tokenizer cursor { value };
    cursor.skip_space();
    auto first = parse(cursor.read_components(""_str, true));
    if (!first)
        return false;
    cursor.skip_space();
    const auto second = cursor.end() ? Some(T(*first)) : parse(cursor.read_components(""_str, true));
    cursor.skip_space();
    if (!second || !cursor.end())
        return false;
    low = rstd::cmp::min(*first, *second);
    high = rstd::cmp::max(*first, *second);
    return true;
}

auto stretch_value(ref<str> token) -> Option<Scalar> {
    constexpr Keyword<Scalar> keywords[] {
        { "ultra-condensed"_str, 50 },
        { "extra-condensed"_str, 62.5 },
        { "condensed"_str, 75 },
        { "semi-condensed"_str, 87.5 },
        { "normal"_str, 100 },
        { "semi-expanded"_str, 112.5 },
        { "expanded"_str, 125 },
        { "extra-expanded"_str, 150 },
        { "ultra-expanded"_str, 200 }
    };
    if (auto amount = length(token); amount && amount->unit == LengthUnit::Percent && amount->value >= 0)
        return Some(Scalar(amount->value));
    return lookup(token, slice<Keyword<Scalar>>::from_array(keywords));
}
} // namespace

auto FontDescriptor::set_stretch(ref<str> value) -> bool {
    value = trim(value);
    if (!descriptor_range(value, width, width_end, stretch_value))
        return false;
    stretch = String::make(value);
    return true;
}

auto FontDescriptor::set_weight(ref<str> value) -> bool {
    return descriptor_range(value, weight, weight_end, [](ref<str> token) -> Option<unsigned> {
        if (same_keyword(token, "normal"_str))
            return Some(400u);
        if (same_keyword(token, "bold"_str))
            return Some(700u);
        return sequential_weight(token);
    });
}

auto FontDescriptor::distance(ref<str> name, unsigned requested, bool slanted, Scalar requested_width) const -> Option<Distance> {
    if (!ascii::equal(family.as_str(), name))
        return None();
    const auto match = rstd::cmp::max(width, rstd::cmp::min(requested_width, width_end));
    const auto alternate = requested_width <= 100 ? match > requested_width : match < requested_width;
    const auto closest = rstd::cmp::max(weight, rstd::cmp::min(requested, weight_end));
    const auto diff = closest >= requested ? closest - requested : requested - closest;
    unsigned order {};
    if (requested >= 400 && requested <= 500)
        order = closest > 500 ? 2 : unsigned(closest < requested);
    else
        order = unsigned(requested < 400 ? closest > requested : closest < requested);
    return Some(Distance { alternate, match >= requested_width ? match - requested_width : requested_width - match, (italic == slanted ? 0u : 3000u) + order * 1000 + diff });
}

StyleSheet::StyleSheet(rstd::sync::Arc<State> state) : state_(rstd::move(state)) {}
StyleSheet::~StyleSheet() = default;
StyleSheet::StyleSheet(StyleSheet &&) noexcept = default;
auto StyleSheet::operator=(StyleSheet &&) noexcept -> StyleSheet & = default;
auto StyleSheet::source() const -> const Source & { return state_->contents->source; }
auto StyleSheet::imports() const -> slice<String> { return state_->contents->imports.as_slice(); }
auto StyleSheet::font_faces() const -> slice<FontFace> { return state_->contents->faces.as_slice(); }
auto StyleSheet::shares_contents(const StyleSheet &other) const -> bool {
    return rstd::sync::Arc<State::Contents>::ptr_eq(state_->contents, other.state_->contents);
}

auto StyleSheet::share_rules() const -> StyleSheet { return StyleSheet(state_.clone()); }

auto StyleSheet::in_shadow(NodeHandle root) const -> StyleSheet {
    auto result = share_rules();
    result.scope_ = root;
    return result;
}

auto StyleSheet::parse(ref<str> css, StyleOrigin origin, Option<ref<ResolveUrl>> resolve_url, Source source)
    -> Result<StyleSheet, Error> {
    Vec<String> imports;
    Vec<FontFace> faces;
    RuleOrder order;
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
    State state { rstd::move(contents) };
#if LITO_FEAT_CSSOM
    state.order = rstd::move(order.entries);
#endif
    return Ok(StyleSheet(rstd::sync::Arc<State>::make(rstd::move(state))));
}

} // namespace veccss
