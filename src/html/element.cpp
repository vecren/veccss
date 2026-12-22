module veccss;
import rstd;
import :ascii;
import :html.syntax;
import :html.element;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html::detail {
namespace {
auto integer(ref<str> text) -> Option<int> {
    text = text.trim_ascii();
    if (text->is_empty())
        return None();
    const bool negative = byte(text, usize()) == '-';
    const usize first(negative || byte(text, usize()) == '+');
    if (first == size(text))
        return None();
    unsigned value {};
    for (auto i = first; i < size(text); ++i) {
        const auto c = byte(text, i);
        if (!ascii::digit(c) || value > 214748364u || (value == 214748364u && c > '7'))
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
    value = value.trim_ascii();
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
    value = value.trim_ascii();
    usize position {};
    while (ascii::digit(byte(value, position)))
        ++position;
    if (position == usize())
        return None();
    auto end = position;
    if (byte(value, position) == '.') {
        ++position;
        while (ascii::digit(byte(value, position)))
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

} // namespace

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

auto leading_integer(ref<str> value) -> Option<int> {
    value = value.trim_ascii();
    const auto first = usize(byte(value, {}) == '+' || byte(value, {}) == '-');
    auto end = first;
    while (ascii::digit(byte(value, end)))
        ++end;
    return integer(cut(value, {}, end));
}

namespace {
auto table_span(ref<str> value, Index minimum, Index maximum) -> Index {
    value = value.trim_ascii();
    const bool negative = byte(value, {}) == '-';
    auto i = usize(negative || byte(value, {}) == '+');
    if (!ascii::digit(byte(value, i)))
        return 1;
    Index parsed {};
    while (ascii::digit(byte(value, i)) && parsed < maximum)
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
    const auto rules = ascii::lowercase(attr("rules"_str));
    const auto frame = ascii::lowercase(attr("frame"_str));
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

} // namespace

void update_element(Document &tree, NodeId id, bool refresh_image) {
    if (!tree.node(id).is_html())
        return;
    const auto tag = tree.node(id).name.as_str();
    auto attr = [&](ref<str> key) {
        return tree.node(id).attribute(key).unwrap_or(""_str);
    };
    if (tag == "a"_str) {
        tree.set_link(id, attr("href"_str));
    } else if (refresh_image && tag == "img"_str) {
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
    const auto align = ascii::lowercase(attr("align"_str).trim_ascii());
    const auto direction = ascii::lowercase(attr("dir"_str).trim_ascii());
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
        auto attr_size = attr("size"_str).trim_ascii();
        if (auto font_size = integer(attr_size)) {
            const auto relative = byte(attr_size, usize()) == '+' || byte(attr_size, usize()) == '-';
            const auto scale = relative ? 3 + rstd::cmp::min(4, rstd::cmp::max(-2, *font_size)) : *font_size;
            constexpr ref<str> sizes[] { "0.625em"_str, "0.8125em"_str, "1em"_str, "1.125em"_str, "1.5em"_str, "2em"_str, "3em"_str };
            hint(css, "font-size"_str, sizes[rstd::cmp::min(7, rstd::cmp::max(1, scale)) - 1]);
        }
    }
    if (among(tag, { "ol"_str, "ul"_str, "li"_str })) {
        const auto type = attr("type"_str).trim_ascii();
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
        const auto valign = ascii::lowercase(attr("valign"_str).trim_ascii());
        if (among(valign.as_str(), { "top"_str, "middle"_str, "bottom"_str, "baseline"_str }))
            hint(css, "vertical-align"_str, valign.as_str());
    }
    if (tag == "img"_str) {
        if (auto border = tree.node(id).attribute("border"_str)) {
            const auto length = (*border)->is_empty() || ascii::equal(*border, "border"_str) ? "1"_str : *border;
            hint_length(css, "border-width"_str, length, false);
            css.push_str("border-style:solid;"_str);
        }
    }
    if (tag == "table"_str)
        table_attributes(tree, id, css);
    tree.set_hint(id, css.as_str());
}

} // namespace veccss::html::detail
