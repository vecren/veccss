module veccss;
import :style;
import :model;
import licolor;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {
namespace {
using Position = usize;

auto space(unsigned char byte) -> bool {
    return byte == ' ' || byte == '\t' || byte == '\r' || byte == '\n' || byte == '\f';
}
auto digit(unsigned char byte) -> bool { return byte >= '0' && byte <= '9'; }
auto lower(unsigned char byte) -> unsigned char {
    return byte >= 'A' && byte <= 'Z' ? static_cast<unsigned char>(byte + ('a' - 'A')) : byte;
}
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

struct Cursor {
    ref<str> source;
    Position position {};

    auto end() const -> bool { return position == source->len(); }
    auto peek() const -> unsigned char { return end() ? 0 : byte_at(source, position); }
    auto take(unsigned char value) -> bool {
        if (end() || peek() != value)
            return false;
        ++position;
        return true;
    }
    auto skip_space() -> bool {
        const auto first = position;
        while (space(peek()))
            ++position;
        return position != first;
    }
    auto view(Position first, Position last) const -> ref<str> { return part(source, first, last); }
};

auto clean(ref<str> value) -> String {
    Cursor cursor { value };
    String result;
    Position start {};
    unsigned char quote {};
    while (!cursor.end()) {
        const auto next = cursor.position + usize(1);
        const auto byte = cursor.peek();
        if (byte == '\\' && next < value->len()) {
            cursor.position += usize(2);
            continue;
        }
        if (quote) {
            if (byte == quote)
                quote = 0;
        } else if (byte == '\'' || byte == '"') {
            quote = byte;
        } else if (byte == '/' && next < value->len() && byte_at(value, next) == '*') {
            result.push_str(cursor.view(start, cursor.position));
            cursor.position += usize(2);
            while (!cursor.end()) {
                if (cursor.peek() == '*' && cursor.position + usize(1) < value->len() &&
                    byte_at(value, cursor.position + usize(1)) == '/') {
                    cursor.position += usize(2);
                    break;
                }
                ++cursor.position;
            }
            result.push_ascii(' ');
            start = cursor.position;
            continue;
        }
        ++cursor.position;
    }
    result.push_str(cursor.view(start, value->len()));
    return result;
}

auto ident_char(unsigned char byte) -> bool {
    return byte >= 0x80 || byte == '_' || byte == '-' || digit(byte) || (lower(byte) >= 'a' && lower(byte) <= 'z');
}
auto ident_start(unsigned char byte) -> bool { return (ident_char(byte) && !digit(byte)) || byte == '\\'; }
auto hex_digit(unsigned char byte) -> int {
    if (digit(byte))
        return byte - '0';
    const auto ch = lower(byte);
    return ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1;
}
auto escape(Cursor &cursor, String &output) -> bool {
    if (!cursor.take('\\') || cursor.end() || cursor.peek() == '\n' || cursor.peek() == '\r' ||
        cursor.peek() == '\f')
        return false;
    if (hex_digit(cursor.peek()) >= 0) {
        char32_t code {};
        for (unsigned count {}; count < 6 && hex_digit(cursor.peek()) >= 0; ++count, ++cursor.position)
            code = (code << 4) + char32_t(hex_digit(cursor.peek()));
        if (space(cursor.peek())) {
            if (cursor.take('\r'))
                cursor.take('\n');
            else
                ++cursor.position;
        }
        if (!code || (code >= 0xd800 && code <= 0xdfff) || code > 0x10ffff)
            code = U'\ufffd';
        output.push(code);
    } else {
        const auto start = cursor.position++;
        while ((cursor.peek() & 0xc0) == 0x80)
            ++cursor.position;
        output.push_str(cursor.view(start, cursor.position));
    }
    return true;
}
auto identifier(Cursor &cursor) -> Option<String> {
    if (!ident_start(cursor.peek()))
        return None();
    String ident;
    for (;;) {
        auto first = cursor.position;
        while (ident_char(cursor.peek()))
            ++cursor.position;
        if (cursor.position != first)
            ident.push_str(cursor.view(first, cursor.position));
        if (cursor.peek() != '\\')
            return Some(rstd::move(ident));
        if (!escape(cursor, ident))
            return None();
    }
}
auto quoted(Cursor &cursor) -> Option<String> {
    const auto quote = cursor.peek();
    if (quote != '\'' && quote != '"')
        return None();
    ++cursor.position;
    String result;
    while (!cursor.end()) {
        auto first = cursor.position;
        while (!cursor.end() && cursor.peek() != '\\' && cursor.peek() != quote &&
               cursor.peek() != '\n' && cursor.peek() != '\r' && cursor.peek() != '\f')
            ++cursor.position;
        result.push_str(cursor.view(first, cursor.position));
        if (cursor.take(quote))
            return Some(rstd::move(result));
        if (!escape(cursor, result))
            return None();
    }
    return None();
}

enum class Match { Tag,
                   Class,
                   Id,
                   Attribute,
                   Exact,
                   Includes,
                   Dash,
                   FirstChild,
                   LastChild,
                   Link };
enum class Relation { Descendant,
                      Child,
                      Adjacent };
struct Condition {
    Match match;
    String name, value;
};
struct Compound {
    Vec<Condition> conditions;
    Relation relation { Relation::Descendant };
};
struct Specificity {
    unsigned ids {}, classes {}, tags {};
    auto operator>(const Specificity &other) const -> bool {
        if (ids != other.ids)
            return ids > other.ids;
        if (classes != other.classes)
            return classes > other.classes;
        return tags > other.tags;
    }
};
struct Selector {
    Vec<Compound> compounds;
    Specificity weight;
};

auto attribute_condition(Cursor &cursor) -> Option<Condition> {
    cursor.skip_space();
    auto name = identifier(cursor);
    if (!name)
        return None();
    cursor.skip_space();
    if (cursor.take(']'))
        return Some(Condition { Match::Attribute, rstd::move(name).unwrap() });
    auto match = Match::Exact;
    if (cursor.take('~'))
        match = Match::Includes;
    else if (cursor.take('|'))
        match = Match::Dash;
    if (!cursor.take('='))
        return None();
    cursor.skip_space();
    auto value = cursor.peek() == '"' || cursor.peek() == '\'' ? quoted(cursor) : identifier(cursor);
    if (!value)
        return None();
    cursor.skip_space();
    if (!cursor.take(']'))
        return None();
    return Some(Condition { match, rstd::move(name).unwrap(), rstd::move(value).unwrap() });
}

auto parse_selector(Cursor &cursor) -> Option<Selector> {
    Selector selector;
    auto relation = Relation::Descendant;
    for (;;) {
        Compound compound;
        compound.relation = relation;
        bool present = cursor.take('*');
        if (!present && ident_start(cursor.peek())) {
            auto type = identifier(cursor);
            if (!type)
                return None();
            compound.conditions.push({ Match::Tag, rstd::move(type).unwrap() });
            ++selector.weight.tags;
            present = true;
        }
        for (;;) {
            if (cursor.take('[')) {
                auto condition = attribute_condition(cursor);
                if (!condition)
                    return None();
                compound.conditions.push(rstd::move(condition).unwrap());
                ++selector.weight.classes;
            } else if (cursor.take(':')) {
                auto name = identifier(cursor);
                if (!name)
                    return None();
                const auto word = name->as_str();
                if (same_keyword(word, "first-child"_str))
                    compound.conditions.push({ Match::FirstChild });
                else if (same_keyword(word, "last-child"_str))
                    compound.conditions.push({ Match::LastChild });
                else if (same_keyword(word, "link"_str))
                    compound.conditions.push({ Match::Link });
                else
                    return None();
                ++selector.weight.classes;
            } else if (cursor.peek() == '#' || cursor.peek() == '.') {
                const auto match = cursor.peek() == '#' ? Match::Id : Match::Class;
                ++cursor.position;
                auto name = identifier(cursor);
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
        if (cursor.take('>'))
            relation = Relation::Child;
        else if (cursor.take('+'))
            relation = Relation::Adjacent;
        else if (separated)
            relation = Relation::Descendant;
        else
            return None();
        cursor.skip_space();
    }
}

auto includes_word(ref<str> input, ref<str> target) -> bool {
    Cursor cursor { input };
    if (target->is_empty())
        return false;
    while (!cursor.end()) {
        cursor.skip_space();
        const auto start = cursor.position;
        while (!cursor.end() && !space(cursor.peek()))
            ++cursor.position;
        if (cursor.view(start, cursor.position) == target)
            return true;
    }
    return false;
}
auto element_sibling(const Document &doc, NodeId id, bool following) -> NodeId {
    const auto parent = doc.node(id).parent;
    if (parent == no_node)
        return no_node;
    NodeId previous = no_node;
    bool seen {};
    for (const auto child : doc.node(parent).children) {
        if (child == id) {
            if (!following)
                return previous;
            seen = true;
        } else if (doc.node(child).kind == NodeKind::Element) {
            if (seen)
                return child;
            previous = child;
        }
    }
    return no_node;
}
auto accept(const Condition &condition, const Document &doc, NodeId id) -> bool {
    const auto &node = doc.node(id);
    const auto name = condition.name.as_str();
    const auto wanted = condition.value.as_str();
    switch (condition.match) {
    case Match::Tag:
        return doc.names_equal(node.name.as_str(), name);
    case Match::Class:
        if (auto set = doc.attribute(id, "class"_str))
            return includes_word(*set, name);
        return false;
    case Match::Id:
        if (auto value = doc.attribute(id, "id"_str))
            return *value == name;
        return false;
    case Match::Attribute:
        return doc.attribute(id, name).is_some();
    case Match::Exact:
        if (auto value = doc.attribute(id, name))
            return *value == wanted;
        return false;
    case Match::Includes:
        if (auto value = doc.attribute(id, name))
            return includes_word(*value, wanted);
        return false;
    case Match::Dash:
        if (auto value = doc.attribute(id, name)) {
            if (*value == wanted)
                return true;
            return (*value)->len() > wanted->len() && byte_at(*value, wanted->len()) == '-' &&
                   part(*value, {}, wanted->len()) == wanted;
        }
        return false;
    case Match::FirstChild:
        return element_sibling(doc, id, false) == no_node;
    case Match::LastChild:
        return element_sibling(doc, id, true) == no_node;
    case Match::Link:
        return !node.link.is_empty();
    }
    return false;
}

auto matches_at(const Selector &selector, usize index, const Document &doc, NodeId id, unsigned &steps) -> bool {
    if (id == no_node || !steps || doc.node(id).kind != NodeKind::Element)
        return false;
    --steps;
    const auto &compound = selector.compounds[index];
    for (const auto &condition : compound.conditions)
        if (!accept(condition, doc, id))
            return false;
    if (index == usize())
        return true;
    const auto preceding = index - usize(1);
    if (compound.relation == Relation::Adjacent)
        return matches_at(selector, preceding, doc, element_sibling(doc, id, false), steps);
    auto parent = doc.node(id).parent;
    if (compound.relation == Relation::Child)
        return matches_at(selector, preceding, doc, parent, steps);
    while (parent != no_node && steps) {
        if (matches_at(selector, preceding, doc, parent, steps))
            return true;
        parent = doc.node(parent).parent;
    }
    return false;
}

auto matches(const Selector &selector, const Document &doc, NodeId id) -> bool {
    unsigned steps { 65536 };
    return matches_at(selector, selector.compounds.len() - usize(1), doc, id, steps);
}

enum class Property {
    Display,
    Color,
    Background,
    BorderColor,
    Width,
    Height,
    Indent,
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
    Size,
    Weight,
    Italic,
    LineHeight,
    WhiteSpace,
    Align,
    Direction,
    VerticalAlign,
    Decoration,
    ListStyle,
    Count,
};
using P = Property;
constexpr unsigned property_count = static_cast<unsigned>(P::Count);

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
    { "color"_str, P::Color },
    { "background-color"_str, P::Background },
    { "border-color"_str, P::BorderColor },
    { "width"_str, P::Width },
    { "height"_str, P::Height },
    { "text-indent"_str, P::Indent },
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
    { "font-family"_str, P::Family },
    { "font-size"_str, P::Size },
    { "font-weight"_str, P::Weight },
    { "font-style"_str, P::Italic },
    { "line-height"_str, P::LineHeight },
    { "white-space"_str, P::WhiteSpace },
    { "text-align"_str, P::Align },
    { "direction"_str, P::Direction },
    { "vertical-align"_str, P::VerticalAlign },
    { "text-decoration"_str, P::Decoration },
    { "list-style-type"_str, P::ListStyle },
};
constexpr Keyword<Display> displays[] {
    { "none"_str, Display::None },
    { "inline"_str, Display::Inline },
    { "block"_str, Display::Block },
    { "list-item"_str, Display::ListItem },
    { "table"_str, Display::Table },
    { "table-row"_str, Display::TableRow },
    { "table-cell"_str, Display::TableCell },
    { "table-row-group"_str, Display::TableRowGroup },
    { "table-header-group"_str, Display::TableRowGroup },
    { "table-footer-group"_str, Display::TableRowGroup },
    { "table-caption"_str, Display::TableCaption },
};
constexpr Keyword<WhiteSpace> whitespace_modes[] {
    { "normal"_str, WhiteSpace::Normal },
    { "pre"_str, WhiteSpace::Pre },
    { "nowrap"_str, WhiteSpace::NoWrap },
    { "pre-wrap"_str, WhiteSpace::PreWrap },
};
constexpr Keyword<TextAlign> alignments[] {
    { "start"_str, TextAlign::Start },
    { "end"_str, TextAlign::End },
    { "left"_str, TextAlign::Left },
    { "right"_str, TextAlign::Right },
    { "center"_str, TextAlign::Center },
    { "justify"_str, TextAlign::Justify },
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
constexpr Keyword<bool> border_styles[] {
    { "none"_str, false },
    { "hidden"_str, false },
    { "solid"_str, true },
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
    return property == P::Color ||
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
auto numeric(ref<str> value) -> Option<Decimal> {
    Cursor cursor { value };
    cursor.take('+') || cursor.take('-');
    const auto start = cursor.position;
    while (digit(cursor.peek()))
        ++cursor.position;
    const bool integral = cursor.position != start;
    if (cursor.take('.')) {
        const auto fraction = cursor.position;
        while (digit(cursor.peek()))
            ++cursor.position;
        if (!integral && cursor.position == fraction)
            return None();
    } else if (!integral) {
        return None();
    }
    const auto exponent = cursor.position;
    if (lower(cursor.peek()) == 'e') {
        ++cursor.position;
        cursor.take('+') || cursor.take('-');
        const auto first = cursor.position;
        while (digit(cursor.peek()))
            ++cursor.position;
        if (cursor.position == first)
            cursor.position = exponent;
    }
    // from_str accepts a leading sign; disallow partial conversions here.
    auto scalar = rstd::from_str<f64>(cursor.view({}, cursor.position));
    if (scalar.is_err())
        return None();
    const auto length = scalar.unwrap().to_primitive();
    if (!__builtin_isfinite(length) || __builtin_fabs(length) > 16'777'216)
        return None();
    return Some(Decimal { length, cursor.position });
}
auto length(ref<str> value, bool allow_auto = false) -> Option<Length> {
    if (allow_auto && same_keyword(value, "auto"_str))
        return Some(Length { 0, LengthUnit::Auto });
    auto number = numeric(value);
    if (!number)
        return None();
    const auto unit = part(value, number->length, value->len());
    if (unit->is_empty())
        return number->number == 0 ? Some(Length {}) : None<Length>();
    if (same_keyword(unit, "%"_str))
        return Some(Length { number->number, LengthUnit::Percent });
    if (same_keyword(unit, "em"_str))
        return Some(Length { number->number, LengthUnit::Em });
    if (auto ratio = lookup(unit, physical_units))
        return Some(Length { number->number * *ratio });
    return None();
}
auto computed_length(Length input, Scalar em_size) -> Length {
    if (input.unit == LengthUnit::Em)
        return { input.value * em_size, LengthUnit::Px };
    return input;
}
auto relative_length(Length input, Scalar em_size) -> Scalar {
    if (input.unit == LengthUnit::Percent)
        return input.value * em_size / 100;
    return computed_length(input, em_size).value;
}
auto as_border_width(ref<str> value) -> Option<Length> {
    if (auto width = lookup(value, border_widths))
        return Some(Length { *width });
    if (auto width = length(value); width && width->value >= 0 && width->unit != LengthUnit::Percent)
        return width;
    return None();
}
auto line_factor(ref<str> value) -> Option<Scalar> {
    if (auto amount = numeric(value); amount && amount->length == value->len() && amount->number >= 0)
        return Some(Scalar(amount->number));
    return None();
}
auto sequential_weight(ref<str> value) -> Option<unsigned> {
    if (auto amount = numeric(value); amount && amount->length == value->len() && amount->number >= 1 &&
                                      amount->number <= 1000 && __builtin_floor(amount->number) == amount->number)
        return Some(static_cast<unsigned>(amount->number));
    return None();
}

void scan_to(Cursor &cursor, ref<str> stops, bool stop_space = false) {
    unsigned parentheses {}, brackets {};
    unsigned char quote {};
    while (!cursor.end()) {
        const auto ch = cursor.peek();
        if (ch == '\\') {
            ++cursor.position;
            if (!cursor.end())
                ++cursor.position;
            continue;
        }
        if (quote) {
            if (ch == quote)
                quote = 0;
        } else if (ch == '\'' || ch == '"') {
            quote = ch;
        } else {
            if (!parentheses && !brackets) {
                if (stop_space && space(ch))
                    return;
                for (const auto stop : stops->as_bytes())
                    if (stop == u8(ch))
                        return;
            }
            if (ch == '(')
                ++parentheses;
            else if (ch == ')' && parentheses)
                --parentheses;
            else if (ch == '[')
                ++brackets;
            else if (ch == ']' && brackets)
                --brackets;
        }
        ++cursor.position;
    }
}

auto family(ref<str> value) -> Option<String> {
    Cursor cursor { value };
    cursor.skip_space();
    if (cursor.peek() == '\'' || cursor.peek() == '"') {
        auto word = quoted(cursor);
        cursor.skip_space();
        if (word && !word->is_empty() && (cursor.end() || cursor.peek() == ','))
            return word;
        return None();
    }
    String result;
    do {
        auto word = identifier(cursor);
        if (!word)
            return None();
        if (!result.is_empty())
            result.push_ascii(' ');
        result.push_str(word->as_str());
        if (!cursor.skip_space())
            break;
    } while (!cursor.end() && cursor.peek() != ',');
    if (cursor.end() || cursor.peek() == ',')
        return Some(rstd::move(result));
    return None();
}

struct Decorations {
    bool underline {}, strike {};
};
auto decorations(ref<str> value) -> Option<Decorations> {
    if (same_keyword(value, "none"_str))
        return Some(Decorations {});
    Cursor cursor { value };
    Decorations result;
    bool any {};
    while (!cursor.end()) {
        cursor.skip_space();
        const auto start = cursor.position;
        scan_to(cursor, ""_str, true);
        const auto word = cursor.view(start, cursor.position);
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

auto valid(Property property, ref<str> value) -> bool {
    if (value->is_empty())
        return false;
    if (resolution(value) != Resolution::Specified)
        return true;
    switch (property) {
    case P::Display:
        return lookup(value, displays).is_some();
    case P::Color:
    case P::Background:
    case P::BorderColor: {
        auto parsed = licolor::css::parse_color(value);
        return parsed.is_ok() && !parsed->system;
    }
    case P::MarginTop:
    case P::MarginRight:
    case P::MarginBottom:
    case P::MarginLeft:
        return length(value, true).is_some();
    case P::Indent:
        return length(value).is_some();
    case P::Width:
    case P::Height:
    case P::PaddingTop:
    case P::PaddingRight:
    case P::PaddingBottom:
    case P::PaddingLeft: {
        auto parsed = length(value, property == P::Width || property == P::Height);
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
        return lookup(value, italic_values).is_some();
    case P::LineHeight: {
        if (same_keyword(value, "normal"_str) || line_factor(value))
            return true;
        auto parsed = length(value);
        return parsed && parsed->value >= 0;
    }
    case P::WhiteSpace:
        return lookup(value, whitespace_modes).is_some();
    case P::Align:
        return lookup(value, alignments).is_some();
    case P::Direction:
        return lookup(value, directions).is_some();
    case P::VerticalAlign:
        return lookup(value, verticals).is_some();
    case P::Decoration:
        return decorations(value).is_some();
    case P::ListStyle:
        return lookup(value, marker_styles).is_some();
    case P::Count:
        return false;
    }
    return false;
}

struct Declaration {
    Property property;
    String value;
    bool important {};
};

void declare(Vec<Declaration> &output, Property property, ref<str> value, bool important) {
    if (valid(property, value))
        output.push({ property, String::make(value), important });
}

auto words(ref<str> source) -> Vec<ref<str>> {
    Cursor cursor { source };
    Vec<ref<str>> result;
    while (cursor.skip_space(), !cursor.end()) {
        const auto start = cursor.position;
        scan_to(cursor, ""_str, true);
        result.push(cursor.view(start, cursor.position));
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
    for (unsigned i {}; i < 4; ++i)
        if (!valid(Property(static_cast<unsigned>(top) + i), list[positions[i]]))
            return;
    for (unsigned i {}; i < 4; ++i)
        output.push({ Property(static_cast<unsigned>(top) + i), String::make(list[positions[i]]), important });
}

void border(Vec<Declaration> &output, ref<str> value, bool important, unsigned first, unsigned count) {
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
            } else if (!color_set && resolution(word) == Resolution::Specified && valid(P::BorderColor, word)) {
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
        declare(output, Property(static_cast<unsigned>(P::BorderTop) + i), width, important);
        declare(output, Property(static_cast<unsigned>(P::BorderTopStyle) + i), style, important);
    }
    declare(output, P::BorderColor, color, important);
}

void font(Vec<Declaration> &output, ref<str> value, bool important) {
    constexpr Property fields[] { P::Italic, P::Weight, P::Size, P::LineHeight, P::Family };
    if (resolution(value) != Resolution::Specified) {
        for (auto field : fields)
            declare(output, field, value, important);
        return;
    }
    auto italic = "normal"_str, weight = "normal"_str, size = ""_str, height = "normal"_str;
    bool italic_set {}, weight_set {};
    Cursor cursor { value };
    while (cursor.skip_space(), !cursor.end()) {
        const auto start = cursor.position;
        scan_to(cursor, "/"_str, true);
        auto word = cursor.view(start, cursor.position);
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
        } else if (valid(P::Size, word)) {
            size = word;
            break;
        } else {
            return;
        }
    }
    if (size->is_empty())
        return;
    cursor.skip_space();
    if (cursor.take('/')) {
        cursor.skip_space();
        const auto start = cursor.position;
        scan_to(cursor, ""_str, true);
        height = cursor.view(start, cursor.position);
        if (!valid(P::LineHeight, height))
            return;
    }
    cursor.skip_space();
    auto families = cursor.view(cursor.position, value->len());
    if (!family(families))
        return;
    const ref<str> values[] { italic, weight, size, height, families };
    for (unsigned i {}; i < sizeof(fields) / sizeof(*fields); ++i)
        declare(output, fields[i], values[i], important);
}

void assign(Vec<Declaration> &output, ref<str> name, ref<str> value, bool important) {
    if (auto property = lookup(name, properties)) {
        declare(output, *property, value, important);
    } else if (same_keyword(name, "margin"_str)) {
        edges(output, P::MarginTop, value, important);
    } else if (same_keyword(name, "padding"_str)) {
        edges(output, P::PaddingTop, value, important);
    } else if (same_keyword(name, "border-width"_str)) {
        edges(output, P::BorderTop, value, important);
    } else if (same_keyword(name, "border-style"_str)) {
        edges(output, P::BorderTopStyle, value, important);
    } else if (same_keyword(name, "border"_str)) {
        border(output, value, important, 0, 4);
    } else if (same_keyword(name, "border-top"_str)) {
        border(output, value, important, 0, 1);
    } else if (same_keyword(name, "border-right"_str)) {
        border(output, value, important, 1, 1);
    } else if (same_keyword(name, "border-bottom"_str)) {
        border(output, value, important, 2, 1);
    } else if (same_keyword(name, "border-left"_str)) {
        border(output, value, important, 3, 1);
    } else if (same_keyword(name, "background"_str)) {
        declare(output, P::Background, same_keyword(value, "none"_str) ? "transparent"_str : value, important);
    } else if (same_keyword(name, "list-style"_str)) {
        for (auto word : words(value))
            if (valid(P::ListStyle, word))
                declare(output, P::ListStyle, word, important);
    } else if (same_keyword(name, "font"_str)) {
        font(output, value, important);
    }
}

auto declarations(ref<str> source) -> Vec<Declaration> {
    Cursor cursor { source };
    Vec<Declaration> result;
    while (!cursor.end()) {
        const auto start = cursor.position;
        scan_to(cursor, ":;"_str);
        const auto name = trim(cursor.view(start, cursor.position));
        if (!cursor.take(':')) {
            cursor.take(';');
            continue;
        }
        const auto value_start = cursor.position;
        scan_to(cursor, ";!"_str);
        const auto value = trim(cursor.view(value_start, cursor.position));
        bool important {};
        if (cursor.take('!')) {
            const auto mark = cursor.position;
            scan_to(cursor, ";"_str);
            if (!same_keyword(trim(cursor.view(mark, cursor.position)), "important"_str)) {
                cursor.take(';');
                continue;
            }
            important = true;
        }
        cursor.take(';');
        Cursor property { name };
        auto decoded = identifier(property);
        if (decoded && property.end())
            assign(result, decoded->as_str(), value, important);
    }
    return result;
}

struct Rule {
    Vec<Selector> selectors;
    Vec<Declaration> declarations;
};

auto parse_rules(ref<str> source) -> Vec<Rule> {
    Cursor cursor { source };
    Vec<Rule> rules;
    while (cursor.skip_space(), !cursor.end()) {
        const auto mark = cursor.position;
        scan_to(cursor, "{;}"_str);
        const auto selector_source = trim(cursor.view(mark, cursor.position));
        if (!cursor.take('{')) {
            if (!cursor.end())
                ++cursor.position;
            continue;
        }
        const auto first = cursor.position;
        unsigned depth { 1 };
        while (!cursor.end() && depth) {
            scan_to(cursor, "{}"_str);
            if (cursor.take('{'))
                ++depth;
            else if (cursor.take('}'))
                --depth;
        }
        const auto last = depth == 0 ? cursor.position - usize(1) : cursor.position;
        if (selector_source->is_empty() || byte_at(selector_source, {}) == '@')
            continue;
        Cursor selectors { selector_source };
        Vec<Selector> parsed;
        bool success {};
        do {
            selectors.skip_space();
            auto selector = parse_selector(selectors);
            if (!selector)
                break;
            parsed.push(rstd::move(selector).unwrap());
            if (selectors.end()) {
                success = true;
                break;
            }
        } while (selectors.take(','));
        if (!success)
            continue;
        auto properties = declarations(cursor.view(first, last));
        if (!properties.is_empty())
            rules.push({ rstd::move(parsed), rstd::move(properties) });
    }
    return rules;
}

struct Winner {
    const Declaration *declaration {};
    Specificity weight;
    unsigned rank {};
    bool in_line {};
};

void offer(Winner *winners, const Vec<Declaration> &declarations, unsigned origin, Specificity weight = {},
           bool in_line = false) {
    for (const auto &declaration : declarations) {
        auto &winner = winners[static_cast<unsigned>(declaration.property)];
        const unsigned rank = origin == 2 && declaration.important ? 3 : origin;
        if (winner.declaration && (winner.rank > rank ||
                                   (winner.rank == rank && (winner.in_line != in_line ? winner.in_line : winner.weight > weight))))
            continue;
        winner = { &declaration, weight, rank, in_line };
    }
}

struct FontAndBorder {
    // A negative factor denotes a fixed line height.
    Scalar line_factor { -1 };
    bool borders[4] {};
};

auto border_index(Property property) -> unsigned {
    return static_cast<unsigned>(property) - static_cast<unsigned>(P::BorderTopStyle);
}

auto resolved_color(ref<str> text, Color inherited_color, Color current_color, bool foreground = false) -> Color {
    auto convert = [](Color source) {
        return licolor::css::Color { licolor::css::Space::Srgb,
                                     { f64(source.red / 255.0), f64(source.green / 255.0), f64(source.blue / 255.0) },
                                     f64(source.alpha / 255.0) };
    };
    auto parsed = licolor::css::parse_color(text);
    if (parsed.is_err())
        return current_color;
    auto value = licolor::css::resolve(parsed.unwrap(), { .current_color = Some(convert(current_color)), .inherited_color = Some(convert(inherited_color)), .for_color_property = foreground });
    if (value.is_err())
        return current_color;
    auto srgb = licolor::css::convert(value.unwrap(), licolor::css::Space::Srgb);
    auto byte = [](f64 channel) -> unsigned char {
        const auto scalar = channel.to_primitive();
        if (!__builtin_isfinite(scalar) || scalar <= 0)
            return 0;
        if (scalar >= 1)
            return 255;
        return static_cast<unsigned char>(scalar * 255 + .5);
    };
    return { byte(srgb.channels[0]), byte(srgb.channels[1]), byte(srgb.channels[2]), byte(srgb.alpha) };
}

void copy_property(Property property, ComputedStyle &style, FontAndBorder &metadata, const ComputedStyle &other,
                   const FontAndBorder &other_metadata) {
    switch (property) {
    case P::Display:
        style.display = other.display;
        break;
    case P::Color:
        style.color = other.color;
        break;
    case P::Background:
        style.background = other.background;
        break;
    case P::BorderColor:
        style.border_color = other.border_color;
        break;
    case P::Width:
        style.width = other.width;
        break;
    case P::Height:
        style.height = other.height;
        break;
    case P::Indent:
        style.text_indent = other.text_indent;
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
        metadata.borders[border_index(property)] = other_metadata.borders[border_index(property)];
        break;
    case P::Family:
        style.font_family = other.font_family.clone();
        break;
    case P::Size:
        style.font_size = other.font_size;
        break;
    case P::Weight:
        style.font_weight = other.font_weight;
        break;
    case P::Italic:
        style.italic = other.italic;
        break;
    case P::LineHeight:
        metadata.line_factor = other_metadata.line_factor;
        style.line_height = metadata.line_factor < 0 ? other.line_height : metadata.line_factor * style.font_size;
        break;
    case P::WhiteSpace:
        style.white_space = other.white_space;
        break;
    case P::Align:
        style.text_align = other.text_align;
        break;
    case P::Direction:
        style.direction = other.direction;
        break;
    case P::VerticalAlign:
        style.vertical_align = other.vertical_align;
        break;
    case P::Decoration:
        style.underline = other.underline;
        style.strike = other.strike;
        break;
    case P::ListStyle:
        style.list_style = other.list_style;
        break;
    case P::Count:
        break;
    }
}

void set_property(Property property, ComputedStyle &style, FontAndBorder &metadata, ref<str> value,
                  const ComputedStyle &parent) {
    auto dimension = [&] {
        return computed_length(length(value, true).unwrap(), style.font_size);
    };
    auto border_width = [&] {
        return computed_length(as_border_width(value).unwrap(), style.font_size);
    };
    switch (property) {
    case P::Display:
        style.display = lookup(value, displays).unwrap();
        break;
    case P::Color:
        style.color = resolved_color(value, parent.color, style.color, true);
        break;
    case P::Background:
        style.background = resolved_color(value, parent.color, style.color);
        break;
    case P::BorderColor:
        style.border_color = resolved_color(value, parent.color, style.color);
        break;
    case P::Width:
        style.width = dimension();
        break;
    case P::Height:
        style.height = dimension();
        break;
    case P::Indent:
        style.text_indent = dimension();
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
        metadata.borders[border_index(property)] = lookup(value, border_styles).unwrap();
        break;
    case P::Family:
        style.font_family = family(value).unwrap();
        break;
    case P::Size:
        if (auto fixed = lookup(value, font_sizes))
            style.font_size = *fixed;
        else if (same_keyword(value, "larger"_str))
            style.font_size = parent.font_size * 1.2;
        else if (same_keyword(value, "smaller"_str))
            style.font_size = parent.font_size / 1.2;
        else
            style.font_size = relative_length(length(value).unwrap(), parent.font_size);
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
        style.italic = lookup(value, italic_values).unwrap();
        break;
    case P::LineHeight:
        if (same_keyword(value, "normal"_str))
            style.line_height = 0;
        else if (auto factor = line_factor(value)) {
            metadata.line_factor = *factor;
            style.line_height = style.font_size * *factor;
        } else
            style.line_height = relative_length(length(value).unwrap(), style.font_size);
        break;
    case P::WhiteSpace:
        style.white_space = lookup(value, whitespace_modes).unwrap();
        break;
    case P::Align:
        style.text_align = lookup(value, alignments).unwrap();
        break;
    case P::Direction:
        style.direction = lookup(value, directions).unwrap();
        break;
    case P::VerticalAlign:
        style.vertical_align = lookup(value, verticals).unwrap();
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
    case P::Count:
        break;
    }
}
} // namespace

struct StyleSheet::State {
    StyleOrigin origin;
    Vec<Rule> rules;
};

StyleSheet::StyleSheet(Box<State> state) : state_(rstd::move(state)) {}
StyleSheet::~StyleSheet() = default;
StyleSheet::StyleSheet(StyleSheet &&) noexcept = default;
auto StyleSheet::operator=(StyleSheet &&) noexcept -> StyleSheet & = default;

auto StyleSheet::parse(ref<str> css, StyleOrigin origin) -> Result<StyleSheet, Error> {
    auto source = clean(css);
    return Ok(StyleSheet(Box<State>::make(State { origin, parse_rules(source.as_str()) })));
}

auto compute_styles(const Document &document, slice<StyleSheet> sheets) -> Result<Vec<ComputedStyle>, Error> {
    Vec<ComputedStyle> styles;
    Vec<FontAndBorder> flags;
    const auto nodes = document.nodes();
    ComputedStyle defaults;
    defaults.border_width = { { 3 }, { 3 }, { 3 }, { 3 } };
    const FontAndBorder default_flags;
    for (usize i {}; i < nodes.len(); ++i) {
        const auto id = static_cast<NodeId>(i.to_primitive());
        const auto &node = nodes[i];
        if (node.parent != no_node && usize(node.parent) >= i)
            return Err(Error::InvalidInput);
        const auto &parent = node.parent == no_node ? defaults : styles[usize(node.parent)];
        const auto &parent_flags = node.parent == no_node ? default_flags : flags[usize(node.parent)];
        Vec<Declaration> hints, in_line;
        Winner winners[property_count];
        if (node.kind == NodeKind::Element) {
            for (const auto &sheet : sheets) {
                const auto origin = sheet.state_->origin == StyleOrigin::Author ? 2u : 0u;
                for (const auto &rule : sheet.state_->rules) {
                    Option<Specificity> weight;
                    for (const auto &selector : rule.selectors)
                        if ((!weight || selector.weight > *weight) && matches(selector, document, id))
                            weight = Some(Specificity(selector.weight));
                    if (weight)
                        offer(winners, rule.declarations, origin, *weight);
                }
            }
            if (!node.hint.is_empty()) {
                auto source = clean(node.hint.as_str());
                hints = declarations(source.as_str());
                offer(winners, hints, 1);
            }
            if (auto css = document.attribute(id, "style"_str)) {
                auto source = clean(*css);
                in_line = declarations(source.as_str());
                offer(winners, in_line, 2, {}, true);
            }
        }

        ComputedStyle style;
        FontAndBorder metadata;
        auto apply = [&](Property property) {
            const auto *declaration = winners[static_cast<unsigned>(property)].declaration;
            const auto resolved = declaration ? resolution(declaration->value.as_str()) : Resolution::Unset;
            if (resolved == Resolution::Specified)
                set_property(property, style, metadata, declaration->value.as_str(), parent);
            else if (resolved == Resolution::Inherit || (resolved == Resolution::Unset && inherited(property)))
                copy_property(property, style, metadata, parent, parent_flags);
            else if (property == P::BorderColor)
                style.border_color = style.color;
            else
                copy_property(property, style, metadata, defaults, default_flags);
        };
        apply(P::Size);
        apply(P::Color);
        for (unsigned p {}; p < property_count; ++p) {
            const auto property = Property(p);
            if (property != P::Size && property != P::Color)
                apply(property);
        }
        if (!metadata.borders[0])
            style.border_width.top = {};
        if (!metadata.borders[1])
            style.border_width.right = {};
        if (!metadata.borders[2])
            style.border_width.bottom = {};
        if (!metadata.borders[3])
            style.border_width.left = {};
        if (node.kind == NodeKind::Document)
            style.display = Display::Block;
        else if (node.kind == NodeKind::Text)
            style.vertical_align = parent.vertical_align;
        // An inline descendant cannot remove an ancestor's propagated decoration.
        style.underline |= parent.underline;
        style.strike |= parent.strike;
        styles.push(rstd::move(style));
        flags.push(rstd::move(metadata));
    }
    return Ok(rstd::move(styles));
}
} // namespace veccss
