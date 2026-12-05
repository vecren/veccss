module veccss.html;
using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html {
namespace {
constexpr usize max_input { 16 * 1024 * 1024 }, max_nodes { 262144 }, max_depth { 256 }, max_attributes { 1024 };
constexpr auto default_css = R"css(
html, body, div, p, blockquote, address, center, form, fieldset, pre, noscript,
noframes, frameset, dl, dt, dd, ol, ul, dir, menu, hr, h1, h2, h3, h4, h5, h6 { display:block; }
head, title, style, script, meta, base, link, frame, param, col, colgroup { display:none; }
body { margin:8px; }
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
pre, textarea { white-space:pre; }
u, a[href] { text-decoration:underline; }
s, strike, del { text-decoration:line-through; }
a[href] { color:#0000ee; }
center { text-align:center; }
ul, dir, menu, ol { padding-left:2em; }
ul, dir, menu { list-style-type:disc; }
ol { list-style-type:decimal; }
ol ol, ul ul, ul ol, ol ul { margin-top:0; margin-bottom:0; }
li { display:list-item; }
table { display:table; }
caption { display:table-caption; text-align:center; }
thead, tbody, tfoot { display:table-row-group; }
tr { display:table-row; }
td, th { display:table-cell; padding:1px; }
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
auto letter(unsigned c) -> bool { return lower(c) >= 'a' && lower(c) <= 'z'; }
auto digit(unsigned c) -> bool { return c >= '0' && c <= '9'; }
auto name_byte(unsigned c) -> bool { return letter(c) || digit(c) || c == '-' || c == ':' || c == '_' || c == '.'; }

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

struct Entity {
    ref<str> name;
    char32_t value;
};
constexpr Entity entities[] {
#include "entities.inc"
};

auto compare(ref<str> a, ref<str> b) -> int {
    usize i {};
    for (; i < size(a) && i < size(b); ++i) {
        if (byte(a, i) != byte(b, i))
            return byte(a, i) < byte(b, i) ? -1 : 1;
    }
    return size(a) < size(b) ? -1 : size(a) > size(b) ? 1
                                                      : 0;
}

auto entity_value(ref<str> name) -> Option<char32_t> {
    unsigned first {}, end = sizeof(entities) / sizeof(*entities);
    while (first < end) {
        const auto middle = first + (end - first) / 2;
        const auto order = compare(name, entities[middle].name);
        if (order == 0)
            return Some(char32_t(entities[middle].value));
        if (order < 0)
            end = middle;
        else
            first = middle + 1;
    }
    return None();
}

struct Reference {
    char32_t value;
    usize end;
};

auto character_reference(ref<str> input, usize first, bool attribute) -> Option<Reference> {
    auto end = first + usize(1);
    if (byte(input, end) == '#') {
        ++end;
        const auto hex = lower(byte(input, end)) == 'x';
        if (hex)
            ++end;
        const unsigned base = hex ? 16 : 10;
        const auto start = end;
        unsigned number {};
        for (; end < size(input); ++end) {
            const auto c = lower(byte(input, end));
            const auto d = digit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                                                     : 16;
            if (d >= base)
                break;
            number = number <= 0x10ffff ? number * base + d : 0x110000;
        }
        if (end == start)
            return None();
        if (!number || number > 0x10ffff || (number >= 0xd800 && number <= 0xdfff))
            number = 0xfffd;
        return Some(Reference { char32_t(number), end + usize(byte(input, end) == ';') });
    }
    const auto start = end;
    while (letter(byte(input, end)) || digit(byte(input, end)))
        ++end;
    const auto terminator = byte(input, end);
    if (end == start || (attribute && terminator == '='))
        return None();
    auto value = entity_value(cut(input, start, end));
    return value ? Some(Reference { *value, end + usize(terminator == ';') }) : None<Reference>();
}

auto decode(ref<str> text, bool attribute = false, bool raw = false) -> String {
    String result;
    usize copied {};
    for (usize i {}; i < size(text);) {
        auto c = byte(text, i);
        if (c == '&' && !raw) {
            if (auto entity = character_reference(text, i, attribute)) {
                result.push_str(cut(text, copied, i));
                result.push(entity->value);
                i = copied = entity->end;
                continue;
            }
        } else if (c == 0 || c == '\r') {
            result.push_str(cut(text, copied, i));
            result.push(c == 0 ? char32_t(0xfffd) : char32_t('\n'));
            i += usize(c == '\r' && byte(text, i + usize(1)) == '\n' ? 2 : 1);
            copied = i;
            continue;
        }
        ++i;
    }
    result.push_str(cut(text, copied, size(text)));
    return result;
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

struct Tag {
    String name;
    Vec<Attribute> attributes;
    bool closing {};
};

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

class Parser {
    ref<str> input_;
    usize cursor_ {};
    HtmlDocument result_;
    Vec<NodeId> stack_;
    NodeId html_ { no_node }, head_ { no_node }, body_ { no_node };
    bool titled_ {}, attribute_limit_ {};

    auto ch() const -> unsigned { return byte(input_, cursor_); }
    void skip_space() {
        while (white(ch()))
            ++cursor_;
    }
    auto starts(ref<str> token, usize offset, bool ignore_case = false) const -> bool {
        if (offset + size(token) > size(input_))
            return false;
        for (usize i {}; i < size(token); ++i) {
            const auto actual = byte(input_, offset + i), expected = byte(token, i);
            if (actual != expected && (!ignore_case || lower(actual) != lower(expected)))
                return false;
        }
        return true;
    }
    auto parent() const -> NodeId { return stack_[stack_.len() - usize(1)]; }
    auto in_head() const -> bool { return body_ == no_node && !stack_.is_empty() && stack_[usize()] == head_; }
    auto name(NodeId id) const -> ref<str> { return result_.tree.node(id).name.as_str(); }
    auto attr(NodeId id, ref<str> key) const -> ref<str> {
        return result_.tree.node(id).attribute(key).unwrap_or(""_str);
    }

    void start_body(ref<str> tag = "body"_str) {
        if (body_ == no_node) {
            stack_.clear();
            body_ = result_.tree.append_element(html_, tag);
        }
        if (stack_.is_empty())
            stack_.push(NodeId(body_));
    }

    auto read_tag() -> Option<Tag> {
        auto start = cursor_ + usize(1);
        const auto closing = byte(input_, start) == '/';
        if (closing)
            ++start;
        if (!letter(byte(input_, start)))
            return None();
        cursor_ = start;
        while (name_byte(ch()))
            ++cursor_;
        Tag tag { lower_name(cut(input_, start, cursor_)), {}, closing };
        while (cursor_ < size(input_)) {
            skip_space();
            if (ch() == '>') {
                ++cursor_;
                return Some(rstd::move(tag));
            }
            if (ch() == '<' || cursor_ == size(input_))
                break;
            start = cursor_;
            while (name_byte(ch()))
                ++cursor_;
            if (start == cursor_) {
                ++cursor_;
                continue;
            }
            auto attribute = lower_name(cut(input_, start, cursor_));
            skip_space();
            auto value = attribute.clone();
            if (ch() == '=') {
                ++cursor_;
                skip_space();
                if (ch() == '\'' || ch() == '"') {
                    const auto quote = ch();
                    const auto first = ++cursor_;
                    while (cursor_ < size(input_) && ch() != quote)
                        ++cursor_;
                    value = decode(cut(input_, first, cursor_), true);
                    if (ch() == quote)
                        ++cursor_;
                } else {
                    const auto first = cursor_;
                    while (cursor_ < size(input_) && !white(ch()) && ch() != '>' && ch() != '<')
                        ++cursor_;
                    value = decode(cut(input_, first, cursor_), true);
                }
            }
            if (!closing) {
                if (tag.attributes.len() == max_attributes) {
                    attribute_limit_ = true;
                    return None();
                }
                tag.attributes.push({ rstd::move(attribute), rstd::move(value) });
            }
        }
        return None();
    }

    void declaration() {
        if (starts("<!--"_str, cursor_)) {
            cursor_ += usize(4);
            while (cursor_ < size(input_) && !starts("-->"_str, cursor_))
                ++cursor_;
            if (cursor_ < size(input_))
                cursor_ += usize(3);
            return;
        }
        unsigned quote {}, subset {};
        for (cursor_ += usize(2); cursor_ < size(input_); ++cursor_) {
            const auto c = ch();
            if (quote) {
                if (c == quote)
                    quote = 0;
            } else if (c == '\'' || c == '"') {
                quote = c;
            } else if (c == '[') {
                ++subset;
            } else if (c == ']' && subset) {
                --subset;
            } else if (c == '>' && !subset) {
                ++cursor_;
                break;
            }
        }
    }

    void attributes(NodeId id, const Tag &tag) {
        for (const auto &entry : tag.attributes) {
            const auto key = entry.name.as_str();
            if (!result_.tree.node(id).attribute(key))
                result_.tree.set_attribute(id, key, entry.value.as_str());
        }
    }

    void close_open(initializer_list<ref<str>> targets, initializer_list<ref<str>> boundaries = {}) {
        for (auto i = stack_.len(); i > usize(1); --i) {
            auto open = name(stack_[i - usize(1)]);
            if (among(open, targets)) {
                stack_.truncate(i - usize(1));
                return;
            }
            if (among(open, boundaries))
                return;
        }
    }

    void implied_end(ref<str> open) {
        if (among(open, { "address"_str, "blockquote"_str, "center"_str, "dd"_str, "dir"_str, "div"_str, "dl"_str, "dt"_str, "fieldset"_str, "form"_str, "h1"_str, "h2"_str, "h3"_str, "h4"_str, "h5"_str, "h6"_str, "hr"_str, "li"_str, "menu"_str, "ol"_str, "p"_str, "pre"_str, "table"_str, "ul"_str }))
            close_open({ "p"_str }, { "td"_str, "th"_str, "table"_str });
        if (open == "li"_str)
            close_open({ "li"_str }, { "ol"_str, "ul"_str, "dir"_str, "menu"_str });
        if (among(open, { "dt"_str, "dd"_str }))
            close_open({ "dt"_str, "dd"_str }, { "dl"_str });
        if (among(open, { "option"_str, "optgroup"_str }))
            close_open({ "option"_str }, { "optgroup"_str, "select"_str });
        if (open == "optgroup"_str)
            close_open({ "optgroup"_str }, { "select"_str });
        if (among(open, { "td"_str, "th"_str }))
            close_open({ "td"_str, "th"_str }, { "tr"_str, "table"_str });
        if (open == "tr"_str)
            close_open({ "tr"_str }, { "thead"_str, "tbody"_str, "tfoot"_str, "table"_str });
        if (among(open, { "thead"_str, "tbody"_str, "tfoot"_str }))
            close_open({ "thead"_str, "tbody"_str, "tfoot"_str }, { "table"_str });
        if (among(open, { "colgroup"_str, "thead"_str, "tbody"_str, "tfoot"_str, "tr"_str }))
            close_open({ "colgroup"_str }, { "table"_str });
        if (open == "a"_str)
            close_open({ "a"_str });
    }

    void apply_semantics(NodeId id, ref<str> tag) {
        auto &tree = result_.tree;
        if (tag == "a"_str) {
            tree.set_link(id, attr(id, "href"_str));
        } else if (tag == "img"_str) {
            const auto src = attr(id, "src"_str);
            auto alt = attr(id, "alt"_str);
            tree.set_resource(id, src);
            if (src->is_empty() && !alt->is_empty())
                tree.append_text(id, alt);
        } else if (tag == "ol"_str) {
            if (auto start = integer(attr(id, "start"_str)))
                tree.set_list_start(id, *start);
        } else if (tag == "li"_str) {
            if (auto value = integer(attr(id, "value"_str)))
                tree.set_list_value(id, *value);
        } else if (among(tag, { "td"_str, "th"_str })) {
            const auto columns = integer(attr(id, "colspan"_str)).unwrap_or(1);
            const auto rows = integer(attr(id, "rowspan"_str)).unwrap_or(1);
            tree.set_table_span(id, columns >= 0 ? Index(columns) : 1, rows >= 0 ? Index(rows) : 1);
        }
    }

    void presentational_hints(NodeId id, ref<str> tag) {
        String css;
        const auto align = lower_name(trim(attr(id, "align"_str)));
        const auto direction = lower_name(trim(attr(id, "dir"_str)));
        if (among(direction.as_str(), { "ltr"_str, "rtl"_str }))
            hint(css, "direction"_str, direction.as_str());
        if (tag == "img"_str) {
            if (among(align.as_str(), { "top"_str, "middle"_str, "bottom"_str }))
                hint(css, "vertical-align"_str, align.as_str());
        } else if (tag == "table"_str && align.as_str() == "center"_str) {
            css.push_str("margin-left:auto;margin-right:auto;"_str);
        } else if (among(align.as_str(), { "left"_str, "right"_str, "center"_str, "justify"_str })) {
            hint(css, "text-align"_str, align.as_str());
        }

        hint(css, "background-color"_str, attr(id, "bgcolor"_str));
        if (tag == "body"_str)
            hint(css, "color"_str, attr(id, "text"_str));
        if (among(tag, { "img"_str, "table"_str, "td"_str, "th"_str, "hr"_str, "col"_str, "colgroup"_str })) {
            hint_length(css, "width"_str, attr(id, "width"_str));
            hint_length(css, "height"_str, attr(id, "height"_str));
        }
        if (tag == "font"_str || tag == "basefont"_str) {
            hint(css, "font-family"_str, attr(id, "face"_str));
            hint(css, "color"_str, attr(id, "color"_str));
            auto attr_size = trim(attr(id, "size"_str));
            if (auto font_size = integer(attr_size)) {
                const auto relative = byte(attr_size, usize()) == '+' || byte(attr_size, usize()) == '-';
                const auto scale = relative ? 3 + rstd::cmp::min(4, rstd::cmp::max(-2, *font_size)) : *font_size;
                constexpr ref<str> sizes[] { "0.625em"_str, "0.8125em"_str, "1em"_str, "1.125em"_str, "1.5em"_str, "2em"_str, "3em"_str };
                hint(css, "font-size"_str, sizes[rstd::cmp::min(7, rstd::cmp::max(1, scale)) - 1]);
            }
        }
        if (among(tag, { "ol"_str, "ul"_str, "li"_str })) {
            const auto type = trim(attr(id, "type"_str));
            const auto marker = type == "1"_str                                           ? "decimal"_str
                                : type == "a"_str                                         ? "lower-alpha"_str
                                : type == "A"_str                                         ? "upper-alpha"_str
                                : type == "i"_str                                         ? "lower-roman"_str
                                : type == "I"_str                                         ? "upper-roman"_str
                                : among(type, { "disc"_str, "circle"_str, "square"_str }) ? type
                                                                                          : ""_str;
            hint(css, "list-style-type"_str, marker);
        }
        if (among(tag, { "td"_str, "th"_str, "tr"_str })) {
            const auto valign = lower_name(trim(attr(id, "valign"_str)));
            if (among(valign.as_str(), { "top"_str, "middle"_str, "bottom"_str, "baseline"_str }))
                hint(css, "vertical-align"_str, valign.as_str());
        }
        if (tag == "table"_str || tag == "img"_str) {
            if (auto border = tree_attribute(id, "border"_str)) {
                const auto length = same_ascii(*border, "border"_str) ? "1"_str : *border;
                hint_length(css, "border-width"_str, length, false);
                css.push_str("border-style:solid;"_str);
            }
        }
        if (tag == "td"_str || tag == "th"_str) {
            for (auto i = stack_.len(); i > usize(); --i) {
                const auto ancestor = stack_[i - usize(1)];
                if (name(ancestor) == "table"_str) {
                    hint_length(css, "padding"_str, attr(ancestor, "cellpadding"_str), false);
                    break;
                }
            }
        }
        if (!css.is_empty())
            result_.tree.set_hint(id, css.as_str());
    }

    auto tree_attribute(NodeId id, ref<str> key) const -> Option<ref<str>> {
        return result_.tree.node(id).attribute(key);
    }

    auto raw_text(NodeId id, ref<str> tag) -> Result<empty, Error> {
        const auto first = cursor_;
        while (cursor_ < size(input_)) {
            const auto ending = cursor_ + usize(2) + size(tag);
            if (starts("</"_str, cursor_) && ending < size(input_) &&
                starts(tag, cursor_ + usize(2), true) &&
                (white(byte(input_, ending)) || byte(input_, ending) == '>'))
                break;
            ++cursor_;
        }
        const auto style = tag == "style"_str;
        const auto title = tag == "title"_str;
        auto content = decode(cut(input_, first, cursor_), false, style || tag == "script"_str);
        result_.tree.append_text(id, content.as_str());
        if (title && !titled_) {
            result_.title = String::make(trim(content.as_str()));
            titled_ = true;
        }
        if (style) {
            const auto type = trim(attr(id, "type"_str));
            const auto media = trim(attr(id, "media"_str));
            bool screen = media->is_empty();
            for (usize begin {}; begin < size(media) && !screen;) {
                auto end = begin;
                while (end < size(media) && byte(media, end) != ',')
                    ++end;
                const auto item = trim(cut(media, begin, end));
                screen = same_ascii(item, "screen"_str) || same_ascii(item, "all"_str);
                begin = end + usize(1);
            }
            if (screen && (type->is_empty() || same_ascii(type, "text/css"_str))) {
                auto sheet = StyleSheet::parse(content.as_str());
                if (sheet.is_ok())
                    result_.sheets.push(rstd::move(sheet).unwrap());
                else if (sheet.unwrap_err() == Error::Limit)
                    return Err(Error::Limit);
            }
        }
        if (cursor_ < size(input_))
            (void)read_tag();
        return Ok(empty {});
    }

    auto open(const Tag &tag) -> Result<empty, Error> {
        const auto tag_name = tag.name.as_str();
        if (tag_name == "html"_str || tag_name == "head"_str) {
            const auto id = tag_name == "html"_str ? html_ : head_;
            attributes(id, tag);
            presentational_hints(id, tag_name);
            if (id == head_ && body_ == no_node && stack_.is_empty())
                stack_.push(NodeId(head_));
            return Ok(empty {});
        }
        if ((tag_name == "body"_str || tag_name == "frameset"_str) && body_ == no_node) {
            start_body(tag_name);
            attributes(body_, tag);
            presentational_hints(body_, tag_name);
            return Ok(empty {});
        }
        if (tag_name == "body"_str && (name(body_) != "frameset"_str || name(parent()) != "noframes"_str)) {
            attributes(body_, tag);
            presentational_hints(body_, tag_name);
            return Ok(empty {});
        }

        const bool head_object = in_head() && (parent() != head_ || tag_name == "object"_str);
        const bool head_content = body_ == no_node &&
                                  (head_object || among(tag_name, { "title"_str, "style"_str, "script"_str, "base"_str, "meta"_str, "link"_str, "isindex"_str }));
        if (!head_content) {
            start_body();
            implied_end(tag_name);
            auto table_parent = name(parent());
            if (among(tag_name, { "tr"_str, "td"_str, "th"_str }) && table_parent == "table"_str) {
                stack_.push(result_.tree.append_element(parent(), "tbody"_str));
                table_parent = name(parent());
            }
            if (among(tag_name, { "td"_str, "th"_str }) && among(table_parent, { "tbody"_str, "thead"_str, "tfoot"_str }))
                stack_.push(result_.tree.append_element(parent(), "tr"_str));
        }
        const auto role = tag_name == "img"_str  ? ContentRole::Image
                          : tag_name == "br"_str ? ContentRole::LineBreak
                                                 : ContentRole::Normal;
        const auto id = result_.tree.append_element(head_content && !in_head() ? head_ : parent(), tag_name, role);
        attributes(id, tag);
        apply_semantics(id, tag_name);
        presentational_hints(id, tag_name);
        if (among(tag_name, { "title"_str, "style"_str, "script"_str, "textarea"_str }))
            return raw_text(id, tag_name);
        if (!among(tag_name, { "area"_str, "base"_str, "basefont"_str, "br"_str, "col"_str, "frame"_str, "hr"_str, "img"_str, "input"_str, "isindex"_str, "link"_str, "meta"_str, "param"_str }))
            stack_.push(NodeId(id));
        return Ok(empty {});
    }

    void text(usize first, usize end) {
        const auto source = cut(input_, first, end);
        const bool in_head_object = in_head() && parent() != head_;
        if (source->is_empty() || (body_ == no_node && !in_head_object && trim(source)->is_empty()))
            return;
        if (!in_head_object)
            start_body();
        auto value = decode(source);
        result_.tree.append_text(parent(), value.as_str());
    }

  public:
    explicit Parser(ref<str> input) : input_(input) {}

    auto run() -> Result<HtmlDocument, Error> {
        auto sheet = StyleSheet::parse(default_css, StyleOrigin::UserAgent);
        if (sheet.is_err())
            return Err(sheet.unwrap_err());
        result_.sheets.push(rstd::move(sheet).unwrap());
        html_ = result_.tree.append_element(result_.tree.root(), "html"_str);
        head_ = result_.tree.append_element(html_, "head"_str);
        if (starts("\uFEFF"_str, usize()))
            cursor_ += usize(3);
        while (cursor_ < size(input_)) {
            if (stack_.len() > max_depth || result_.tree.nodes().len() > max_nodes)
                return Err(Error::Limit);
            const auto first = cursor_;
            if (ch() == '<') {
                const auto next = byte(input_, cursor_ + usize(1));
                if (next == '!' || next == '?') {
                    declaration();
                    continue;
                }
                if (auto tag = read_tag()) {
                    if (tag->closing) {
                        if (tag->name.as_str() == "head"_str && in_head())
                            stack_.clear();
                        else
                            close_open({ tag->name.as_str() });
                    } else if (auto opened = open(*tag); opened.is_err())
                        return Err(opened.unwrap_err());
                    continue;
                }
                if (attribute_limit_)
                    return Err(Error::Limit);
            }
            if (cursor_ == first)
                ++cursor_;
            while (cursor_ < size(input_) && ch() != '<')
                ++cursor_;
            text(first, cursor_);
        }
        if (body_ == no_node)
            start_body();
        if (stack_.len() > max_depth || result_.tree.nodes().len() > max_nodes)
            return Err(Error::Limit);
        return Ok(rstd::move(result_));
    }
};
} // namespace

auto parse(ref<str> input) -> Result<HtmlDocument, Error> {
    if (size(input) > max_input)
        return Err(Error::Limit);
    return Parser(input).run();
}
} // namespace veccss::html
