module veccss;
import :html.document;
import :html.tokenizer;
using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html {
namespace {
using detail::ForeignMode;
using detail::TextMode;
using detail::Token;
using detail::Tokenizer;
using detail::TokenKind;

constexpr usize max_input { 16 * 1024 * 1024 }, max_nodes { 262144 }, max_depth { 256 };
constexpr auto default_css = R"css(
html, body, div, p, blockquote, address, center, form, fieldset, pre, noscript,
article, aside, footer, header, main, nav, section, figure, figcaption, search,
noframes, frameset, dl, dt, dd, ol, ul, dir, menu, hr, h1, h2, h3, h4, h5, h6 { display:block; }
head, title, style, script, meta, base, link, frame, param, template { display:none; }
input, textarea, select, button { display:inline-block; font:13.333333px Arial; background:white; color:black; border:1px solid #767676; text-align:start; text-indent:0; }
input { border:2px inset #767676; padding:1px 2px; }
progress { display:inline-block; box-sizing:border-box; width:10em; height:1em; vertical-align:-0.2em; }
progress::-webkit-progress-bar { background:gray; }
progress::-webkit-progress-value { background:green; }
input[type=hidden], [hidden] { display:none; }
input[type=checkbox], input[type=radio] { width:13px; height:13px; box-sizing:border-box; border:1px solid #767676; padding:0; }
input[type=checkbox] { margin:3px 3px 3px 4px; }
input[type=radio] { border-radius:50%; margin:3px 3px 0 5px; }
select, input[type=search] { box-sizing:border-box; }
button, input[type=button], input[type=submit], input[type=reset] { box-sizing:border-box; background:#efefef; padding:1px 6px; border:2px outset; text-align:center; }
body { margin:8px; }
dialog, [popover] { display:block; position:absolute; background:white; color:black; border:2px solid black; padding:1em; }
dialog:not([open]):not(:popover-open), [popover]:not(:popover-open):not(dialog[open]) { display:none; }
p, blockquote, pre, dl, ol, ul, dir, menu { margin:1em 0; }
dd { margin-left:2em; }
blockquote { margin-left:2em; margin-right:2em; }
address, i, em, cite, dfn, var { font-style:italic; }
b, strong, th { font-weight:bold; }
h1, h2, h3, h4, h5, h6 { font-weight:bold; margin:0.67em 0; }
h1 { font-size:2em; }
h2 { font-size:1.5em; }
h3 { font-size:1.17em; }
h5 { font-size:0.83em; }
h6 { font-size:0.67em; }
big { font-size:1.2em; }
small, sub, sup { font-size:0.83em; }
sub { vertical-align:sub; }
sup { vertical-align:super; }
tt, code, kbd, samp, pre { font-family:monospace; }
pre { white-space:pre; }
textarea { font-family:monospace; white-space:pre-wrap; overflow-wrap:break-word; padding:2px; overflow:auto; }
u, a[href] { text-decoration:underline; }
s, strike, del { text-decoration:line-through; }
a[href] { color:#0000ee; }
center { text-align:center; }
ul, dir, menu, ol { padding-left:2em; }
ul, dir, menu { list-style-type:disc; }
ol { list-style-type:decimal; }
ol ol, ul ul, ul ol, ol ul { margin-top:0; margin-bottom:0; }
li { display:list-item; }
iframe { border:2px inset; }
table { display:table; box-sizing:border-box; border-spacing:2px; border-collapse:separate; text-indent:initial; }
caption { display:table-caption; text-align:center; }
colgroup { display:table-column-group; }
col { display:table-column; }
thead { display:table-header-group; }
tbody { display:table-row-group; }
tfoot { display:table-footer-group; }
tr { display:table-row; }
td, th { display:table-cell; padding:1px; }
thead, tbody, tfoot, table > tr { vertical-align:middle; }
tr, td, th { vertical-align:inherit; }
thead, tbody, tfoot, tr { border-color:inherit; }
td[nowrap], th[nowrap] { white-space:nowrap; }
th { text-align:center; }
hr { margin:0.5em auto; border-top:1px solid #888; }
)css"_str;

auto size(ref<str> text) -> usize { return text->len(); }
auto byte(ref<str> text, usize offset) -> unsigned {
    return offset < size(text) ? text->as_bytes()[offset].to_primitive() : 0;
}
auto cut(ref<str> text, usize first, usize last) -> ref<str> {
    return text[Range<usize> { first, last }];
}
auto white(unsigned c) -> bool { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
auto lower(unsigned c) -> unsigned { return c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c; }
auto digit(unsigned c) -> bool { return c >= '0' && c <= '9'; }

auto same_ascii(ref<str> a, ref<str> b) -> bool {
    if (size(a) != size(b))
        return false;
    for (usize i {}; i < size(a); ++i)
        if (lower(byte(a, i)) != lower(byte(b, i)))
            return false;
    return true;
}

auto lower_name(ref<str> name) -> String {
    String result;
    auto chars = name->chars();
    while (auto c = chars.next())
        result.push(char32_t(lower(c->to_primitive())));
    return result;
}

auto trim(ref<str> text) -> ref<str> {
    auto end = size(text);
    usize first {};
    while (first < end && white(byte(text, first)))
        ++first;
    while (end > first && white(byte(text, end - usize(1))))
        --end;
    return cut(text, first, end);
}

auto among(ref<str> name, initializer_list<ref<str>> values) -> bool {
    for (auto value : values)
        if (name == value)
            return true;
    return false;
}

auto text_mode(ref<str> name, bool scripting) -> TextMode {
    if (name == "plaintext"_str)
        return TextMode::PlainText;
    if (name == "title"_str || name == "textarea"_str)
        return TextMode::Rcdata;
    if ((scripting && name == "noscript"_str) ||
        among(name, { "style"_str, "script"_str, "xmp"_str, "iframe"_str, "noembed"_str, "noframes"_str }))
        return TextMode::RawText;
    return TextMode::Data;
}

auto integer(ref<str> text) -> Option<int> {
    text = trim(text);
    if (text->is_empty())
        return None();
    const bool negative = byte(text, usize()) == '-';
    const usize first(negative || byte(text, usize()) == '+');
    if (first == size(text))
        return None();
    unsigned value {};
    for (auto i = first; i < size(text); ++i) {
        const auto c = byte(text, i);
        if (!digit(c) || value > 214748364u || (value == 214748364u && c > '7'))
            return None();
        value = value * 10 + c - '0';
    }
    return Some(negative ? -int(value) : int(value));
}

void hint(String &css, ref<str> name, ref<str> value) {
    if (value->is_empty() || value->contains(";"_str) || value->contains("{"_str) ||
        value->contains("}"_str) || value->contains("!"_str) || value->contains("/*"_str))
        return;
    css.push_str(name);
    css.push_ascii(':');
    css.push_str(value);
    css.push_ascii(';');
}

void hint_length(String &css, ref<str> property, ref<str> value, bool percent = true) {
    value = trim(value);
    if (value->is_empty())
        return;
    const auto relative = percent && byte(value, size(value) - usize(1)) == '%';
    auto number = integer(relative ? cut(value, usize(), size(value) - usize(1)) : value);
    if (!number || *number < 0)
        return;
    auto normalized = rstd::format("{}{}", *number, relative ? "%"_str : "px"_str);
    hint(css, property, normalized.as_str());
}

// Only absolute dimensions participate in an image's aspect-ratio hint.
auto hint_dimension(String &css, ref<str> property, ref<str> value, bool nonzero = false) -> Option<ref<str>> {
    value = trim(value);
    usize position {};
    while (digit(byte(value, position)))
        ++position;
    if (position == usize())
        return None();
    auto end = position;
    if (byte(value, position) == '.') {
        ++position;
        while (digit(byte(value, position)))
            end = ++position;
    }
    const auto number = cut(value, {}, end);
    if (nonzero) {
        usize i {};
        while (i < end && (byte(number, i) == '0' || byte(number, i) == '.'))
            ++i;
        if (i == end)
            return None();
    }
    const bool percentage = byte(value, position) == '%';
    auto dimension = rstd::format("{}{}", number, percentage ? "%"_str : "px"_str);
    hint(css, property, dimension.as_str());
    return percentage ? None<ref<str>>() : Some(ref<str>(number));
}

auto role_for(ref<str> name) -> ContentRole {
    if (name == "input"_str)
        return ContentRole::TextInput;
    if (name == "textarea"_str)
        return ContentRole::TextArea;
    if (name == "select"_str)
        return ContentRole::Select;
    if (name == "progress"_str)
        return ContentRole::Progress;
    if (name == "img"_str || name == "canvas"_str)
        return ContentRole::Image;
    if (name == "iframe"_str)
        return ContentRole::Frame;
    if (name == "br"_str)
        return ContentRole::LineBreak;
    return ContentRole::Normal;
}

auto is_void(ref<str> tag) -> bool {
    return among(tag, { "area"_str, "base"_str, "basefont"_str, "bgsound"_str, "br"_str, "col"_str, "embed"_str, "frame"_str, "hr"_str, "img"_str, "input"_str, "keygen"_str, "link"_str, "meta"_str, "param"_str, "source"_str, "track"_str, "wbr"_str });
}

auto leading_integer(ref<str> value) -> Option<int> {
    value = trim(value);
    const auto first = usize(byte(value, {}) == '+' || byte(value, {}) == '-');
    auto end = first;
    while (digit(byte(value, end)))
        ++end;
    return integer(cut(value, {}, end));
}

auto table_span(ref<str> value, Index minimum, Index maximum) -> Index {
    value = trim(value);
    const bool negative = byte(value, {}) == '-';
    auto i = usize(negative || byte(value, {}) == '+');
    if (!digit(byte(value, i)))
        return 1;
    Index parsed {};
    while (digit(byte(value, i)) && parsed < maximum)
        parsed = parsed * 10 + byte(value, i++) - '0';
    if (negative && parsed)
        return 1;
    return rstd::cmp::min(maximum, rstd::cmp::max(minimum, parsed));
}

auto canvas_dimension(ref<str> value, int fallback) -> Scalar {
    auto parsed = leading_integer(value);
    return parsed && *parsed >= 0 ? *parsed : fallback;
}

void table_attributes(Document &tree, NodeId id, String &css) {
    auto attr = [&](ref<str> key) {
        return tree.node(id).attribute(key).unwrap_or(""_str);
    };
    TableHints hints;
    hint_length(css, "border-spacing"_str, attr("cellspacing"_str), false);
    hint_length(hints.cell, "padding"_str, attr("cellpadding"_str), false);
    const auto rules = lower_name(attr("rules"_str));
    const auto frame = lower_name(attr("frame"_str));
    const auto rule = rules.as_str();
    const bool has_rules = among(rule, { "none"_str, "groups"_str, "rows"_str, "cols"_str, "all"_str });
    if (has_rules) {
        css.push_str("border-collapse:collapse;border-style:hidden;"_str);
        hints.cell.push_str("border-width:1px;border-color:black;"_str);
        hint(hints.cell, "border-style"_str, rule == "all"_str ? "solid"_str : rule == "cols"_str ? "none solid"_str
                                                                                                  : "none"_str);
        if (rule == "rows"_str)
            hints.row.push_str("border-width:1px;border-style:solid none;"_str);
        if (rule == "groups"_str) {
            hints.section.push_str("border-width:1px;border-style:solid none;"_str);
            hints.column_group.push_str("border-width:1px;border-style:none solid;"_str);
        }
    }
    if (auto border = tree.node(id).attribute("border"_str)) {
        auto amount = leading_integer(*border).unwrap_or(1);
        if (amount < 0)
            amount = 1;
        hint(css, "border-width"_str, rstd::format("{}px", amount).as_str());
        if (amount) {
            css.push_str("border-style:outset;"_str);
            if (!has_rules)
                hints.cell.push_str("border-width:1px;border-style:inset;"_str);
        }
    }
    auto edges = ""_str;
    const auto side = frame.as_str();
    if (side == "void"_str)
        edges = "hidden"_str;
    else if (side == "above"_str)
        edges = "outset hidden hidden"_str;
    else if (side == "below"_str)
        edges = "hidden hidden outset"_str;
    else if (side == "hsides"_str)
        edges = "outset hidden"_str;
    else if (side == "lhs"_str)
        edges = "hidden hidden hidden outset"_str;
    else if (side == "rhs"_str)
        edges = "hidden outset hidden hidden"_str;
    else if (side == "vsides"_str)
        edges = "hidden outset"_str;
    else if (side == "box"_str || side == "border"_str)
        edges = "outset"_str;
    if (!edges->is_empty()) {
        if (!tree.node(id).attribute("border"_str))
            css.push_str("border-width:1px;"_str);
        hint(css, "border-style"_str, edges);
    }
    if (has_rules || !edges->is_empty())
        css.push_str("border-color:black;"_str);
    hint(css, "border-color"_str, attr("bordercolor"_str));
    tree.set_table_hints(id, rstd::move(hints));
}

void update_element(Document &tree, NodeId id) {
    if (!tree.node(id).is_html())
        return;
    const auto tag = tree.node(id).name.as_str();
    auto attr = [&](ref<str> key) {
        return tree.node(id).attribute(key).unwrap_or(""_str);
    };
    if (tag == "a"_str) {
        tree.set_link(id, attr("href"_str));
    } else if (tag == "img"_str) {
        tree.set_resource(id, attr("src"_str));
    } else if (tag == "canvas"_str) {
        tree.set_local_image(id, { canvas_dimension(attr("width"_str), 300), canvas_dimension(attr("height"_str), 150) });
    } else if (tag == "ol"_str) {
        tree.set_list_start(id, integer(attr("start"_str)).unwrap_or(1));
    } else if (tag == "li"_str) {
        tree.set_list_value(id, integer(attr("value"_str)));
    } else if (among(tag, { "td"_str, "th"_str })) {
        tree.set_table_span(id, table_span(attr("colspan"_str), 1, 1000), table_span(attr("rowspan"_str), 0, 65534));
    } else if (among(tag, { "col"_str, "colgroup"_str })) {
        tree.set_table_span(id, table_span(attr("span"_str), 1, 1000), 1);
    }

    String css;
    const auto align = lower_name(trim(attr("align"_str)));
    const auto direction = lower_name(trim(attr("dir"_str)));
    if (among(direction.as_str(), { "ltr"_str, "rtl"_str }))
        hint(css, "direction"_str, direction.as_str());
    if (tag == "img"_str) {
        if (among(align.as_str(), { "top"_str, "middle"_str, "bottom"_str }))
            hint(css, "vertical-align"_str, align.as_str());
    } else if (tag == "table"_str && align.as_str() == "center"_str) {
        css.push_str("margin-left:auto;margin-right:auto;"_str);
    } else if (among(tag, { "thead"_str, "tbody"_str, "tfoot"_str, "tr"_str, "td"_str, "th"_str }) &&
               among(align.as_str(), { "absmiddle"_str, "middle"_str })) {
        hint(css, "text-align"_str, "center"_str);
    } else if (among(align.as_str(), { "left"_str, "right"_str, "center"_str, "justify"_str })) {
        hint(css, "text-align"_str, align.as_str());
    }

    hint(css, "background-color"_str, attr("bgcolor"_str));
    if (tag == "body"_str)
        hint(css, "color"_str, attr("text"_str));
    if (tag == "img"_str || tag == "iframe"_str) {
        const auto width = hint_dimension(css, "width"_str, attr("width"_str));
        const auto height = hint_dimension(css, "height"_str, attr("height"_str));
        if (tag == "iframe"_str) {
            if (auto border = tree.node(id).attribute("frameborder"_str); border && !leading_integer(*border).unwrap_or(0))
                hint(css, "border-width"_str, "0px"_str);
        } else if (width && height) {
            auto ratio = rstd::format("auto {} / {}", *width, *height);
            hint(css, "aspect-ratio"_str, ratio.as_str());
        }
    } else if (among(tag, { "table"_str, "td"_str, "th"_str, "col"_str, "colgroup"_str })) {
        hint_dimension(css, "width"_str, attr("width"_str), true);
        hint_dimension(css, "height"_str, attr("height"_str));
    } else if (tag == "hr"_str) {
        hint_length(css, "width"_str, attr("width"_str));
        hint_length(css, "height"_str, attr("height"_str));
    }
    if (tag == "font"_str || tag == "basefont"_str) {
        hint(css, "font-family"_str, attr("face"_str));
        hint(css, "color"_str, attr("color"_str));
        auto attr_size = trim(attr("size"_str));
        if (auto font_size = integer(attr_size)) {
            const auto relative = byte(attr_size, usize()) == '+' || byte(attr_size, usize()) == '-';
            const auto scale = relative ? 3 + rstd::cmp::min(4, rstd::cmp::max(-2, *font_size)) : *font_size;
            constexpr ref<str> sizes[] { "0.625em"_str, "0.8125em"_str, "1em"_str, "1.125em"_str, "1.5em"_str, "2em"_str, "3em"_str };
            hint(css, "font-size"_str, sizes[rstd::cmp::min(7, rstd::cmp::max(1, scale)) - 1]);
        }
    }
    if (among(tag, { "ol"_str, "ul"_str, "li"_str })) {
        const auto type = trim(attr("type"_str));
        const auto marker = type == "1"_str                                           ? "decimal"_str
                            : type == "a"_str                                         ? "lower-alpha"_str
                            : type == "A"_str                                         ? "upper-alpha"_str
                            : type == "i"_str                                         ? "lower-roman"_str
                            : type == "I"_str                                         ? "upper-roman"_str
                            : among(type, { "disc"_str, "circle"_str, "square"_str }) ? type
                                                                                      : ""_str;
        hint(css, "list-style-type"_str, marker);
    }
    if (tag == "tr"_str)
        hint_length(css, "height"_str, attr("height"_str));
    if (among(tag, { "thead"_str, "tbody"_str, "tfoot"_str, "td"_str, "th"_str, "tr"_str })) {
        const auto valign = lower_name(trim(attr("valign"_str)));
        if (among(valign.as_str(), { "top"_str, "middle"_str, "bottom"_str, "baseline"_str }))
            hint(css, "vertical-align"_str, valign.as_str());
    }
    if (tag == "img"_str) {
        if (auto border = tree.node(id).attribute("border"_str)) {
            const auto length = (*border)->is_empty() || same_ascii(*border, "border"_str) ? "1"_str : *border;
            hint_length(css, "border-width"_str, length, false);
            css.push_str("border-style:solid;"_str);
        }
    }
    if (tag == "table"_str)
        table_attributes(tree, id, css);
    tree.set_hint(id, css.as_str());
}

auto doctype_mode(const Token &token) -> CompatibilityMode {
    if (token.force_quirks || token.value.as_str() != "html"_str ||
        same_ascii(token.system_id.as_str(), "http://www.ibm.com/data/dtd/v11/ibmxhtml1-transitional.dtd"_str))
        return CompatibilityMode::Quirks;
    if (token.public_id.is_empty())
        return CompatibilityMode::NoQuirks;
    const auto normalized = lower_name(token.public_id.as_str());
    const auto id = normalized.as_str();
    if (among(id, { "-//w3o//dtd w3 html strict 3.0//en//"_str, "-/w3c/dtd html 4.0 transitional/en"_str, "html"_str }))
        return CompatibilityMode::Quirks;
    // Legacy public identifier prefixes from the HTML initial insertion mode.
    static constexpr ref<str> quirky[] {
        "+//silmaril//dtd html pro v0r11 19970101//"_str,
        "-//as//dtd html 3.0 aswedit + extensions//"_str,
        "-//advasoft ltd//dtd html 3.0 aswedit + extensions//"_str,
        "-//ietf//dtd html 2.0 level 1//"_str,
        "-//ietf//dtd html 2.0 level 2//"_str,
        "-//ietf//dtd html 2.0 strict level 1//"_str,
        "-//ietf//dtd html 2.0 strict level 2//"_str,
        "-//ietf//dtd html 2.0 strict//"_str,
        "-//ietf//dtd html 2.0//"_str,
        "-//ietf//dtd html 2.1e//"_str,
        "-//ietf//dtd html 3.0//"_str,
        "-//ietf//dtd html 3.2 final//"_str,
        "-//ietf//dtd html 3.2//"_str,
        "-//ietf//dtd html 3//"_str,
        "-//ietf//dtd html level 0//"_str,
        "-//ietf//dtd html level 1//"_str,
        "-//ietf//dtd html level 2//"_str,
        "-//ietf//dtd html level 3//"_str,
        "-//ietf//dtd html strict level 0//"_str,
        "-//ietf//dtd html strict level 1//"_str,
        "-//ietf//dtd html strict level 2//"_str,
        "-//ietf//dtd html strict level 3//"_str,
        "-//ietf//dtd html strict//"_str,
        "-//ietf//dtd html//"_str,
        "-//metrius//dtd metrius presentational//"_str,
        "-//microsoft//dtd internet explorer 2.0 html strict//"_str,
        "-//microsoft//dtd internet explorer 2.0 html//"_str,
        "-//microsoft//dtd internet explorer 2.0 tables//"_str,
        "-//microsoft//dtd internet explorer 3.0 html strict//"_str,
        "-//microsoft//dtd internet explorer 3.0 html//"_str,
        "-//microsoft//dtd internet explorer 3.0 tables//"_str,
        "-//netscape comm. corp.//dtd html//"_str,
        "-//netscape comm. corp.//dtd strict html//"_str,
        "-//o'reilly and associates//dtd html 2.0//"_str,
        "-//o'reilly and associates//dtd html extended 1.0//"_str,
        "-//o'reilly and associates//dtd html extended relaxed 1.0//"_str,
        "-//sq//dtd html 2.0 hotmetal + extensions//"_str,
        "-//softquad software//dtd hotmetal pro 6.0::19990601::extensions to html 4.0//"_str,
        "-//softquad//dtd hotmetal pro 4.0::19971010::extensions to html 4.0//"_str,
        "-//spyglass//dtd html 2.0 extended//"_str,
        "-//sun microsystems corp.//dtd hotjava html//"_str,
        "-//sun microsystems corp.//dtd hotjava strict html//"_str,
        "-//w3c//dtd html 3 1995-03-24//"_str,
        "-//w3c//dtd html 3.2 draft//"_str,
        "-//w3c//dtd html 3.2 final//"_str,
        "-//w3c//dtd html 3.2//"_str,
        "-//w3c//dtd html 3.2s draft//"_str,
        "-//w3c//dtd html 4.0 frameset//"_str,
        "-//w3c//dtd html 4.0 transitional//"_str,
        "-//w3c//dtd html experimental 19960712//"_str,
        "-//w3c//dtd html experimental 970421//"_str,
        "-//w3c//dtd w3 html//"_str,
        "-//w3o//dtd w3 html 3.0//"_str,
        "-//webtechs//dtd mozilla html 2.0//"_str,
        "-//webtechs//dtd mozilla html//"_str,
    };
    for (const auto prefix : quirky)
        if (id->starts_with(prefix))
            return CompatibilityMode::Quirks;
    if (id->starts_with("-//w3c//dtd html 4.01 transitional//"_str) || id->starts_with("-//w3c//dtd html 4.01 frameset//"_str))
        return token.system_id.is_empty() ? CompatibilityMode::Quirks : CompatibilityMode::LimitedQuirks;
    if (id->starts_with("-//w3c//dtd xhtml 1.0 transitional//"_str) || id->starts_with("-//w3c//dtd xhtml 1.0 frameset//"_str))
        return CompatibilityMode::LimitedQuirks;
    return CompatibilityMode::NoQuirks;
}

auto metadata(ref<str> tag) -> bool {
    return among(tag, { "base"_str, "basefont"_str, "bgsound"_str, "link"_str, "meta"_str, "noframes"_str, "script"_str, "style"_str, "template"_str, "title"_str });
}

// The HTML tokenizer lowercases token names before the namespace is known.
auto svg_case(ref<str> key, bool attribute) -> ref<str> {
    static constexpr ref<str> tags[] {
        "altGlyph"_str,
        "altGlyphDef"_str,
        "altGlyphItem"_str,
        "animateColor"_str,
        "animateMotion"_str,
        "animateTransform"_str,
        "clipPath"_str,
        "feBlend"_str,
        "feColorMatrix"_str,
        "feComponentTransfer"_str,
        "feComposite"_str,
        "feConvolveMatrix"_str,
        "feDiffuseLighting"_str,
        "feDisplacementMap"_str,
        "feDistantLight"_str,
        "feDropShadow"_str,
        "feFlood"_str,
        "feFuncA"_str,
        "feFuncB"_str,
        "feFuncG"_str,
        "feFuncR"_str,
        "feGaussianBlur"_str,
        "feImage"_str,
        "feMerge"_str,
        "feMergeNode"_str,
        "feMorphology"_str,
        "feOffset"_str,
        "fePointLight"_str,
        "feSpecularLighting"_str,
        "feSpotLight"_str,
        "feTile"_str,
        "feTurbulence"_str,
        "foreignObject"_str,
        "glyphRef"_str,
        "linearGradient"_str,
        "radialGradient"_str,
        "textPath"_str,
    };
    static constexpr ref<str> attributes[] {
        "attributeName"_str,
        "attributeType"_str,
        "baseFrequency"_str,
        "baseProfile"_str,
        "calcMode"_str,
        "clipPathUnits"_str,
        "diffuseConstant"_str,
        "edgeMode"_str,
        "filterUnits"_str,
        "glyphRef"_str,
        "gradientTransform"_str,
        "gradientUnits"_str,
        "kernelMatrix"_str,
        "kernelUnitLength"_str,
        "keyPoints"_str,
        "keySplines"_str,
        "keyTimes"_str,
        "lengthAdjust"_str,
        "limitingConeAngle"_str,
        "markerHeight"_str,
        "markerUnits"_str,
        "markerWidth"_str,
        "maskContentUnits"_str,
        "maskUnits"_str,
        "numOctaves"_str,
        "pathLength"_str,
        "patternContentUnits"_str,
        "patternTransform"_str,
        "patternUnits"_str,
        "pointsAtX"_str,
        "pointsAtY"_str,
        "pointsAtZ"_str,
        "preserveAlpha"_str,
        "preserveAspectRatio"_str,
        "primitiveUnits"_str,
        "refX"_str,
        "refY"_str,
        "repeatCount"_str,
        "repeatDur"_str,
        "requiredExtensions"_str,
        "requiredFeatures"_str,
        "specularConstant"_str,
        "specularExponent"_str,
        "spreadMethod"_str,
        "startOffset"_str,
        "stdDeviation"_str,
        "stitchTiles"_str,
        "surfaceScale"_str,
        "systemLanguage"_str,
        "tableValues"_str,
        "targetX"_str,
        "targetY"_str,
        "textLength"_str,
        "viewBox"_str,
        "viewTarget"_str,
        "xChannelSelector"_str,
        "yChannelSelector"_str,
        "zoomAndPan"_str,
    };
    auto adjusted = [&](const auto &names) {
        for (const auto value : names)
            if (same_ascii(key, value))
                return value;
        return key;
    };
    return attribute ? adjusted(attributes) : adjusted(tags);
}

auto foreign_attribute(ref<str> key) -> Namespace {
    if (among(key, { "xlink:actuate"_str, "xlink:arcrole"_str, "xlink:href"_str, "xlink:role"_str, "xlink:show"_str, "xlink:title"_str, "xlink:type"_str }))
        return Namespace::XLink;
    if (among(key, { "xml:lang"_str, "xml:space"_str }))
        return Namespace::Xml;
    if (key == "xmlns"_str || key == "xmlns:xlink"_str)
        return Namespace::Xmlns;
    return Namespace::None;
}

auto math_text(ref<str> tag) -> bool {
    return among(tag, { "mi"_str, "mo"_str, "mn"_str, "ms"_str, "mtext"_str });
}

auto integration_point(Namespace ns, ref<str> tag, ref<str> encoding) -> bool {
    if (ns == Namespace::Svg)
        return among(tag, { "foreignObject"_str, "desc"_str, "title"_str });
    return ns == Namespace::MathML && (math_text(tag) ||
                                       (tag == "annotation-xml"_str && (same_ascii(encoding, "text/html"_str) || same_ascii(encoding, "application/xhtml+xml"_str))));
}

auto foreign_breakout(const Token &token) -> bool {
    const auto tag = token.value.as_str();
    if (tag == "font"_str)
        for (const auto &entry : token.attributes)
            if (among(entry.name.as_str(), { "color"_str, "face"_str, "size"_str }))
                return true;
    return among(tag, { "b"_str, "big"_str, "blockquote"_str, "body"_str, "br"_str, "center"_str, "code"_str, "dd"_str, "div"_str, "dl"_str, "dt"_str, "em"_str, "embed"_str, "h1"_str, "h2"_str, "h3"_str, "h4"_str, "h5"_str, "h6"_str, "head"_str, "hr"_str, "i"_str, "img"_str, "li"_str, "listing"_str, "menu"_str, "meta"_str, "nobr"_str, "ol"_str, "p"_str, "pre"_str, "ruby"_str, "s"_str, "small"_str, "span"_str, "strong"_str, "strike"_str, "sub"_str, "sup"_str, "table"_str, "tt"_str, "u"_str, "ul"_str, "var"_str });
}

auto hidden_input(const Token &token) -> bool {
    if (token.value.as_str() == "input"_str)
        for (const auto &attr : token.attributes)
            if (attr.name.as_str() == "type"_str)
                return same_ascii(attr.value.as_str(), "hidden"_str);
    return false;
}

auto heading(ref<str> tag) -> bool {
    return size(tag) == usize(2) && byte(tag, usize()) == 'h' && byte(tag, usize(1)) >= '1' && byte(tag, usize(1)) <= '6';
}

auto formatting(ref<str> tag) -> bool {
    return among(tag, { "a"_str, "b"_str, "big"_str, "code"_str, "em"_str, "font"_str, "i"_str, "nobr"_str, "s"_str, "small"_str, "strike"_str, "strong"_str, "tt"_str, "u"_str });
}

auto block(ref<str> tag) -> bool {
    return among(tag, { "address"_str, "article"_str, "aside"_str, "blockquote"_str, "center"_str, "details"_str, "dialog"_str, "dir"_str, "div"_str, "dl"_str, "fieldset"_str, "figcaption"_str, "figure"_str, "footer"_str, "header"_str, "hgroup"_str, "listing"_str, "main"_str, "menu"_str, "nav"_str, "ol"_str, "pre"_str, "search"_str, "section"_str, "summary"_str, "ul"_str });
}

auto marker(ref<str> tag) -> bool {
    return among(tag, { "applet"_str, "caption"_str, "marquee"_str, "object"_str, "td"_str, "th"_str, "template"_str });
}

auto scope_boundary(ref<str> tag) -> bool {
    return tag == "table"_str || tag == "html"_str || tag == "select"_str || marker(tag);
}

auto table_group(ref<str> tag) -> bool {
    return among(tag, { "tbody"_str, "tfoot"_str, "thead"_str });
}

auto table_container(ref<str> tag) -> bool {
    return tag == "table"_str || tag == "tr"_str || table_group(tag);
}

auto table_part(ref<str> tag) -> bool {
    return table_group(tag) || among(tag, { "caption"_str, "col"_str, "colgroup"_str, "tr"_str, "td"_str, "th"_str });
}

auto special(ref<str> tag) -> bool {
    return (tag != "dialog"_str && block(tag)) || heading(tag) || scope_boundary(tag) || table_part(tag) ||
           among(tag, { "area"_str, "base"_str, "basefont"_str, "bgsound"_str, "body"_str, "br"_str, "button"_str, "dd"_str, "dt"_str, "embed"_str, "form"_str, "frame"_str, "frameset"_str, "head"_str, "hr"_str, "iframe"_str, "img"_str, "input"_str, "keygen"_str, "li"_str, "link"_str, "meta"_str, "noembed"_str, "noframes"_str, "noscript"_str, "p"_str, "param"_str, "plaintext"_str, "script"_str, "source"_str, "style"_str, "textarea"_str, "title"_str, "track"_str, "wbr"_str, "xmp"_str });
}

auto position(const auto &list, NodeId id) -> usize {
    for (auto i = list.len(); i > usize();)
        if (list[--i] == id)
            return i;
    return list.len();
}

auto css_type(const Node &node) -> bool {
    const auto type = node.attribute("type"_str).unwrap_or(""_str);
    return type->is_empty() || same_ascii(type, "text/css"_str);
}

auto screen_style(const Node &node) -> bool {
    const auto media = trim(node.attribute("media"_str).unwrap_or(""_str));
    bool screen = media->is_empty();
    for (usize begin {}; begin < size(media) && !screen;) {
        auto end = begin;
        while (end < size(media) && byte(media, end) != ',')
            ++end;
        const auto item = trim(cut(media, begin, end));
        screen = same_ascii(item, "screen"_str) || same_ascii(item, "all"_str);
        begin = end + usize(1);
    }
    return screen;
}

auto stylesheet_link(const Node &node) -> bool {
    if (node.attribute("disabled"_str) || node.attribute("href"_str).unwrap_or(""_str)->is_empty())
        return false;
    const auto rel = node.attribute("rel"_str).unwrap_or(""_str);
    bool style {};
    for (usize i {}; i < size(rel);) {
        if (white(byte(rel, i))) {
            ++i;
            continue;
        }
        const auto start = i;
        while (i < size(rel) && !white(byte(rel, i)))
            ++i;
        const auto token = cut(rel, start, i);
        if (same_ascii(token, "alternate"_str))
            return false;
        style |= same_ascii(token, "stylesheet"_str);
    }
    return style;
}

class TreeBuilder {
    struct TextElement {
        NodeId node;
        String text;
    };

    struct TemplateState {
        NodeId id;
        bool inert { true };
        ref<str> context { ""_str };
    };

    HtmlDocument &result_;
    const HtmlDocument &registry_;
    bool collect_styles_, pause_scripts_, declarative_shadow_roots_;
    bool titled_ {};
    NodeId script_ { no_node };
    Vec<NodeId> inert_;
    struct Observations {
        ParserObservation direct, subtree;
    };
    rstd::collections::HashMap<NodeId, Observations> observed_;
    Vec<ParserMutation> mutations_;
    Vec<ParserChange> changes_;
    Vec<MergedAttributes> merged_attributes_;
    usize old_text_bytes_ {};
    rstd::collections::HashSet<usize> metadata_nodes_;
    rstd::collections::HashMap<usize, Node> format_tokens_;
    Vec<TemplateState> templates_;
    Vec<NodeId> stack_, formatting_;
    usize copied_bytes_ {};
    Option<Error> failure_;
    NodeId form_ { no_node };
    ParseOptions options_;
    bool fragment_;
    enum class Boundary { BeforeHtml,
                          BeforeHead,
                          Inside,
                          AfterBody,
                          AfterHtml };
    Boundary boundary_ { Boundary::BeforeHtml };
    bool initial_ { true };
    bool skip_newline_ {}, after_head_ {};
    bool frameset_ok_ { true };
    String context_, context_encoding_;
    Option<TextElement> text_element_;
    NodeId html_ { no_node }, head_ { no_node }, body_ { no_node };

    auto parent() const -> NodeId {
        if (!stack_.is_empty())
            return stack_[stack_.len() - usize(1)];
        return fragment_ ? result_.tree.root() : html_;
    }
    auto current_name() const -> ref<str> {
        return stack_.is_empty() ? (foreign_context() ? ""_str : context_.as_str()) : name(parent());
    }
    auto in_head() const -> bool { return body_ == no_node && !stack_.is_empty() && stack_[usize()] == head_; }
    auto in_template() const -> bool { return !templates_.is_empty(); }
    auto in_inert_template() const -> bool { return in_template() && template_state().inert; }
    auto in_frameset() const -> bool {
        return (body_ != no_node && name(body_) == "frameset"_str) || (!foreign_context() && context_.as_str() == "frameset"_str);
    }
    // HTML insertion modes must not treat foreign names as HTML stack entries.
    auto name(NodeId id) const -> ref<str> {
        const auto &node = result_.tree.node(id);
        // A declarative root occupies the template stack entry and receives its children directly.
        if (node.host != no_node)
            return "template"_str;
        return node.is_html() ? node.name.as_str() : ""_str;
    }
    auto foreign_context() const -> bool { return fragment_ && options_.context_namespace != Namespace::Html; }
    auto adjusted_namespace() const -> Namespace {
        if (stack_.is_empty())
            return foreign_context() ? options_.context_namespace : Namespace::Html;
        const auto &node = result_.tree.node(parent());
        return node.host == no_node ? node.ns : Namespace::Html;
    }
    auto adjusted_name() const -> ref<str> {
        return stack_.is_empty() ? context_.as_str() : result_.tree.node(parent()).name.as_str();
    }
    auto attr(NodeId id, ref<str> key) const -> ref<str> {
        return result_.tree.node(id).attribute(key).unwrap_or(""_str);
    }

    void insert_foreign(const Token &token, Namespace ns, bool foster = false) {
        auto &tree = result_.tree;
        const auto at = location(parent(), foster);
        auto tag = token.value.as_str();
        if (ns == Namespace::Svg)
            tag = svg_case(tag, false);
        const auto id = append_element(at.before == no_node ? at.parent : no_node, tag, ContentRole::Normal, ns);
        for (const auto &entry : token.attributes) {
            auto key = entry.name.as_str();
            if (ns == Namespace::Svg)
                key = svg_case(key, true);
            else if (ns == Namespace::MathML && key == "definitionurl"_str)
                key = "definitionURL"_str;
            tree.set_attribute(id, key, entry.value.as_str(), foreign_attribute(key));
        }
        if (at.before != no_node)
            place(id, at);
        if (!token.self_closing)
            stack_.push(NodeId(id));
    }

    void leave_foreign() {
        while (!stack_.is_empty() && foreign_mode() == ForeignMode::Foreign)
            stack_.pop_back();
    }

    auto open_foreign(const Token &token) -> bool {
        const auto ns = adjusted_namespace();
        if (ns == Namespace::Html)
            return false;
        const auto tag = token.value.as_str();
        if (ns == Namespace::MathML && adjusted_name() == "annotation-xml"_str && tag == "svg"_str)
            return false;
        if (foreign_mode() == ForeignMode::IntegrationPoint &&
            !(ns == Namespace::MathML && math_text(adjusted_name()) && (tag == "mglyph"_str || tag == "malignmark"_str)))
            return false;
        if (foreign_breakout(token)) {
            leave_foreign();
            return false;
        }
        insert_foreign(token, ns);
        return true;
    }

    auto close_foreign(ref<str> tag) -> bool {
        if (adjusted_namespace() == Namespace::Html)
            return false;
        if (tag == "p"_str || tag == "br"_str) {
            leave_foreign();
            return false;
        }
        for (auto i = stack_.len(); i > usize();) {
            const auto &node = result_.tree.node(stack_[--i]);
            if (node.is_html() || node.host != no_node)
                return false;
            if (same_ascii(node.name.as_str(), tag)) {
                pop_to(i);
                return true;
            }
        }
        return true;
    }

    void start_document() {
        if (fragment_ || html_ != no_node)
            return;
        auto &tree = result_.tree;
        if (initial_)
            tree.set_compatibility_mode(tree.root(), CompatibilityMode::Quirks);
        html_ = append_element(tree.root(), "html"_str);
        head_ = append_element(html_, "head"_str);
    }

    void start_body(ref<str> tag = "body"_str) {
        if (body_ == no_node) {
            start_document();
            pop_to(usize());
            body_ = append_element(html_, tag);
        }
        if (stack_.is_empty())
            stack_.push(NodeId(body_));
    }

    void attributes(NodeId id, const Token &tag) {
        for (const auto &entry : tag.attributes) {
            const auto key = entry.name.as_str();
            if (!result_.tree.node(id).attribute(key))
                result_.tree.set_attribute(id, key, entry.value.as_str());
        }
    }

    void clear_formatting() {
        while (!formatting_.is_empty())
            if (formatting_.pop().unwrap() == no_node)
                break;
    }

    void changed(NodeId target, bool children) {
        if (!pause_scripts_)
            return;
        if (!changes_.is_empty()) {
            const auto &previous = changes_[changes_.len() - usize(1)];
            if (previous.target == target && previous.children == children)
                return;
        }
        changes_.push({ target, children });
    }

    auto mutation(NodeId target, bool character_data = false) -> ParserMutation * {
        changed(target, !character_data);
        if (observed_.is_empty() || in_inert_template())
            return nullptr;
        ParserMutation event { target };
        event.character_data = character_data;
        bool old_text {};
        // A later token can reparent the target before the next script checkpoint.
        for (auto node = target; node != no_node; node = result_.tree.node(node).parent) {
            const auto entry = observed_.get(node);
            if (!entry)
                continue;
            const auto &config = node == target ? (**entry).direct : (**entry).subtree;
            if (!(character_data ? config.character_data : config.child_list))
                continue;
            event.observed.push(NodeId(node));
            old_text |= character_data && config.old_text;
        }
        if (event.observed.is_empty())
            return nullptr;
        if (mutations_.len() >= max_nodes) {
            failure_ = Some(Error::Limit);
            return nullptr;
        }
        if (old_text) {
            const auto &text = result_.tree.node(target).text;
            old_text_bytes_ += text.len();
            if (old_text_bytes_ > max_input) {
                failure_ = Some(Error::Limit);
                return nullptr;
            }
            event.previous_text = Some(text.clone());
        }
        mutations_.push(rstd::move(event));
        return &mutations_[mutations_.len() - usize(1)];
    }

    void child_change(NodeId id, bool added = true, bool appended = true) {
        if (!pause_scripts_ && observed_.is_empty())
            return;
        auto &tree = result_.tree;
        const auto parent = tree.node(id).parent;
        if (parent == no_node)
            return;
        if (auto record = mutation(parent)) {
            const auto &children = tree.node(parent).children;
            const auto i = appended ? children.len() - usize(1) : position(children, id);
            if (i > usize())
                record->previous = children[i - usize(1)];
            if (i + usize(1) < children.len())
                record->next = children[i + usize(1)];
            (added ? record->added : record->removed).push(NodeId(id));
        }
    }

    auto append_element(NodeId parent, ref<str> tag, ContentRole role = ContentRole::Normal,
                        Namespace ns = Namespace::Html) -> NodeId {
        const auto id = result_.tree.append_element(parent, tag, role, ns);
        if (parent != no_node)
            child_change(id);
        return id;
    }

    using SelectionUpdate = HtmlDocument::SelectionUpdate;
    void refresh_selection(NodeId root, SelectionUpdate mode, NodeId pending = no_node) {
        auto replaced = [&](NodeId target, slice<NodeId> removed) {
            if (auto record = mutation(target)) {
                record->removed = Vec<NodeId>::from(removed);
                record->added = result_.tree.node(target).children.clone();
            }
        };
        auto changed = result_.refresh_selected_content(root, max_nodes, {}, mode, Some(HtmlDocument::ContentReplaced::from_ref(replaced).as_ref()), pending);
        if (!changed)
            failure_ = Some(changed.unwrap_err());
    }

    void selected_option_changed(NodeId option) {
        auto &tree = result_.tree;
        if (!pause_scripts_ || !tree.has_selected_content() || in_inert_template())
            return;
        const auto owner = tree.option_select(option);
        if (owner != no_node && !tree.attribute(owner, "multiple"_str) && tree.selected_option(owner) == option)
            refresh_selection(owner, SelectionUpdate::Force);
    }

    void finish_element(NodeId id) {
        if (!result_.tree.has_selected_content() || in_inert_template())
            return;
        if (name(id) == "option"_str)
            selected_option_changed(id);
        else if (name(id) == "select"_str && result_.tree.attribute(id, "multiple"_str))
            refresh_selection(id, SelectionUpdate::FinishMultiple);
    }

    void pop_to(usize keep) {
        while (stack_.len() > keep) {
            const auto id = stack_.pop().unwrap();
            finish_element(id);
            const auto tag = name(id);
            if (tag == "template"_str)
                templates_.pop_back();
            // Closing a table can discard an open object or marquee without clearing its marker.
            if (among(tag, { "td"_str, "th"_str, "caption"_str, "template"_str }))
                clear_formatting();
        }
    }

    enum class Scope { Normal,
                       Button,
                       List,
                       Table,
                       ListStart,
                       Ordinary };

    auto in_scope(auto matches, Scope scope = Scope::Normal) const -> usize {
        for (auto i = stack_.len(); i > usize(fragment_ ? 0 : 1);) {
            const auto tag = name(stack_[--i]);
            const auto &node = result_.tree.node(stack_[i]);
            if (!node.is_html() && node.host == no_node) {
                if (scope != Scope::Table && ((node.ns == Namespace::MathML && node.name.as_str() == "annotation-xml"_str) ||
                                              integration_point(node.ns, node.name.as_str(), ""_str)))
                    break;
                continue;
            }
            if (matches(tag))
                return i;
            if (scope == Scope::Table) {
                if (tag == "table"_str || tag == "template"_str)
                    break;
            } else if (scope == Scope::Ordinary || scope == Scope::ListStart) {
                if (special(tag) && (scope == Scope::Ordinary || !among(tag, { "p"_str, "address"_str, "div"_str })))
                    break;
            } else if (scope_boundary(tag) ||
                       (scope == Scope::Button && tag == "button"_str) ||
                       (scope == Scope::List && (tag == "ol"_str || tag == "ul"_str))) {
                break;
            }
        }
        return stack_.len();
    }

    auto close_open(ref<str> tag, Scope scope = Scope::Normal) -> bool {
        const auto i = in_scope([&](ref<str> open) {
            return open == tag;
        },
                                scope);
        if (i == stack_.len())
            return false;
        pop_to(i);
        return true;
    }

    struct Location {
        NodeId parent, before { no_node };
        bool blocked {};
    };

    auto location(NodeId target, bool foster) const -> Location {
        if (foster && table_container(name(target))) {
            for (auto i = stack_.len(); i > usize();) {
                const auto id = stack_[--i];
                if (name(id) == "template"_str)
                    return { id };
                if (name(id) == "table"_str) {
                    const auto owner = result_.tree.node(id).parent;
                    if (owner == no_node)
                        return { i > usize() ? stack_[i - usize(1)] : html_ };
                    return { owner, id, !fragment_ && owner == result_.tree.root() };
                }
            }
            return { result_.tree.root() };
        }
        return { target };
    }

    void place(NodeId id, Location at) {
        if (at.blocked)
            return;
        child_change(id, false, false);
        if (!result_.tree.insert_before(at.parent, id, at.before))
            failure_ = Some(Error::InvalidInput);
        else
            child_change(id, true, at.before == no_node);
    }

    void insert_text(ref<str> value, bool foster = false) {
        if (value->is_empty())
            return;
        auto &tree = result_.tree;
        const auto at = location(parent(), foster);
        if (at.blocked)
            return;
        const auto &siblings = tree.node(at.parent).children;
        const auto i = at.before == no_node ? siblings.len() : position(siblings, at.before);
        if (i > usize()) {
            const auto prev = siblings[i - usize(1)];
            if (tree.node(prev).kind == NodeKind::Text) {
                mutation(prev, true);
                if (failure_)
                    return;
                tree.append_text_data(prev, value);
                return;
            }
        }
        if (at.before == no_node)
            child_change(tree.append_text(at.parent, value));
        else
            place(tree.create_text(value), at);
    }

    auto active(ref<str> tag) const -> NodeId {
        for (auto i = formatting_.len(); i > usize();) {
            const auto id = formatting_[--i];
            if (id == no_node || name(id) == tag)
                return id;
        }
        return no_node;
    }

    auto format_source(NodeId id) const -> const Node & {
        if (auto original = format_tokens_.get(usize(id)))
            return **original;
        return result_.tree.node(id);
    }

    void remember(NodeId id) {
        const auto &node = result_.tree.node(id);
        unsigned duplicates {};
        for (auto i = formatting_.len(); i > usize();) {
            const auto other = formatting_[--i];
            if (other == no_node)
                break;
            const auto &entry = format_source(other);
            if (node.name != entry.name || node.attributes.len() != entry.attributes.len())
                continue;
            bool equal = true;
            for (const auto &attribute : node.attributes) {
                const auto value = entry.attribute(attribute.name.as_str());
                if (!value || *value != attribute.value.as_str()) {
                    equal = false;
                    break;
                }
            }
            if (equal && ++duplicates == 3) {
                formatting_.remove(i);
                break;
            }
        }
        // Reconstruction and the three-identical-elements rule use the token before script mutations.
        if (pause_scripts_) {
            Node token;
            token.name = node.name.clone();
            for (const auto &attribute : node.attributes)
                token.attributes.push({ attribute.name.clone(), attribute.value.clone() });
            format_tokens_.insert(usize(id), rstd::move(token));
        }
        formatting_.push(NodeId(id));
    }

    auto copy_format(NodeId id) -> NodeId {
        for (const auto &attr : format_source(id).attributes) {
            copied_bytes_ += attr.name.len() + attr.value.len();
            if (copied_bytes_ > max_input) {
                failure_ = Some(Error::Limit);
                return no_node;
            }
        }
        if (auto token = format_tokens_.remove(usize(id))) {
            const auto copy = result_.create_element(token->name.as_str());
            for (const auto &attr : token->attributes)
                result_.tree.set_attribute(copy, attr.name.as_str(), attr.value.as_str());
            update_element(result_.tree, copy);
            format_tokens_.insert(usize(copy), rstd::move(token).unwrap());
            return copy;
        }
        auto copy = result_.clone_node(id, false, max_nodes);
        if (!copy) {
            failure_ = Some(copy.unwrap_err());
            return no_node;
        }
        return *copy;
    }

    void reconstruct(bool foster) {
        auto first = formatting_.len();
        while (first > usize()) {
            const auto entry = formatting_[first - usize(1)];
            if (entry == no_node || position(stack_, entry) != stack_.len())
                break;
            --first;
        }
        for (auto i = first; i < formatting_.len() && within_limits(); ++i) {
            const auto copy = copy_format(formatting_[i]);
            if (copy == no_node)
                return;
            place(copy, location(parent(), foster));
            stack_.push(NodeId(copy));
            formatting_[i] = copy;
        }
    }

    // HTML adoption agency algorithm. The stack and the actual parent chain diverge
    // when a formatting element straddles a block or is displaced by a table.
    void adopt(ref<str> tag, bool foster) {
        if (!stack_.is_empty() && current_name() == tag && position(formatting_, parent()) == formatting_.len()) {
            stack_.pop_back();
            return;
        }
        for (unsigned pass {}; pass < 8 && within_limits(); ++pass) {
            const auto format = active(tag);
            if (format == no_node) {
                close_open(tag, Scope::Ordinary);
                return;
            }
            const auto entry = position(formatting_, format);
            const auto start = position(stack_, format);
            if (start == stack_.len()) {
                formatting_.remove(entry);
                return;
            }
            auto furthest = stack_.len();
            for (auto i = start + usize(1); i < stack_.len(); ++i) {
                const auto open = name(stack_[i]);
                if (scope_boundary(open))
                    return;
                if (furthest == stack_.len() && special(open))
                    furthest = i;
            }
            if (furthest == stack_.len()) {
                pop_to(start);
                formatting_.remove(entry);
                return;
            }
            const auto common = start == usize() ? result_.tree.root() : stack_[start - usize(1)];
            const auto block_id = stack_[furthest];
            auto last = block_id;
            auto bookmark = entry;
            unsigned depth {};
            for (auto i = furthest; i > start + usize(1);) {
                auto &node = stack_[--i];
                const auto j = position(formatting_, node);
                if (++depth > 3 || j == formatting_.len()) {
                    if (j != formatting_.len()) {
                        formatting_.remove(j);
                        if (j < bookmark)
                            --bookmark;
                    }
                    finish_element(node);
                    if (failure_)
                        return;
                    stack_.remove(i);
                    continue;
                }
                const auto copy = copy_format(node);
                if (copy == no_node)
                    return;
                node = formatting_[j] = copy;
                if (last == block_id)
                    bookmark = j + usize(1);
                place(last, { copy });
                last = copy;
            }
            place(last, location(common, foster));
            const auto copy = copy_format(format);
            if (copy == no_node)
                return;
            if (!result_.tree.node(block_id).children.is_empty())
                if (auto record = mutation(block_id))
                    record->removed = result_.tree.node(block_id).children.clone();
            if (!result_.tree.move_children(block_id, copy)) {
                failure_ = Some(Error::InvalidInput);
                return;
            }
            place(copy, { block_id });
            const auto remove = position(formatting_, format);
            formatting_.remove(remove);
            formatting_.insert(bookmark - usize(remove < bookmark), NodeId(copy));
            stack_.remove(start);
            stack_.insert(position(stack_, block_id) + usize(1), NodeId(copy));
        }
    }

    auto stylesheet(NodeId id, bool linked) -> Result<empty, Error> {
        const auto &node = result_.tree.node(id);
        if (!css_type(node))
            return Ok(empty {});
        if (linked) {
            if (stylesheet_link(node))
                result_.linked_styles.push({ id, result_.sheets.len() });
        } else {
            auto sheet = result_.inline_sheet(id);
            if (sheet.is_ok()) {
                result_.sheets.push(rstd::move(sheet).unwrap());
            } else if (sheet.unwrap_err() == Error::Limit)
                return Err(Error::Limit);
        }
        return Ok(empty {});
    }

    void finish_text_element(bool closed = false) {
        if (text_element_) {
            auto value = text_element_->text.as_str();
            if (result_.tree.node(text_element_->node).role == ContentRole::TextArea) {
                if (value->starts_with("\r\n"_str))
                    value = cut(value, usize(2), size(value));
                else if (value->starts_with("\n"_str) || value->starts_with("\r"_str))
                    value = cut(value, usize(1), size(value));
            }
            if (options_.raw_text_cdata) {
                auto raw = trim(value);
                if (raw->starts_with("<![CDATA["_str) && raw->ends_with("]]>"_str))
                    value = cut(raw, usize(9), size(raw) - usize(3));
            }
            if (!value->is_empty())
                child_change(result_.tree.append_text(text_element_->node, value));
            const auto id = text_element_->node;
            text_element_ = None();
            if (collect_styles_ && !in_template() && (name(id) == "title"_str || name(id) == "style"_str))
                metadata_nodes_.insert(usize(id));
            if (closed && pause_scripts_ && !in_inert_template() && name(id) == "script"_str)
                script_ = id;
        }
    }

    auto element_text(const Node &element) const -> ref<str> {
        return element.children.is_empty() ? ""_str : result_.tree.node(element.children[usize()]).text.as_str();
    }

    auto template_state() -> TemplateState & { return templates_[templates_.len() - usize(1)]; }
    auto template_state() const -> const TemplateState & { return templates_[templates_.len() - usize(1)]; }

    auto declarative_root(NodeId host, const Token &token) -> Option<NodeId> {
        if (!declarative_shadow_roots_ || stack_.is_empty())
            return None();
        auto attribute = [&](ref<str> name) -> Option<ref<str>> {
            for (const auto &entry : token.attributes)
                if (entry.name.as_str() == name)
                    return Some(entry.value.as_str());
            return None();
        };
        const auto mode = attribute("shadowrootmode"_str);
        if (!mode || (!same_ascii(*mode, "open"_str) && !same_ascii(*mode, "closed"_str)))
            return None();
        ShadowOptions options {
            .clonable = attribute("shadowrootclonable"_str).is_some(),
            .serializable = attribute("shadowrootserializable"_str).is_some(),
            .delegates_focus = attribute("shadowrootdelegatesfocus"_str).is_some(),
            .manual_slot_assignment = same_ascii(attribute("shadowrootslotassignment"_str).unwrap_or(""_str), "manual"_str),
            .declarative = true,
            .available_to_internals = true,
        };
        if (!registry_.allows_shadow(name(host)))
            return None();
        auto root = result_.tree.attach_shadow(host, same_ascii(*mode, "open"_str) ? ShadowMode::Open : ShadowMode::Closed, options);
        if (root)
            changed(host, false);
        return root;
    }

    // A template's first non-metadata start tag chooses its insertion mode.
    void choose_template_context(ref<str> tag) {
        auto &state = template_state();
        if (!state.context->is_empty() || metadata(tag))
            return;
        if (tag == "col"_str)
            state.context = "colgroup"_str;
        else if (tag == "tr"_str)
            state.context = "tbody"_str;
        else if (tag == "td"_str || tag == "th"_str)
            state.context = "tr"_str;
        else
            state.context = table_part(tag) ? "table"_str : "body"_str;
    }

    auto template_columns() const -> bool {
        return in_template() && template_state().context == "colgroup"_str;
    }

    // Choose the nearest legal container, including a fragment or template's virtual context.
    auto prepare_table_part(ref<str> tag) -> bool {
        const bool cell = tag == "td"_str || tag == "th"_str;
        const bool row = tag == "tr"_str;
        const auto accepts = [&](ref<str> container) {
            return container == "table"_str || ((cell || row) && table_group(container)) ||
                   (cell && container == "tr"_str) || (tag == "col"_str && container == "colgroup"_str);
        };
        const auto i = in_scope(accepts, Scope::Table);
        const bool virtual_template = i == stack_.len() && in_template();
        if (i < stack_.len()) {
            pop_to(i + usize(1));
        } else if (virtual_template) {
            const auto &state = template_state();
            if (!accepts(state.context))
                return false;
            pop_to(state.id == no_node ? usize() : position(stack_, state.id) + usize(1));
        } else {
            if (!fragment_ || foreign_context() || !accepts(context_.as_str()))
                return false;
            pop_to(usize());
        }
        const auto container = virtual_template ? template_state().context : current_name();
        const bool table = container == "table"_str;
        const bool group = table_group(container);
        if ((cell || row) && table)
            stack_.push(append_element(parent(), "tbody"_str));
        if (cell && (table || group))
            stack_.push(append_element(parent(), "tr"_str));
        if (tag == "col"_str && table)
            stack_.push(append_element(parent(), "colgroup"_str));
        return true;
    }

    auto in_table() const -> bool {
        for (auto i = stack_.len(); i > usize();) {
            const auto tag = name(stack_[--i]);
            if (table_container(tag))
                return true;
            if (among(tag, { "td"_str, "th"_str, "caption"_str, "template"_str }))
                return false;
        }
        return fragment_ && !foreign_context() && table_container(context_.as_str());
    }

    auto is_open(ref<str> tag) const -> bool {
        return in_scope([&](ref<str> open) {
                   return open == tag;
               }) < stack_.len();
    }

    void implied_end_tags(ref<str> except = ""_str) {
        while (!stack_.is_empty() && current_name() != except &&
               among(current_name(), { "dd"_str, "dt"_str, "li"_str, "optgroup"_str, "option"_str, "p"_str, "rb"_str, "rp"_str, "rt"_str, "rtc"_str }))
            pop_to(stack_.len() - usize(1));
    }

    auto prepare_body(ref<str> tag, bool foster) -> bool {
        if (tag == "input"_str) {
            if (!foreign_context() && context_.as_str() == "select"_str)
                return false;
            close_open("select"_str);
        }
        if (among(tag, { "rb"_str, "rtc"_str, "rt"_str, "rp"_str }) && is_open("ruby"_str)) {
            implied_end_tags(tag == "rt"_str || tag == "rp"_str ? "rtc"_str : ""_str);
            return true;
        }
        if (tag == "select"_str && ((!foreign_context() && context_.as_str() == tag) || close_open(tag)))
            return false;
        if (tag == "form"_str && form_ != no_node && !in_template())
            return false;
        if (tag == "li"_str)
            close_open(tag, Scope::ListStart);
        if (tag == "dd"_str || tag == "dt"_str)
            pop_to(in_scope([](ref<str> open) {
                return open == "dd"_str || open == "dt"_str;
            },
                            Scope::ListStart));
        if (block(tag) || heading(tag) ||
            among(tag, { "p"_str, "hr"_str, "li"_str, "dd"_str, "dt"_str, "table"_str, "form"_str, "xmp"_str, "plaintext"_str })) {
            if (tag != "table"_str || result_.tree.compatibility_mode(result_.tree.root()) != CompatibilityMode::Quirks)
                close_open("p"_str, Scope::Button);
            if (tag == "hr"_str && is_open("select"_str))
                implied_end_tags();
            if (heading(tag) && !stack_.is_empty() && heading(current_name()))
                stack_.pop_back();
            return true;
        }
        if (tag == "option"_str || tag == "optgroup"_str) {
            if (is_open("select"_str))
                implied_end_tags(tag == "option"_str ? "optgroup"_str : ""_str);
            else if (!stack_.is_empty() && current_name() == "option"_str)
                stack_.pop_back();
        }
        if (tag == "button"_str)
            close_open(tag);
        if (tag == "a"_str) {
            const auto existing = active(tag);
            if (existing != no_node) {
                adopt(tag, foster);
                if (auto index = position(formatting_, existing); index < formatting_.len())
                    formatting_.remove(index);
                if (auto index = position(stack_, existing); index < stack_.len())
                    stack_.remove(index);
            }
        }
        if (!metadata(tag) && !among(tag, { "textarea"_str, "iframe"_str, "noembed"_str, "param"_str, "source"_str, "track"_str }))
            reconstruct(foster);
        if (tag == "nobr"_str && is_open(tag)) {
            adopt(tag, foster);
            reconstruct(foster);
        }
        return true;
    }

    enum class Route { Ignore,
                       Head,
                       Frameset,
                       Body };

    auto route(const Token &token, ref<str> tag) -> Route {
        auto merge = [&](NodeId id) {
            const auto first = result_.tree.node(id).attributes.len();
            attributes(id, token);
            update_element(result_.tree, id);
            if (pause_scripts_ && result_.tree.node(id).attributes.len() > first) {
                const auto target = result_.tree.handle(id);
                for (const auto &change : merged_attributes_)
                    if (change.target == target)
                        return Route::Ignore;
                changed(id, false);
                merged_attributes_.push({ target, first });
            }
            return Route::Ignore;
        };
        if (tag == "html"_str)
            return !fragment_ && context_.is_empty() && !in_template() ? merge(html_) : Route::Ignore;
        if (in_frameset()) {
            if (tag == "noframes"_str || ((fragment_ || !stack_.is_empty()) && (tag == "frame"_str || tag == "frameset"_str)))
                return Route::Frameset;
            return Route::Ignore;
        }
        if (fragment_ || in_template()) {
            if (among(tag, { "head"_str, "body"_str, "frameset"_str, "frame"_str }))
                return Route::Ignore;
            return Route::Body;
        }
        if (tag == "head"_str) {
            if (body_ != no_node || !stack_.is_empty() || after_head_)
                return Route::Ignore;
            stack_.push(NodeId(head_));
            return merge(head_);
        }
        if (body_ == no_node) {
            if (current_name() == "noscript"_str) {
                if (tag == "noscript"_str)
                    return Route::Ignore;
                if (among(tag, { "basefont"_str, "bgsound"_str, "link"_str, "meta"_str, "noframes"_str, "style"_str }))
                    return Route::Head;
                stack_.pop_back();
            }
            if ((!after_head_ && tag == "noscript"_str) || metadata(tag)) {
                if (!after_head_ && !in_head())
                    stack_.push(NodeId(head_));
                return Route::Head;
            }
        }
        if (tag == "frameset"_str) {
            if (body_ != no_node) {
                if (!frameset_ok_)
                    return Route::Ignore;
                child_change(body_, false, false);
                result_.tree.remove_child(html_, body_);
                body_ = no_node;
            }
            start_body(tag);
            return merge(body_);
        }
        if (body_ == no_node)
            frameset_ok_ = true;
        start_body();
        if (tag == "body"_str) {
            frameset_ok_ = false;
            return merge(body_);
        }
        return tag == "frame"_str ? Route::Ignore : Route::Body;
    }

  public:
    explicit TreeBuilder(HtmlDocument &output)
        : result_(output), registry_(output), collect_styles_(true), pause_scripts_(true),
          declarative_shadow_roots_(false), options_ { .scripting = true, .skip_bom = false }, fragment_(false) {
        result_.title.clear();
        result_.refresh_style_sheets();
        result_.tree.set_compatibility_mode(result_.tree.root(), CompatibilityMode::NoQuirks);
    }

    TreeBuilder(HtmlDocument &output, Option<ref<str>> context, ParseOptions options, ref<str> encoding,
                bool collect_styles, bool pause_scripts, const HtmlDocument *registry = nullptr)
        : result_(output), registry_(registry ? *registry : output), collect_styles_(collect_styles), pause_scripts_(pause_scripts),
          declarative_shadow_roots_(options.declarative_shadow_roots.unwrap_or(!context)), options_(options),
          fragment_(context && (options.context_namespace != Namespace::Html || !same_ascii(*context, "html"_str))),
          context_(options.context_namespace == Namespace::Html ? lower_name(context.unwrap_or(""_str)) : String::make(context.unwrap_or(""_str))),
          context_encoding_(String::make(encoding)) {
        result_.scripting = options.scripting;
        if (collect_styles_) {
            auto css = String::make(default_css);
            if (options.scripting)
                css.push_str("noscript { display: none !important; }"_str);
            auto defaults = StyleSheet::parse(css.as_str(), StyleOrigin::UserAgent);
            if (!defaults)
                failure_ = Some(defaults.unwrap_err());
            else
                result_.sheets.push(rstd::move(defaults).unwrap());
        }
        result_.tree.set_compatibility_mode(result_.tree.root(), context ? options.context_mode : CompatibilityMode::Quirks);
        if (context)
            boundary_ = Boundary::Inside;
        if (!fragment_) {
            html_ = context ? result_.tree.root() : result_.tree.append_element(result_.tree.root(), "html"_str);
            head_ = result_.tree.append_element(html_, "head"_str);
        }
        if (!foreign_context() && context_.as_str() == "template"_str)
            templates_.push({ no_node });
    }

    auto foreign_mode() const -> ForeignMode {
        const auto ns = adjusted_namespace();
        if (ns == Namespace::Html)
            return ForeignMode::Html;
        const auto encoding = stack_.is_empty() ? context_encoding_.as_str() : attr(parent(), "encoding"_str);
        return integration_point(ns, adjusted_name(), encoding) ? ForeignMode::IntegrationPoint : ForeignMode::Foreign;
    }
    auto initial_text_mode() const -> TextMode {
        return foreign_context() ? TextMode::Data : text_mode(context_.as_str(), options_.scripting);
    }
    auto failure() const -> Error { return failure_ ? *failure_ : Error::Limit; }
    auto within_limits() const -> bool {
        return !failure_ && stack_.len() + usize(text_element_.is_some()) <= max_depth && result_.tree.nodes().len() <= max_nodes;
    }

    void annotation(const Token &token) {
        skip_newline_ = false;
        auto &tree = result_.tree;
        const auto id = token.kind == TokenKind::Comment
                            ? tree.create_comment(token.value.as_str())
                            : tree.create_processing_instruction(token.target.as_str(), token.value.as_str());
        switch (boundary_) {
        case Boundary::BeforeHtml:
            return place(id, { tree.root(), html_ });
        case Boundary::BeforeHead:
            return place(id, { html_, head_ });
        case Boundary::Inside:
            return place(id, { parent() });
        case Boundary::AfterBody:
            return place(id, { html_ });
        case Boundary::AfterHtml:
            return place(id, { tree.root() });
        }
    }

    void doctype(const Token &token) {
        skip_newline_ = false;
        if (!initial_ || fragment_ || !context_.is_empty())
            return;
        initial_ = false;
        auto &tree = result_.tree;
        tree.set_compatibility_mode(tree.root(), doctype_mode(token));
        auto node = tree.create_document_type(tree.root(), token.value.as_str(), token.public_id.as_str(), token.system_id.as_str());
        place(node, { tree.root(), html_ });
    }

    auto open(const Token &tag) -> TextMode {
        start_document();
        skip_newline_ = false;
        initial_ = false;
        if (open_foreign(tag))
            return TextMode::Data;
        const auto tag_name = tag.value.as_str() == "image"_str ? "img"_str : tag.value.as_str();
        if (boundary_ == Boundary::BeforeHtml && tag_name == "html"_str)
            boundary_ = Boundary::BeforeHead;
        else if (tag_name != "html"_str && !in_frameset())
            boundary_ = Boundary::Inside;
        const auto target = route(tag, tag_name);
        if (target == Route::Ignore)
            return TextMode::Data;
        const bool hidden = hidden_input(tag);
        bool foster {}, table_form {};
        if (target == Route::Body) {
            if (in_template()) {
                choose_template_context(tag_name);
                if (template_columns() && tag_name != "col"_str && tag_name != "template"_str)
                    return TextMode::Data;
            }
            if (table_part(tag_name)) {
                if (!prepare_table_part(tag_name))
                    return TextMode::Data;
            } else {
                if (current_name() == "colgroup"_str && tag_name != "template"_str) {
                    if (stack_.is_empty())
                        return TextMode::Data;
                    stack_.pop_back();
                }
                if (tag_name == "table"_str && in_table() && !close_open(tag_name, Scope::Table))
                    return TextMode::Data;
                table_form = tag_name == "form"_str && in_table();
                foster = !table_form && !hidden && !among(tag_name, { "style"_str, "script"_str, "template"_str });
                if (!prepare_body(tag_name, foster))
                    return TextMode::Data;
            }
        }

        if (tag_name == "svg"_str || tag_name == "math"_str) {
            insert_foreign(tag, tag_name == "svg"_str ? Namespace::Svg : Namespace::MathML, foster);
            return TextMode::Data;
        }
        if (frameset_ok_ && !hidden &&
            among(tag_name, { "template"_str, "pre"_str, "listing"_str, "li"_str, "dd"_str, "dt"_str, "button"_str, "applet"_str, "marquee"_str, "object"_str, "table"_str, "area"_str, "br"_str, "embed"_str, "img"_str, "input"_str, "keygen"_str, "wbr"_str, "hr"_str, "textarea"_str, "xmp"_str, "iframe"_str, "select"_str }))
            frameset_ok_ = false;
        const auto at = location(target == Route::Head && !in_head() ? head_ : parent(), foster);
        if (tag_name == "template"_str) {
            if (auto root = declarative_root(at.parent, tag)) {
                stack_.push(NodeId(*root));
                templates_.push({ *root, in_inert_template() });
                formatting_.push(NodeId(no_node));
                return TextMode::Data;
            }
        }
        // Radio grouping depends on all of type, name, form and checked, in any order.
        const bool detached = at.before != no_node || tag_name == "input"_str;
        const auto id = append_element(detached ? no_node : at.parent, tag_name, role_for(tag_name));
        attributes(id, tag);
        if (detached)
            place(id, at);
        update_element(result_.tree, id);
        if (tag_name == "option"_str)
            selected_option_changed(id);
        else if (pause_scripts_ && tag_name == "selectedcontent"_str && !in_inert_template()) {
            const auto owner = result_.tree.selected_content_select(id);
            if (owner != no_node && !result_.tree.attribute(owner, "multiple"_str))
                refresh_selection(owner, SelectionUpdate::Force);
        }
        if (tag_name == "form"_str && !in_template())
            form_ = id;
        if (tag_name == "template"_str)
            inert_.push(NodeId(id));
        if (collect_styles_ && !in_template() && tag_name == "link"_str)
            metadata_nodes_.insert(usize(id));

        skip_newline_ = tag_name == "pre"_str || tag_name == "listing"_str;
        const auto mode = text_mode(tag_name, options_.scripting);
        if (mode != TextMode::Data && mode != TextMode::PlainText) {
            text_element_ = Some(TextElement { id });
        } else if (!is_void(tag_name) && !table_form) {
            stack_.push(NodeId(id));
            if (formatting(tag_name))
                remember(id);
            if (tag_name == "template"_str)
                templates_.push({ id });
            if (marker(tag_name))
                formatting_.push(NodeId(no_node));
        }
        return mode;
    }

    void close(ref<str> tag) {
        skip_newline_ = false;
        if (among(tag, { "html"_str, "head"_str, "body"_str, "br"_str })) {
            start_document();
            initial_ = false;
        }
        if (text_element_) {
            finish_text_element(true);
            return;
        }
        if (close_foreign(tag))
            return;
        if (tag == "template"_str) {
            if (in_template() && template_state().id != no_node)
                pop_to(position(stack_, template_state().id));
            return;
        }
        if (in_frameset()) {
            if (tag == "html"_str && stack_.is_empty() && !fragment_)
                boundary_ = Boundary::AfterHtml;
            if (tag == "frameset"_str && !stack_.is_empty())
                stack_.pop_back();
            return;
        }
        if (!fragment_ && !in_template() && body_ == no_node) {
            if (current_name() == "noscript"_str) {
                if (tag == "noscript"_str)
                    stack_.pop_back();
                if (tag != "br"_str)
                    return;
            }
            if (tag == "head"_str) {
                boundary_ = Boundary::Inside;
                stack_.clear();
                after_head_ = true;
            }
            if (!among(tag, { "html"_str, "body"_str, "br"_str }))
                return;
            start_body();
        }
        if (!fragment_ && !in_template() && (tag == "body"_str || tag == "html"_str)) {
            boundary_ = tag == "body"_str ? Boundary::AfterBody : Boundary::AfterHtml;
            return;
        }
        if (boundary_ != Boundary::Inside)
            boundary_ = Boundary::Inside;
        if (template_columns())
            return;
        if (current_name() == "colgroup"_str && tag != "col"_str && tag != "template"_str) {
            if (stack_.is_empty())
                return;
            stack_.pop_back();
            if (tag == "colgroup"_str)
                return;
        }
        if (table_part(tag) || tag == "table"_str) {
            close_open(tag, Scope::Table);
        } else if (formatting(tag)) {
            adopt(tag, in_table());
        } else if (tag == "p"_str) {
            if (!close_open(tag, Scope::Button))
                place(result_.tree.create_element(tag), location(parent(), in_table()));
        } else if (tag == "br"_str) {
            frameset_ok_ = false;
            const auto foster = in_table();
            reconstruct(foster);
            place(result_.tree.create_element(tag, ContentRole::LineBreak), location(parent(), foster));
        } else if (heading(tag)) {
            pop_to(in_scope(heading));
        } else if (tag == "li"_str) {
            close_open(tag, Scope::List);
        } else if (tag == "form"_str && in_template()) {
            close_open(tag);
        } else if (tag == "form"_str) {
            const auto form = rstd::exchange(form_, no_node);
            auto i = in_scope([](ref<str> open) {
                return open == "form"_str;
            });
            if (i != stack_.len() && stack_[i] == form)
                stack_.remove(i);
        } else if (marker(tag)) {
            if (close_open(tag))
                clear_formatting();
        } else if (block(tag) || among(tag, { "button"_str, "select"_str, "dd"_str, "dt"_str })) {
            close_open(tag);
        } else {
            close_open(tag, Scope::Ordinary);
        }
    }

    void text(ref<str> value) {
        if (rstd::exchange(skip_newline_, false) && value->starts_with("\n"_str))
            value = cut(value, usize(1), size(value));
        if (text_element_) {
            text_element_->text.push_str(value);
            return;
        }
        if (foreign_mode() == ForeignMode::Foreign) {
            // A null token preserves frameset-ok. A literal replacement character does not.
            usize from {};
            String replaced;
            for (usize i {}; i < size(value); ++i) {
                const auto c = byte(value, i);
                if (!c) {
                    replaced.push_str(cut(value, from, i));
                    replaced.push(char32_t(0xfffd));
                    from = i + usize(1);
                } else if (!white(c)) {
                    frameset_ok_ = false;
                }
            }
            if (from != usize())
                replaced.push_str(cut(value, from, size(value)));
            insert_text(from == usize() ? value : replaced.as_str());
            return;
        }
        if (in_frameset()) {
            String spaces;
            for (usize i {}; i < size(value); ++i)
                if (const auto c = byte(value, i); white(c))
                    spaces.push_ascii(char(c));
            insert_text(spaces.as_str());
            return;
        }
        if (!fragment_ && !in_template() && body_ == no_node) {
            usize spaces {};
            while (spaces < size(value) && white(byte(value, spaces)))
                ++spaces;
            if (after_head_ || in_head())
                insert_text(cut(value, {}, spaces));
            if (spaces == size(value))
                return;
            start_body();
            initial_ = false;
            value = cut(value, spaces, size(value));
        }
        if ((frameset_ok_ || boundary_ != Boundary::Inside) && !trim(value)->is_empty()) {
            frameset_ok_ = false;
            boundary_ = Boundary::Inside;
        }
        if (current_name() == "colgroup"_str || template_columns()) {
            usize spaces {};
            while (spaces < size(value) && white(byte(value, spaces)))
                ++spaces;
            insert_text(cut(value, usize(), spaces));
            if (spaces == size(value) || stack_.is_empty() || template_columns())
                return;
            stack_.pop_back();
            value = cut(value, spaces, size(value));
        }
        const auto foster = table_container(current_name());
        if (foster && trim(value)->is_empty()) {
            insert_text(value);
            return;
        }
        reconstruct(foster);
        insert_text(value, foster);
    }

    void observe(NodeId target, ParserObservation direct, ParserObservation subtree) {
        if (direct.child_list || direct.character_data || subtree.child_list || subtree.character_data)
            observed_.insert(NodeId(target), Observations { direct, subtree });
        else
            observed_.remove(target);
    }
    auto take_changes() -> Vec<ParserChange> { return rstd::exchange(changes_, Vec<ParserChange> {}); }
    auto take_mutations() -> Vec<ParserMutation> {
        old_text_bytes_ = {};
        return rstd::exchange(mutations_, Vec<ParserMutation> {});
    }
    auto take_merged_attributes() -> Vec<MergedAttributes> {
        return rstd::exchange(merged_attributes_, Vec<MergedAttributes> {});
    }

    auto paused() const -> bool { return script_ != no_node; }

    auto publish(bool boundary = false) -> Result<NodeId, Error> {
        if (!paused() && !boundary) {
            finish_text_element();
            if (!fragment_ && body_ == no_node)
                start_body();
            pop_to(usize());
        }
        if (!within_limits())
            return Err(failure());
        auto &tree = result_.tree;
        if (!boundary || !in_template()) {
            auto inert = rstd::exchange(inert_, Vec<NodeId> {});
            for (auto id : inert) {
                if (tree.nodes().len() >= max_nodes)
                    return Err(Error::Limit);
                if (tree.ensure_template_contents(id, true) == no_node)
                    return Err(Error::InvalidInput);
            }
        }
        if (tree.has_selected_content()) {
            auto pending = no_node;
            if (paused() || boundary) {
                for (auto open : stack_)
                    if (tree.option_select(open) != no_node)
                        pending = open;
            }
            refresh_selection(tree.root(), SelectionUpdate::Changed, pending);
            if (failure_)
                return Err(failure());
        }
        // Foster parenting may have changed the relative order of these sheets.
        if (!metadata_nodes_.is_empty()) {
            auto walk = tree.subtree(tree.root());
            while (auto id = walk.next()) {
                if (!metadata_nodes_.contains(usize(*id)))
                    continue;
                const auto tag = name(*id);
                if (tag == "title"_str) {
                    if (!titled_)
                        result_.title = String::make(trim(element_text(tree.node(*id))));
                    titled_ = true;
                } else if (auto parsed = stylesheet(*id, tag == "link"_str); !parsed)
                    return Err(parsed.unwrap_err());
            }
            metadata_nodes_.clear();
        }
        return Ok(rstd::exchange(script_, no_node));
    }
};

auto pump(TreeBuilder &builder, Tokenizer &tokenizer) -> Result<NodeId, Error> {
    while (builder.within_limits()) {
        auto next = tokenizer.next(builder.foreign_mode());
        if (next.is_err())
            return Err(next.unwrap_err());
        const auto token = rstd::move(next).unwrap();
        const auto value = token.value.as_str();
        switch (token.kind) {
        case TokenKind::StartTag:
            if (const auto mode = builder.open(token); mode != TextMode::Data)
                tokenizer.enter_text(mode, value);
            break;
        case TokenKind::EndTag:
            builder.close(value);
            if (builder.paused())
                return builder.publish();
            break;
        case TokenKind::Comment:
        case TokenKind::ProcessingInstruction:
            builder.annotation(token);
            break;
        case TokenKind::Doctype:
            builder.doctype(token);
            break;
        case TokenKind::Text:
            builder.text(value);
            break;
        case TokenKind::Boundary:
            return builder.publish(true);
        case TokenKind::Eof:
            return builder.publish();
        }
    }
    return Err(builder.failure());
}

auto parse_html(ref<str> input, Option<ref<str>> context, ParseOptions options = {}, bool collect_styles = true,
                ref<str> encoding = ""_str, const HtmlDocument *registry = nullptr) -> Result<HtmlDocument, Error> {
    if (size(input) > max_input)
        return Err(Error::Limit);
    HtmlDocument result;
    TreeBuilder builder(result, context, options, encoding, collect_styles, false, registry);
    Tokenizer tokenizer(input, options.skip_bom);
    tokenizer.enter_text(builder.initial_text_mode());
    if (auto parsed = pump(builder, tokenizer); !parsed)
        return Err(parsed.unwrap_err());
    return Ok(rstd::move(result));
}
} // namespace

struct DocumentParser::State {
    TreeBuilder builder;
    String input, pending;
    Tokenizer::Context context;
    usize offset, total, consumed {}, copied {}, scripts {};
    NodeId blocked { no_node };
    bool paused {}, done {}, stream_open {};

    explicit State(HtmlDocument &document)
        : builder(document), offset {}, total {}, paused(true), stream_open(true) {}

    State(HtmlDocument &document, String source, ParseOptions options)
        : builder(document, None(), options, ""_str, true, options.scripting), input(rstd::move(source)),
          offset(Tokenizer(input.as_str(), options.skip_bom).position()), total(input.len()) {}

    auto next(ref<str> source, bool final) -> Result<NodeId, Error> {
        Tokenizer tokenizer(source, rstd::move(context), final);
        auto result = pump(builder, tokenizer);
        context = tokenizer.release();
        consumed = tokenizer.position();
        if (result && *result != no_node && ++scripts > usize(1024))
            return Err(Error::Limit);
        return result;
    }

    auto enqueue(ref<str> markup) -> Result<empty, Error> {
        if (done || !paused)
            return Err(Error::InvalidInput);
        if (size(markup) > max_input - total)
            return Err(Error::Limit);
        total += size(markup);
        pending.push_str(markup);
        return Ok(empty {});
    }

    // Unfinished tokens can cross both a write boundary and the insertion point.
    auto join(ref<str> tail) -> Result<String, Error> {
        copied += pending.len() + size(tail);
        if (copied > max_input * usize(4))
            return Err(Error::Limit);
        pending.push_str(tail);
        return Ok(rstd::exchange(pending, String {}));
    }
};

DocumentParser::DocumentParser(HtmlDocument &document, String input, ParseOptions options)
    : state_(Box<State>::make(document, rstd::move(input), options)) {}
DocumentParser::DocumentParser(HtmlDocument &document)
    : state_(Box<State>::make(document)) {}
DocumentParser::~DocumentParser() = default;

auto DocumentParser::stream_open() const -> bool { return state_->stream_open; }
void DocumentParser::close_stream() { state_->stream_open = false; }
auto DocumentParser::blocked() const -> bool { return state_->blocked != no_node; }

void DocumentParser::observe(NodeId target, ParserObservation direct, ParserObservation subtree) {
    state_->builder.observe(target, direct, subtree);
}
auto DocumentParser::take_changes() -> Vec<ParserChange> { return state_->builder.take_changes(); }
auto DocumentParser::take_mutations() -> Vec<ParserMutation> { return state_->builder.take_mutations(); }
auto DocumentParser::take_merged_attributes() -> Vec<MergedAttributes> {
    return state_->builder.take_merged_attributes();
}

auto DocumentParser::advance() -> Result<NodeId, Error> {
    auto &state = *state_;
    if (state.done)
        return Err(Error::InvalidInput);
    state.done = true;
    if (state.total > max_input)
        return Err(Error::Limit);
    if (!state.pending.is_empty()) {
        auto combined = state.join(cut(state.input.as_str(), state.offset, state.input.len()));
        if (!combined)
            return Err(combined.unwrap_err());
        state.input = rstd::move(combined).unwrap();
        state.offset = {};
    }
    if (state.blocked != no_node) {
        state.done = false;
        return Ok(rstd::exchange(state.blocked, no_node));
    }
    auto next = state.next(cut(state.input.as_str(), state.offset, state.input.len()), !state.stream_open);
    if (!next)
        return Err(next.unwrap_err());
    state.offset += state.consumed;
    state.paused = state.stream_open || *next != no_node;
    if (state.stream_open && *next == no_node && state.offset < state.input.len()) {
        state.pending.push_str(cut(state.input.as_str(), state.offset, state.input.len()));
        state.offset = state.input.len();
    }
    state.done = !state.paused;
    return next;
}

auto DocumentParser::write(ref<str> markup) -> bool { return state_->enqueue(markup).is_ok(); }

auto DocumentParser::write(ref<str> markup, ref<InsertedScript> execute) -> Result<empty, Error> {
    auto &state = *state_;
    auto queued = state.enqueue(markup);
    if (!queued || state.blocked != no_node)
        return queued;
    auto joined = state.join(""_str);
    if (!joined)
        return Err(joined.unwrap_err());
    auto chunk = rstd::move(joined).unwrap();
    while (!chunk.is_empty()) {
        // Keep the unread suffix alive while an inserted script can reenter write().
        auto script = state.next(chunk.as_str(), false);
        if (!script)
            return Err(script.unwrap_err());
        auto tail = cut(chunk.as_str(), state.consumed, chunk.len());
        if (*script != no_node && !(*execute)(*script))
            state.blocked = *script;
        if (*script == no_node || state.blocked != no_node || tail->is_empty()) {
            state.pending.push_str(tail);
            break;
        }
        auto next = state.join(tail);
        if (!next)
            return Err(next.unwrap_err());
        chunk = rstd::move(next).unwrap();
    }
    return Ok(empty {});
}

auto HtmlDocument::table_items(NodeId root, TableCollection collection) const -> Vec<NodeId> {
    Vec<NodeId> result;
    auto has_tag = [&](NodeId id, ref<str> name) {
        const auto &node = tree.node(id);
        return node.is_html() && node.name.as_str() == name;
    };
    auto rows = [&](NodeId section) {
        for (auto child : tree.node(section).children)
            if (has_tag(child, "tr"_str))
                result.push(NodeId(child));
    };
    const auto &children = tree.node(root).children;
    if (collection == TableCollection::Bodies) {
        for (auto child : children)
            if (has_tag(child, "tbody"_str))
                result.push(NodeId(child));
    } else if (collection == TableCollection::Cells) {
        for (auto child : children)
            if (has_tag(child, "td"_str) || has_tag(child, "th"_str))
                result.push(NodeId(child));
    } else if (has_tag(root, "table"_str)) {
        for (auto child : children)
            if (has_tag(child, "thead"_str))
                rows(child);
        for (auto child : children) {
            if (has_tag(child, "tr"_str))
                result.push(NodeId(child));
            else if (has_tag(child, "tbody"_str))
                rows(child);
        }
        for (auto child : children)
            if (has_tag(child, "tfoot"_str))
                rows(child);
    } else {
        rows(root);
    }
    return result;
}

auto HtmlDocument::tab_index(NodeId id) const -> Option<int> {
    if (!tree.contains(id) || tree.node(id).kind != NodeKind::Element)
        return None();
    if (auto value = tree.unqualified_attribute(id, "tabindex"_str))
        if (auto index = leading_integer(*value))
            return index;
    const auto &element = tree.node(id);
    const auto tag = element.name.as_str();
    if ((element.is_html() || element.ns == Namespace::Svg) && (tag == "a"_str || tag == "area"_str) &&
        tree.unqualified_attribute(id, "href"_str))
        return Some(0);
    if (!element.is_html())
        return None();
    if (tree.control_kind(id) != ControlKind::None || tag == "iframe"_str)
        return Some(0);
    if (auto value = tree.unqualified_attribute(id, "contenteditable"_str);
        value && (value->is_empty() || same_ascii(*value, "true"_str) || same_ascii(*value, "plaintext-only"_str)))
        return Some(0);
    return None();
}

auto HtmlDocument::viewport_style(slice<ComputedStyle> styles) const -> ViewportStyle {
    ViewportStyle result;
    if (styles.len() != tree.nodes().len())
        return result;
    const auto has_background = [](const ComputedStyle &style) {
        return style.background.alpha || style.has_background_image();
    };
    for (auto id : tree.node(tree.root()).children) {
        const auto &root = tree.node(id);
        if (root.kind != NodeKind::Element)
            continue;
        const auto &style = styles[usize(id)];
        if (style.display == Display::None)
            break;
        result.overflow = id;
        if (has_background(style))
            result.background = id;
        if (!root.is_html() || root.name.as_str() != "html"_str || style.contained)
            break;
        for (auto child : root.children) {
            const auto &node = tree.node(child);
            if (!node.is_html() || node.name.as_str() != "body"_str)
                continue;
            const auto &body = styles[usize(child)];
            if (body.display != Display::None && !body.contained) {
                if (result.background == no_node && has_background(body))
                    result.background = child;
                if (style.overflow_x == Overflow::Visible && style.overflow_y == Overflow::Visible)
                    result.overflow = child;
            }
            break;
        }
        break;
    }
    return result;
}

auto HtmlDocument::create_element(ref<str> name, NodeId document, Namespace ns, bool preserve_case) -> NodeId {
    if (ns != Namespace::Html || preserve_case || !tree.is_html_document(document))
        return create_element_ns({ ns, name }, document);
    const auto lower = lower_name(name);
    return create_element_ns({ ns, lower.as_str() }, document);
}

auto HtmlDocument::create_element_ns(QualifiedName name, NodeId document) -> NodeId {
    const auto role = name.ns == Namespace::Html ? role_for(name.local) : ContentRole::Normal;
    const auto id = tree.create_element_ns(name, role, document);
    if (name.ns == Namespace::Html && name.local == "canvas"_str)
        update_element(tree, id);
    if (name.ns == Namespace::Html && name.local == "script"_str)
        tree.set_pending_script(id, true);
    return id;
}

auto HtmlDocument::create_html_document(Option<ref<str>> name, usize limit, Option<ref<Reclaim>> reclaim) -> Result<NodeId, Error> {
    const auto count = name ? usize(7) : usize(5);
    if (tree.node_count() + count > limit && reclaim)
        (**reclaim)();
    if (tree.node_count() + count > limit)
        return Err(Error::Limit);
    const auto document = tree.create_document();
    tree.append_child(document, tree.create_document_type(document, "html"_str));
    const auto html = tree.append_element(document, "html"_str);
    const auto head = tree.append_element(html, "head"_str);
    if (name)
        tree.append_text(tree.append_element(head, "title"_str), *name);
    tree.append_element(html, "body"_str);
    return Ok(NodeId(document));
}

auto is_custom_element_name(ref<str> name) -> bool {
    const auto first = byte(name, {});
    if (first < 'a' || first > 'z' || !name->contains("-"_str) ||
        among(name, { "annotation-xml"_str, "color-profile"_str, "font-face"_str, "font-face-src"_str, "font-face-uri"_str, "font-face-format"_str, "font-face-name"_str, "missing-glyph"_str }))
        return false;
    for (usize i {}; i < size(name); ++i) {
        const auto c = byte(name, i);
        if (!c || white(c) || c == '/' || c == '>' || c != lower(c))
            return false;
    }
    return true;
}

auto HtmlDocument::allows_shadow(ref<str> name) const -> bool {
    return among(name, { "article"_str, "aside"_str, "blockquote"_str, "body"_str, "div"_str, "footer"_str, "h1"_str, "h2"_str, "h3"_str, "h4"_str, "h5"_str, "h6"_str, "header"_str, "main"_str, "nav"_str, "p"_str, "section"_str, "span"_str }) ||
           (is_custom_element_name(name) && (shadow_disabled_.is_empty() || !shadow_disabled_.contains(String::make(name))));
}

auto HtmlDocument::attach_shadow(NodeId host, ShadowMode mode, ShadowOptions options) -> Option<NodeId> {
    if (!tree.contains(host) || !allows_shadow(tree.node(host).name.as_str()))
        return None();
    return tree.attach_shadow(host, mode, options);
}

auto HtmlDocument::inline_sheet(NodeId id, NodeHandle scope, StyleSheet *previous) -> Result<StyleSheet, Error> {
    String text;
    for (auto child : tree.node(id).children)
        if (tree.node(child).is_text())
            text.push_str(tree.node(child).text.as_str());
    auto source = style_sources_.get_mut(text);
    if (!source) {
        auto parsed = StyleSheet::parse(text.as_str());
        if (!parsed)
            return Err(parsed.unwrap_err());
        style_sources_.insert(text.clone(), StyleSource { rstd::move(parsed).unwrap() });
        source = style_sources_.get_mut(text);
    }
    (*source)->used = true;
    // Only the owning element keeps CSSOM edits when source text is shared.
    if (previous && !changed_styles_.contains(id) && previous->shares_contents((*source)->sheet)) {
        previous->set_matching(screen_style(tree.node(id)));
        return Ok(rstd::move(*previous));
    }
    auto sheet = (*source)->sheet.in_shadow(scope);
    sheet.associate(tree.handle(id), scope, ++next_sheet_);
    sheet.set_matching(screen_style(tree.node(id)));
    return Ok(rstd::move(sheet));
}

void HtmlDocument::insert_loaded_sheet(usize index, StyleSheet sheet, NodeHandle owner, bool imported) {
    NodeHandle scope {};
    if (owner.id != no_node && tree.handle(owner.id) == owner) {
        const auto root = tree.tree_root(owner.id);
        if (root != tree.root())
            scope = tree.handle(root);
        sheet.set_matching(screen_style(tree.node(owner.id)));
    }
    sheet.associate(imported ? NodeHandle {} : owner, scope, ++next_sheet_);
    if (imported)
        sheet.set_import_owner(owner);
    sheets.insert(index, rstd::move(sheet));
}

void HtmlDocument::replace_linked_sheet(NodeHandle owner, StyleSheet sheet) {
    sheets.retain([&](const StyleSheet &old) {
        return old.owner() != owner && old.import_owner() != owner;
    });
    insert_loaded_sheet(sheets.len(), rstd::move(sheet), owner, false);
}

auto HtmlDocument::invalidate_style_block(NodeId id) -> bool {
    if (!tree.contains(id) || !tree.node(id).is_html() || tree.node(id).name.as_str() != "style"_str)
        return false;
    changed_styles_.insert(NodeId(id));
    return true;
}

void HtmlDocument::refresh_style_sheets() {
    linked_styles.clear();
    rstd::collections::HashMap<NodeId, StyleSheet> previous;
    rstd::collections::HashMap<NodeId, Vec<StyleSheet>> imports;
    auto old = rstd::exchange(sheets, Vec<StyleSheet> {});
    sheets.reserve(old.len());
    for (auto &sheet : old) {
        const auto owner = sheet.owner();
        const auto importer = sheet.import_owner();
        if (importer.id != no_node) {
            if (!imports.contains_key(importer.id))
                imports.insert(NodeId(importer.id), Vec<StyleSheet> {});
            imports.get_mut(importer.id).unwrap()->push(rstd::move(sheet));
        } else if (owner.id != no_node) {
            previous.insert(NodeId(owner.id), rstd::move(sheet));
        } else {
            sheets.push(rstd::move(sheet));
        }
    }
    auto append = [&](StyleSheet sheet, bool keep_imports) {
        const auto owner = sheet.owner();
        if (keep_imports) {
            if (auto loaded = imports.get_mut(owner.id)) {
                for (auto &dependency : **loaded) {
                    if (dependency.import_owner() != owner)
                        continue;
                    dependency.set_matching(sheet.applies());
                    sheets.push(rstd::move(dependency));
                }
            }
        }
        sheets.push(rstd::move(sheet));
    };
    auto collect = [&](NodeId root, NodeHandle scope) {
        auto nodes = tree.subtree(root);
        while (auto id = nodes.next()) {
            const auto &node = tree.node(*id);
            if (!node.is_html())
                continue;
            const auto name = node.name.as_str();
            if ((name != "style"_str && name != "link"_str) || !css_type(node))
                continue;
            auto existing = previous.remove(*id);
            const bool same_owner = existing && existing->owner() == tree.handle(*id) && existing->scope() == scope;
            if (name == "link"_str) {
                if (!stylesheet_link(node))
                    continue;
                linked_styles.push({ *id, sheets.len() });
                if (same_owner) {
                    existing->set_matching(screen_style(node));
                    append(rstd::move(existing).unwrap(), true);
                }
                continue;
            }
            const auto association = same_owner ? existing->association() : 0;
            auto current = inline_sheet(*id, scope, same_owner ? &*existing : nullptr);
            if (!current)
                continue;
            const bool keep = current->association() == association;
            append(rstd::move(current).unwrap(), keep);
        }
    };
    collect(tree.root(), {});
    for (auto id : tree.shadow_roots())
        if (tree.tree_root(id, true) == tree.root())
            collect(id, tree.handle(id));
    changed_styles_.clear();
    style_sources_.retain([](const String &, StyleSource &entry) {
        return rstd::exchange(entry.used, false);
    });
}

void HtmlDocument::set_attribute(NodeId id, ref<str> name, ref<str> value, Namespace ns) {
    if (ns != Namespace::None || !tree.node(id).is_html() || !tree.is_html_document(id))
        tree.set_attribute(id, name, value, ns);
    else
        tree.set_attribute(id, lower_name(name).as_str(), value);
    update_element(tree, id);
}

void HtmlDocument::set_attribute_ns(NodeId id, ref<str> uri, ref<str> name, ref<str> value) {
    tree.set_attribute_ns(id, uri, name, value);
    if (uri->is_empty())
        update_element(tree, id);
}

auto HtmlDocument::remove_attribute_ns(NodeId id, ref<str> uri, ref<str> local_name) -> bool {
    if (!tree.remove_attribute_ns(id, uri, local_name))
        return false;
    if (uri->is_empty())
        update_element(tree, id);
    return true;
}

auto HtmlDocument::remove_attribute(NodeId id, ref<str> name) -> bool {
    if (!tree.remove_attribute(id, name))
        return false;
    update_element(tree, id);
    return true;
}

namespace {
auto omit_from_selection(const Node &item) -> bool {
    if (item.kind != NodeKind::Element)
        return false;
    const auto name = item.name.as_str();
    if (item.ns == Namespace::Svg)
        return name == "script"_str;
    return item.is_html() && among(name, { "script"_str, "iframe"_str, "frame"_str, "embed"_str, "object"_str });
}

enum class CopyKind { Clone,
                      Selection,
                      Parsed };
enum class CopyEdge { Child,
                      Template,
                      Shadow };

// Counting and copying must follow the same edges before replacing any existing content.
auto copy_descendants(const Document &source, NodeId root, NodeId result, bool deep, CopyKind kind, auto visit) -> bool {
    struct Frame {
        NodeId src, dst;
        usize index {};
    };
    Vec<Frame> path;
    auto descend = [&](NodeId src, NodeId dst, bool children) {
        if (children) {
            path.push({ src, dst });
            const auto content = source.node(src).template_contents;
            if (content != no_node) {
                const auto fragment = visit(CopyEdge::Template, content, dst);
                if (fragment == no_node)
                    return false;
                path.push({ content, fragment });
            }
        }
        const auto shadow = source.node(src).shadow_root;
        if (shadow != no_node && (kind == CopyKind::Parsed || source.node(shadow).shadow_options.clonable)) {
            const auto copy = visit(CopyEdge::Shadow, shadow, dst);
            if (copy == no_node)
                return false;
            // A shallow host clone still includes the entire clonable shadow tree.
            path.push({ shadow, copy });
        }
        return true;
    };
    if (!descend(root, result, deep))
        return false;
    while (!path.is_empty()) {
        auto &frame = path[path.len() - usize(1)];
        if (frame.index == source.node(frame.src).children.len()) {
            path.pop_back();
            continue;
        }
        const auto child = source.node(frame.src).children[frame.index++];
        if (kind == CopyKind::Selection && omit_from_selection(source.node(child)))
            continue;
        const auto next = visit(CopyEdge::Child, child, frame.dst);
        if (next == no_node || !descend(child, next, true))
            return false;
    }
    return true;
}

auto count_descendants(const Document &source, NodeId root, bool deep, CopyKind kind, usize &count, usize limit) -> bool {
    return copy_descendants(source, root, root, deep, kind, [&](CopyEdge, NodeId child, NodeId) {
        return ++count > limit ? no_node : child;
    });
}

auto copy_subtree(Document &target, const Document &source, NodeId root, bool deep, CopyKind kind,
                  NodeId document = no_node) -> NodeId {
    if (document == no_node)
        document = &target == &source ? source.node(root).document : target.root();
    auto copy = [&](NodeId id) {
        const auto &node = source.node(id);
        if (node.kind == NodeKind::Document) {
            document = target.create_document(node.format);
            target.set_compatibility_mode(document, source.compatibility_mode(id));
            return document;
        }
        if (node.kind == NodeKind::DocumentType)
            return target.create_document_type(document, node.name.as_str(), node.public_id(), node.system_id());
        if (node.kind == NodeKind::DocumentFragment)
            return target.create_fragment(document);
        if (node.kind == NodeKind::Text)
            return target.create_text(node.text.as_str(), document);
        if (node.kind == NodeKind::CDataSection)
            return target.create_cdata_section(node.text.as_str(), document);
        if (node.kind == NodeKind::Comment)
            return target.create_comment(node.text.as_str(), document);
        if (node.kind == NodeKind::ProcessingInstruction)
            return target.create_processing_instruction(node.name.as_str(), node.text.as_str(), document);
        const auto result = target.create_element_ns(node.element_name(), node.role, document);
        // Appending to the same document can move the node storage.
        for (const auto &attr : source.node(id).attributes)
            target.set_attribute_ns(result, attr.namespace_uri(), attr.name.as_str(), attr.value.as_str());
        if (source.node(id).pending_script)
            target.set_pending_script(result, true);
        if (const auto &value = source.node(id).control_value)
            target.set_control_value(result, value->as_str());
        if (const auto &checked = source.node(id).control_checked)
            target.set_control_checked(result, *checked, source.node(id).dirty_checked);
        update_element(target, result);
        return result;
    };
    const auto result = copy(root);
    copy_descendants(source, root, result, deep, kind, [&](CopyEdge edge, NodeId src, NodeId parent) {
        if (edge == CopyEdge::Template)
            return target.ensure_template_contents(parent);
        if (edge == CopyEdge::Shadow) {
            const auto &shadow = source.node(src);
            return target.attach_shadow(parent, shadow.mode, shadow.shadow_options).unwrap();
        }
        const auto next = copy(src);
        target.append_child(parent, next);
        return next;
    });
    return result;
}

void escape_markup(String &out, ref<str> text, bool attribute) {
    usize start {};
    for (usize i {}; i < size(text); ++i) {
        const auto c = byte(text, i);
        if (c != '&' && !(attribute ? c == '"' : c == '<' || c == '>'))
            continue;
        out.push_str(cut(text, start, i));
        out.push_str(c == '&' ? "&amp;"_str : c == '"' ? "&quot;"_str
                                          : c == '<'   ? "&lt;"_str
                                                       : "&gt;"_str);
        start = i + usize(1);
    }
    out.push_str(cut(text, start, size(text)));
}
} // namespace

auto HtmlDocument::refresh_selected_content(NodeId root, usize limit, Option<ref<Reclaim>> reclaim, SelectionUpdate mode,
                                            Option<ref<ContentReplaced>> replaced, NodeId pending_option) -> Result<empty, Error> {
    if (!tree.contains(root))
        return Err(Error::InvalidInput);
    if (!tree.has_selected_content())
        return Ok(empty {});
    Vec<Selection> changes;
    auto cursor = tree.subtree(root);
    auto last_owner = no_node;
    auto option = no_node;
    usize needed {};
    while (auto id = cursor.next()) {
        const auto &item = tree.node(*id);
        if (!item.is_html() || item.name.as_str() != "selectedcontent"_str)
            continue;
        const auto owner = tree.selected_content_select(*id);
        if (owner == no_node) {
            selected_contents_.remove(*id);
            continue;
        }
        if (tree.attribute(owner, "multiple"_str) &&
            (mode != SelectionUpdate::FinishMultiple || root != owner || tree.selected_option(owner) != no_node))
            continue;
        if (owner != last_owner) {
            last_owner = owner;
            option = tree.selected_option(owner);
        }
        if (option != no_node && option == pending_option)
            continue;
        Selection next { tree.handle(*id), tree.handle(owner), tree.handle(option) };
        if (auto previous = selected_contents_.get(*id); mode != SelectionUpdate::Force && previous && **previous == next)
            continue;
        if (option != no_node && !count_descendants(tree, option, true, CopyKind::Selection, needed, limit))
            return Err(Error::Limit);
        changes.push(rstd::move(next));
    }
    if (changes.is_empty())
        return Ok(empty {});
    if (tree.node_count() > limit - needed && reclaim)
        (**reclaim)();
    if (tree.node_count() > limit - needed)
        return Err(Error::Limit);
    for (const auto &entry : changes) {
        const auto id = entry.target.id;
        const auto source = entry.option.id;
        if (tree.handle(id) != entry.target || tree.handle(source) != entry.option || tree.handle(entry.owner.id) != entry.owner)
            return Err(Error::InvalidInput);
        auto removed = tree.node(id).children.clone();
        tree.set_text_content(id, ""_str);
        if (source != no_node) {
            const auto children = tree.node(source).children.clone();
            for (auto child : children)
                if (!omit_from_selection(tree.node(child)))
                    tree.append_child(id, copy_subtree(tree, tree, child, true, CopyKind::Selection));
        }
        selected_contents_.insert(NodeId(id), Selection(entry));
        if (replaced && (!removed.is_empty() || !tree.node(id).children.is_empty()))
            (**replaced)(id, removed.as_slice());
    }
    return Ok(empty {});
}

auto HtmlDocument::parse_document(ref<str> markup, usize limit, Option<ref<Reclaim>> reclaim, bool declarative_shadow_roots)
    -> Result<NodeId, Error> {
    auto parsed = parse_html(markup, None(), { .declarative_shadow_roots = Some(bool(declarative_shadow_roots)) }, false);
    if (!parsed)
        return Err(parsed.unwrap_err());
    const auto count = parsed->tree.node_count();
    if (count > limit)
        return Err(Error::Limit);
    if (tree.node_count() > limit - count && reclaim)
        (**reclaim)();
    if (tree.node_count() > limit - count)
        return Err(Error::Limit);
    return Ok(copy_subtree(tree, parsed->tree, parsed->tree.root(), true, CopyKind::Parsed));
}

auto HtmlDocument::clone_node(NodeId id, bool deep, usize limit, Option<ref<Reclaim>> reclaim, NodeId document)
    -> Result<NodeId, Error> {
    if (!tree.contains(id) || tree.node(id).host != no_node ||
        (document != no_node && (!tree.contains(document) || tree.node(document).kind != NodeKind::Document ||
                                 tree.node(id).kind == NodeKind::Document)))
        return Err(Error::InvalidInput);
    usize count { 1 };
    if (count > limit || !count_descendants(tree, id, deep, CopyKind::Clone, count, limit))
        return Err(Error::Limit);
    if (tree.node_count() > limit - count && reclaim)
        (**reclaim)();
    if (tree.node_count() > limit - count || !tree.contains(id) || (document != no_node && !tree.contains(document)))
        return Err(Error::Limit);
    return Ok(copy_subtree(tree, tree, id, deep, CopyKind::Clone, document));
}

auto HtmlDocument::set_inner_html(NodeId id, ref<str> markup, usize limit, Option<ref<Reclaim>> reclaim,
                                  NodeId context_id, bool declarative_shadow_roots)
    -> Result<empty, Error> {
    if (!tree.contains(id) || (tree.node(id).kind != NodeKind::DocumentFragment && tree.node(id).kind != NodeKind::Element))
        return Err(Error::InvalidInput);
    if (context_id == no_node)
        context_id = tree.node(id).kind == NodeKind::DocumentFragment ? tree.node(id).storage_parent() : id;
    if (!tree.contains(context_id) || tree.node(context_id).kind != NodeKind::Element)
        return Err(Error::InvalidInput);
    const auto &context = tree.node(context_id);
    const ParseOptions options { .scripting = scripting, .context_namespace = context.ns, .context_mode = tree.compatibility_mode(context_id), .declarative_shadow_roots = Some(bool(declarative_shadow_roots)) };
    auto parsed = parse_html(markup, Some(context.name.as_str()), options, false, context.attribute("encoding"_str).unwrap_or(""_str), this);
    if (!parsed)
        return Err(parsed.unwrap_err());
    const auto &fragment = parsed->tree;
    const bool is_template = tree.node(id).is_html() && tree.node(id).name.as_str() == "template"_str;
    const auto added = fragment.node_count() - usize(1) +
                       usize(is_template && tree.node(id).template_contents == no_node ? 1 : 0);
    if (tree.node_count() + added > limit && reclaim)
        (**reclaim)();
    if (tree.node_count() + added > limit || !tree.contains(id))
        return Err(Error::Limit);
    if (is_template)
        id = tree.ensure_template_contents(id);
    tree.set_text_content(id, ""_str);
    for (auto child : fragment.node(fragment.root()).children)
        tree.append_child(id, copy_subtree(tree, fragment, child, true, CopyKind::Parsed));
    return Ok(empty {});
}

namespace {
auto serialized_element_name(const Node &node) -> ref<str> {
    return node.is_html() || node.ns == Namespace::Svg || node.ns == Namespace::MathML
               ? node.name.as_str()
               : node.qualified_name();
}

auto serialize(const Document &tree, NodeId id, bool scripting, bool outer,
               bool serializable_roots = false, slice<NodeId> shadow_roots = {}, slice<ComputedStyle> svg_styles = {},
               slice<NodeId> definitions = {}, bool definition = false) -> String {
    String out;
    struct Frame {
        NodeId id;
        usize index {};
    };
    Vec<Frame> path;
    auto descend = [&](NodeId element) {
        path.push({ element });
        const auto shadow = tree.node(element).shadow_root;
        if (shadow == no_node)
            return;
        const auto &root = tree.node(shadow);
        const auto &options = root.shadow_options;
        if (!(serializable_roots && options.serializable) && position(shadow_roots, shadow) == shadow_roots.len())
            return;
        out.push_str(root.mode == ShadowMode::Open ? "<template shadowrootmode=\"open\""_str
                                                   : "<template shadowrootmode=\"closed\""_str);
        if (options.delegates_focus)
            out.push_str(" shadowrootdelegatesfocus=\"\""_str);
        if (options.serializable)
            out.push_str(" shadowrootserializable=\"\""_str);
        if (options.manual_slot_assignment)
            out.push_str(" shadowrootslotassignment=\"manual\""_str);
        if (options.clonable)
            out.push_str(" shadowrootclonable=\"\""_str);
        out.push_ascii('>');
        path.push({ shadow });
    };
    auto visit = [&](NodeId child) {
        const auto &item = tree.node(child);
        if (item.kind == NodeKind::DocumentType) {
            out.push_str("<!DOCTYPE "_str);
            out.push_str(item.name.as_str());
            out.push_ascii('>');
        } else if (item.kind == NodeKind::Comment) {
            out.push_str("<!--"_str);
            out.push_str(item.text.as_str());
            out.push_str("-->"_str);
        } else if (item.kind == NodeKind::ProcessingInstruction) {
            out.push_str("<?"_str);
            out.push_str(item.name.as_str());
            out.push_ascii(' ');
            out.push_str(item.text.as_str());
            out.push_str("?>"_str);
        } else if (item.is_text()) {
            const auto parent = item.parent;
            const auto mode = parent != no_node && tree.node(parent).is_html()
                                  ? text_mode(tree.node(parent).name.as_str(), scripting)
                                  : TextMode::Data;
            if (mode == TextMode::RawText || mode == TextMode::PlainText)
                out.push_str(item.text.as_str());
            else
                escape_markup(out, item.text.as_str(), false);
        } else if (item.kind == NodeKind::Element) {
            out.push_ascii('<');
            out.push_str(serialized_element_name(item));
            String presentation;
            const bool svg = item.ns == Namespace::Svg && usize(child) < svg_styles.len();
            if (svg)
                presentation = svg_styles[usize(child)].svg_presentation(child == id && !definition);
            const bool path = svg && item.name.as_str() == "path"_str;
            if (path && !svg_styles[usize(child)].svg_path.is_empty()) {
                out.push_str(" d=\""_str);
                escape_markup(out, svg_styles[usize(child)].svg_path.as_str(), true);
                out.push_ascii('"');
            }
            for (const auto &attr : item.attributes) {
                if (path && attr.name.as_str() == "d"_str)
                    continue;
                out.push_ascii(' ');
                out.push_str(attr.name.as_str());
                out.push_str("=\""_str);
                escape_markup(out, attr.value.as_str(), true);
                if (!presentation.is_empty() && attr.name.as_str() == "style"_str) {
                    out.push_ascii(';');
                    escape_markup(out, presentation.as_str(), true);
                    presentation.clear();
                }
                out.push_ascii('"');
            }
            if (!presentation.is_empty()) {
                out.push_str(" style=\""_str);
                escape_markup(out, presentation.as_str(), true);
                out.push_ascii('"');
            }
            out.push_ascii('>');
            if (!item.is_html() || !is_void(item.name.as_str()))
                descend(child);
        }
    };
    if (outer)
        visit(id);
    else
        descend(id);
    while (!path.is_empty()) {
        auto &frame = path[path.len() - usize(1)];
        const auto &node = tree.node(frame.id);
        const auto &children = node.template_contents == no_node ? node.children : tree.node(node.template_contents).children;
        if (frame.index < children.len()) {
            visit(children[frame.index++]);
            continue;
        }
        if (frame.id == id && !definitions.is_empty()) {
            out.push_str("<defs>"_str);
            for (auto target : definitions)
                out.push_str(serialize(tree, target, scripting, true, false, {}, svg_styles, {}, true).as_str());
            out.push_str("</defs>"_str);
        }
        if (outer || frame.id != id) {
            out.push_str("</"_str);
            out.push_str(node.host != no_node ? "template"_str : serialized_element_name(node));
            out.push_ascii('>');
        }
        path.pop_back();
    }
    return out;
}
} // namespace

auto HtmlDocument::inner_html(NodeId id, bool serializable_roots, slice<NodeId> shadow_roots) const -> String {
    return serialize(tree, id, scripting, false, serializable_roots, shadow_roots);
}
auto HtmlDocument::outer_html(NodeId id) const -> String { return serialize(tree, id, scripting, true); }
namespace {
auto svg_use_fragment(const Document &tree, NodeId id) -> Option<ref<str>> {
    const auto &node = tree.node(id);
    if (node.ns != Namespace::Svg || node.name.as_str() != "use"_str)
        return None();
    auto href = tree.unqualified_attribute(id, "href"_str);
    if (!href)
        href = tree.attribute(id, "xlink:href"_str);
    return href ? (*href)->strip_prefix("#"_str) : None<ref<str>>();
}
} // namespace

auto HtmlDocument::svg_revision(NodeId id, const StyleCache &styles) const -> rstd::uint64_t {
    // The first matching ID can change even when the referencing subtree did not.
    auto cursor = tree.subtree(id);
    while (auto node = cursor.next())
        if (svg_use_fragment(tree, *node))
            return styles.subtree_revision(tree.tree_root(id));
    return styles.subtree_revision(id);
}

auto HtmlDocument::svg_markup(NodeId id, slice<ComputedStyle> styles) const -> String {
    Vec<NodeId> definitions;
    for (usize i {}; i <= definitions.len(); ++i) {
        auto cursor = tree.subtree(i == usize() ? id : definitions[i - usize(1)]);
        while (auto node = cursor.next()) {
            auto fragment = svg_use_fragment(tree, *node);
            if (!fragment)
                continue;
            const auto target = tree.element_by_id(tree.tree_root(id), *fragment);
            if (target == no_node || tree.node(target).ns != Namespace::Svg ||
                tree.host_including_contains(id, target) || tree.host_including_contains(target, id))
                continue;
            bool covered = false;
            for (auto existing : definitions)
                if (tree.host_including_contains(existing, target)) {
                    covered = true;
                    break;
                }
            if (!covered)
                definitions.push(NodeId(target));
        }
    }
    return serialize(tree, id, scripting, true, false, {}, styles, definitions.as_slice());
}

auto parse(ref<str> input, ParseOptions options) -> Result<HtmlDocument, Error> {
    return parse_html(input, None(), options);
}

auto parse_fragment(ref<str> input, ref<str> context_tag, ParseOptions options) -> Result<HtmlDocument, Error> {
    return parse_html(input, Some(context_tag), options);
}
} // namespace veccss::html
