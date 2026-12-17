module veccss;
import :html.document;
import :html.tokenizer;
using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html {
namespace {
using detail::TextMode;
using detail::Token;
using detail::Tokenizer;
using detail::TokenKind;

constexpr usize max_input { 16 * 1024 * 1024 }, max_nodes { 262144 }, max_depth { 256 };
constexpr auto default_css = R"css(
html, body, div, p, blockquote, address, center, form, fieldset, pre, noscript,
article, aside, footer, header, main, nav, section, figure, figcaption, search,
noframes, frameset, dl, dt, dd, ol, ul, dir, menu, hr, h1, h2, h3, h4, h5, h6 { display:block; }
head, title, style, script, meta, base, link, frame, param, col, colgroup { display:none; }
input, select, button { display:block; background:white; color:black; border:1px solid #999; padding:2px; }
input[type=hidden] { display:none; }
select, button { box-sizing:border-box; }
button { background:#eee; padding:2px 6px; text-align:center; }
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

auto text_mode(ref<str> name) -> TextMode {
    if (name == "title"_str || name == "textarea"_str)
        return TextMode::Rcdata;
    if (name == "style"_str || name == "script"_str)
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

auto role_for(ref<str> name) -> ContentRole {
    if (name == "input"_str)
        return ContentRole::TextInput;
    if (name == "select"_str)
        return ContentRole::Select;
    if (name == "img"_str)
        return ContentRole::Image;
    if (name == "br"_str)
        return ContentRole::LineBreak;
    return ContentRole::Normal;
}

auto is_void(ref<str> tag) -> bool {
    return among(tag, { "area"_str, "base"_str, "basefont"_str, "br"_str, "col"_str, "embed"_str, "frame"_str,
                        "hr"_str, "img"_str, "input"_str, "isindex"_str, "link"_str, "meta"_str, "param"_str,
                        "source"_str, "track"_str, "wbr"_str });
}

void update_element(Document &tree, NodeId id) {
    const auto tag = tree.node(id).name.as_str();
    auto attr = [&](ref<str> key) {
        return tree.node(id).attribute(key).unwrap_or(""_str);
    };
    if (tag == "a"_str) {
        tree.set_link(id, attr("href"_str));
    } else if (tag == "img"_str) {
        tree.set_resource(id, attr("src"_str));
    } else if (tag == "ol"_str) {
        tree.set_list_start(id, integer(attr("start"_str)).unwrap_or(1));
    } else if (tag == "li"_str) {
        tree.set_list_value(id, integer(attr("value"_str)));
    } else if (among(tag, { "td"_str, "th"_str })) {
        const auto columns = integer(attr("colspan"_str)).unwrap_or(1);
        const auto rows = integer(attr("rowspan"_str)).unwrap_or(1);
        tree.set_table_span(id, columns >= 0 ? Index(columns) : 1, rows >= 0 ? Index(rows) : 1);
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
    } else if (among(align.as_str(), { "left"_str, "right"_str, "center"_str, "justify"_str })) {
        hint(css, "text-align"_str, align.as_str());
    }

    hint(css, "background-color"_str, attr("bgcolor"_str));
    if (tag == "body"_str)
        hint(css, "color"_str, attr("text"_str));
    if (among(tag, { "img"_str, "table"_str, "td"_str, "th"_str, "hr"_str, "col"_str, "colgroup"_str })) {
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
    if (among(tag, { "td"_str, "th"_str, "tr"_str })) {
        const auto valign = lower_name(trim(attr("valign"_str)));
        if (among(valign.as_str(), { "top"_str, "middle"_str, "bottom"_str, "baseline"_str }))
            hint(css, "vertical-align"_str, valign.as_str());
    }
    if (tag == "table"_str || tag == "img"_str) {
        if (auto border = tree.node(id).attribute("border"_str)) {
            const auto length = same_ascii(*border, "border"_str) ? "1"_str : *border;
            hint_length(css, "border-width"_str, length, false);
            css.push_str("border-style:solid;"_str);
        }
    }
    if (tag == "td"_str || tag == "th"_str) {
        for (auto parent = tree.node(id).parent; parent != no_node; parent = tree.node(parent).parent) {
            const auto &ancestor = tree.node(parent);
            if (ancestor.name.as_str() == "table"_str) {
                hint_length(css, "padding"_str, ancestor.attribute("cellpadding"_str).unwrap_or(""_str), false);
                break;
            }
        }
    }
    tree.set_hint(id, css.as_str());
}

class TreeBuilder {
    struct TextElement {
        NodeId node;
        String text;
    };

    HtmlDocument result_;
    Vec<NodeId> stack_;
    ParseOptions options_;
    bool fragment_;
    String context_;
    Option<TextElement> text_element_;
    NodeId html_ { no_node }, head_ { no_node }, body_ { no_node };

    auto parent() const -> NodeId {
        return stack_.is_empty() ? result_.tree.root() : stack_[stack_.len() - usize(1)];
    }
    auto current_name() const -> ref<str> { return stack_.is_empty() ? context_.as_str() : name(parent()); }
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

    void attributes(NodeId id, const Token &tag) {
        for (const auto &entry : tag.attributes) {
            const auto key = entry.name.as_str();
            if (!result_.tree.node(id).attribute(key))
                result_.tree.set_attribute(id, key, entry.value.as_str());
        }
    }

    auto close_open(initializer_list<ref<str>> targets, initializer_list<ref<str>> boundaries = {}) -> bool {
        for (auto i = stack_.len(); i > usize(fragment_ ? 0 : 1); --i) {
            auto open = name(stack_[i - usize(1)]);
            if (among(open, targets)) {
                stack_.truncate(i - usize(1));
                return true;
            }
            if (among(open, boundaries))
                return false;
        }
        return false;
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

    auto stylesheet(NodeId id, bool linked) -> Result<empty, Error> {
        const auto type = trim(attr(id, "type"_str));
        if (!type->is_empty() && !same_ascii(type, "text/css"_str))
            return Ok(empty {});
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
        if (screen && linked) {
            auto rel = attr(id, "rel"_str);
            bool style {};
            for (usize i {}; i < size(rel);) {
                if (white(byte(rel, i))) {
                    ++i;
                    continue;
                }
                auto start = i;
                while (i < size(rel) && !white(byte(rel, i)))
                    ++i;
                auto token = cut(rel, start, i);
                if (same_ascii(token, "alternate"_str))
                    return Ok(empty {});
                style |= same_ascii(token, "stylesheet"_str);
            }
            if (style && !attr(id, "href"_str)->is_empty() && !result_.tree.attribute(id, "disabled"_str))
                result_.linked_styles.push({ id, result_.sheets.len() });
        } else if (screen) {
            auto sheet = StyleSheet::parse(element_text(result_.tree.node(id)));
            if (sheet.is_ok())
                result_.sheets.push(rstd::move(sheet).unwrap());
            else if (sheet.unwrap_err() == Error::Limit)
                return Err(Error::Limit);
        }
        return Ok(empty {});
    }

    void finish_text_element() {
        if (text_element_) {
            auto value = text_element_->text.as_str();
            if (options_.raw_text_cdata) {
                auto raw = trim(value);
                if (raw->starts_with("<![CDATA["_str) && raw->ends_with("]]>"_str))
                    value = cut(raw, usize(9), size(raw) - usize(3));
            }
            result_.tree.append_text(text_element_->node, value);
            text_element_ = None();
        }
    }

    auto element_text(const Node &element) const -> ref<str> {
        return element.children.is_empty() ? ""_str : result_.tree.node(element.children[usize()]).text.as_str();
    }

    auto prepare_table_child(ref<str> tag) -> bool {
        const bool cell = tag == "td"_str || tag == "th"_str;
        const bool row = tag == "tr"_str;
        const auto current = current_name();
        if (tag == "table"_str && among(current, { "table"_str, "tbody"_str, "thead"_str, "tfoot"_str, "tr"_str }))
            return close_open({ "table"_str });
        if (cell || row) {
            if (current == "table"_str)
                stack_.push(result_.tree.append_element(parent(), "tbody"_str));
            const auto group = among(current_name(), { "tbody"_str, "thead"_str, "tfoot"_str });
            if (cell && group)
                stack_.push(result_.tree.append_element(parent(), "tr"_str));
            return row ? group : current_name() == "tr"_str;
        }
        if (tag == "col"_str) {
            if (current == "table"_str)
                stack_.push(result_.tree.append_element(parent(), "colgroup"_str));
            return current_name() == "colgroup"_str;
        }
        if (among(tag, { "caption"_str, "colgroup"_str, "thead"_str, "tbody"_str, "tfoot"_str }))
            return current == "table"_str;
        return true;
    }

    auto open_document_element(ref<str> tag_name) -> Option<NodeId> {
        if (tag_name == "html"_str)
            return Some(NodeId(html_));
        if (tag_name == "head"_str) {
            if (body_ == no_node && stack_.is_empty())
                stack_.push(NodeId(head_));
            return Some(NodeId(head_));
        }
        if ((tag_name == "body"_str || tag_name == "frameset"_str) && body_ == no_node) {
            start_body(tag_name);
            return Some(NodeId(body_));
        }
        if (tag_name == "body"_str && (name(body_) != "frameset"_str || current_name() != "noframes"_str))
            return Some(NodeId(body_));
        return None();
    }

  public:
    TreeBuilder(Option<ref<str>> context, ParseOptions options) : options_(options), fragment_(context.is_some()), context_(lower_name(context.unwrap_or(""_str))) {
        if (!fragment_) {
            html_ = result_.tree.append_element(result_.tree.root(), "html"_str);
            head_ = result_.tree.append_element(html_, "head"_str);
        }
    }

    auto initial_text_mode() const -> TextMode { return text_mode(context_.as_str()); }
    auto within_limits() const -> bool {
        return stack_.len() + usize(text_element_.is_some()) <= max_depth && result_.tree.nodes().len() <= max_nodes;
    }

    auto open(const Token &tag) -> TextMode {
        const auto tag_name = tag.value.as_str();
        if (fragment_) {
            if (among(tag_name, { "html"_str, "head"_str, "body"_str, "frameset"_str }))
                return TextMode::Data;
        } else if (auto id = open_document_element(tag_name)) {
            attributes(*id, tag);
            update_element(result_.tree, *id);
            return TextMode::Data;
        }

        const bool head_object = in_head() && (parent() != head_ || tag_name == "object"_str);
        const bool head_content = !fragment_ && body_ == no_node &&
                                  (head_object || among(tag_name, { "title"_str, "style"_str, "script"_str, "base"_str, "meta"_str, "link"_str, "isindex"_str }));
        if (!head_content) {
            if (!fragment_)
                start_body();
            implied_end(tag_name);
            if (!prepare_table_child(tag_name))
                return TextMode::Data;
        }

        const auto id = result_.tree.append_element(head_content && !in_head() ? head_ : parent(), tag_name, role_for(tag_name));
        attributes(id, tag);
        update_element(result_.tree, id);

        const auto mode = text_mode(tag_name);
        if (mode != TextMode::Data) {
            text_element_ = Some(TextElement { id });
        } else if (!is_void(tag_name)) {
            stack_.push(NodeId(id));
        }
        return mode;
    }

    void close(ref<str> tag_name) {
        if (text_element_)
            finish_text_element();
        else if (tag_name == "head"_str && in_head())
            stack_.clear();
        else
            close_open({ tag_name });
    }

    void text(ref<str> value) {
        if (text_element_) {
            text_element_->text.push_str(value);
            return;
        }
        if (!fragment_) {
            const bool in_head_object = in_head() && parent() != head_;
            if (body_ == no_node && !in_head_object && trim(value)->is_empty())
                return;
            if (!in_head_object)
                start_body();
        }
        result_.tree.append_text(parent(), value);
    }

    auto finish() -> Result<HtmlDocument, Error> {
        finish_text_element();
        if (!fragment_ && body_ == no_node)
            start_body();
        if (!within_limits())
            return Err(Error::Limit);

        auto defaults = StyleSheet::parse(default_css, StyleOrigin::UserAgent);
        if (defaults.is_err())
            return Err(defaults.unwrap_err());
        result_.sheets.push(rstd::move(defaults).unwrap());

        bool titled {};
        auto nodes = result_.tree.nodes();
        for (usize i {}; i < nodes.len(); ++i) {
            const auto &node = nodes[i];
            const auto tag_name = node.name.as_str();
            if (tag_name == "title"_str && !titled) {
                result_.title = String::make(trim(element_text(node)));
                titled = true;
            } else if (tag_name == "style"_str || tag_name == "link"_str) {
                auto parsed = stylesheet(static_cast<NodeId>(i.to_primitive()), tag_name == "link"_str);
                if (parsed.is_err())
                    return Err(parsed.unwrap_err());
            }
        }
        return Ok(rstd::move(result_));
    }
};

auto parse_html(ref<str> input, Option<ref<str>> context, ParseOptions options = {}) -> Result<HtmlDocument, Error> {
    if (size(input) > max_input)
        return Err(Error::Limit);
    TreeBuilder builder(context, options);
    Tokenizer tokenizer(input);
    tokenizer.enter_text(builder.initial_text_mode());

    while (builder.within_limits()) {
        auto next = tokenizer.next();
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
            break;
        case TokenKind::Text:
            builder.text(value);
            break;
        case TokenKind::Eof:
            return builder.finish();
        }
    }
    return Err(Error::Limit);
}
} // namespace

auto HtmlDocument::canvas_background(slice<ComputedStyle> styles) const -> NodeId {
    if (styles.len() != tree.nodes().len())
        return no_node;
    const auto has_background = [&](NodeId id) {
        const auto &style = styles[usize(id)];
        return style.background.alpha || !style.background_image.is_empty();
    };
    for (auto id : tree.node(tree.root()).children) {
        const auto &root = tree.node(id);
        if (root.name.as_str() != "html"_str)
            continue;
        if (styles[usize(id)].display == Display::None)
            return no_node;
        if (has_background(id))
            return id;
        for (auto child : root.children)
            if (tree.node(child).name.as_str() == "body"_str)
                return styles[usize(child)].display != Display::None && has_background(child) ? child : no_node;
        break;
    }
    return no_node;
}

auto HtmlDocument::create_element(ref<str> name) -> NodeId {
    const auto normalized = lower_name(name);
    return tree.create_element(normalized.as_str(), role_for(normalized.as_str()));
}

void HtmlDocument::set_attribute(NodeId id, ref<str> name, ref<str> value) {
    const auto normalized = lower_name(name);
    tree.set_attribute(id, normalized.as_str(), value);
    update_element(tree, id);
}

auto HtmlDocument::remove_attribute(NodeId id, ref<str> name) -> bool {
    if (!tree.remove_attribute(id, name))
        return false;
    update_element(tree, id);
    return true;
}

namespace {
auto copy_subtree(Document &target, const Document &source, NodeId root, bool deep) -> NodeId {
    auto copy = [&](NodeId id) {
        const auto &node = source.node(id);
        if (node.kind == NodeKind::DocumentFragment)
            return target.create_fragment();
        if (node.kind == NodeKind::Text)
            return target.create_text(node.text.as_str());
        const auto result = target.create_element(node.name.as_str(), node.role);
        // Appending to the same document can move the node storage.
        for (const auto &attr : source.node(id).attributes)
            target.set_attribute(result, attr.name.as_str(), attr.value.as_str());
        if (const auto &value = source.node(id).control_value)
            target.set_control_value(result, value->as_str());
        update_element(target, result);
        return result;
    };
    const auto result = copy(root);
    if (deep) {
        struct Frame {
            NodeId src, dst;
            usize index {};
        };
        Vec<Frame> path;
        path.push({ root, result });
        while (!path.is_empty()) {
            auto &frame = path[path.len() - usize(1)];
            if (frame.index == source.node(frame.src).children.len()) {
                path.pop_back();
                continue;
            }
            const auto child = source.node(frame.src).children[frame.index++];
            const auto next = copy(child);
            target.append_child(frame.dst, next);
            path.push({ child, next });
        }
    }
    return result;
}

void escape_markup(String &out, ref<str> text, bool attribute) {
    usize start {};
    for (usize i {}; i < size(text); ++i) {
        const auto c = byte(text, i);
        if (c != '&' && !(attribute ? c == '"' : c == '<' || c == '>'))
            continue;
        out.push_str(cut(text, start, i));
        out.push_str(c == '&' ? "&amp;"_str : c == '"' ? "&quot;"_str : c == '<' ? "&lt;"_str : "&gt;"_str);
        start = i + usize(1);
    }
    out.push_str(cut(text, start, size(text)));
}
} // namespace

auto HtmlDocument::clone_node(NodeId id, bool deep, usize limit) -> Result<NodeId, Error> {
    if (usize(id) >= tree.nodes().len() || id == tree.root())
        return Err(Error::InvalidInput);
    auto walk = tree.subtree(id);
    auto count = tree.nodes().len();
    while (walk.next()) {
        if (++count > limit)
            return Err(Error::Limit);
        if (!deep)
            break;
    }
    return Ok(copy_subtree(tree, tree, id, deep));
}

auto HtmlDocument::set_inner_html(NodeId id, ref<str> markup, usize limit) -> Result<empty, Error> {
    if (usize(id) >= tree.nodes().len() || tree.node(id).kind != NodeKind::Element)
        return Err(Error::InvalidInput);
    auto parsed = parse_fragment(markup, tree.node(id).name.as_str());
    if (!parsed)
        return Err(parsed.unwrap_err());
    const auto &fragment = parsed->tree;
    if (tree.nodes().len() + fragment.nodes().len() - usize(1) > limit)
        return Err(Error::Limit);
    tree.set_text_content(id, ""_str);
    for (auto child : fragment.node(fragment.root()).children)
        tree.append_child(id, copy_subtree(tree, fragment, child, true));
    return Ok(empty {});
}

auto HtmlDocument::inner_html(NodeId id) const -> String {
    String out;
    struct Frame {
        NodeId id;
        usize index {};
    };
    Vec<Frame> path;
    path.push({ id });
    while (!path.is_empty()) {
        auto &frame = path[path.len() - usize(1)];
        const auto &node = tree.node(frame.id);
        if (frame.index == node.children.len()) {
            if (frame.id != id) {
                out.push_str("</"_str);
                out.push_str(node.name.as_str());
                out.push_ascii('>');
            }
            path.pop_back();
            continue;
        }
        const auto child = node.children[frame.index++];
        const auto &item = tree.node(child);
        if (item.kind == NodeKind::Text) {
            if (text_mode(node.name.as_str()) == TextMode::RawText)
                out.push_str(item.text.as_str());
            else
                escape_markup(out, item.text.as_str(), false);
            continue;
        }
        out.push_ascii('<');
        out.push_str(item.name.as_str());
        for (const auto &attr : item.attributes) {
            out.push_ascii(' ');
            out.push_str(attr.name.as_str());
            out.push_str("=\""_str);
            escape_markup(out, attr.value.as_str(), true);
            out.push_ascii('"');
        }
        out.push_ascii('>');
        if (!is_void(item.name.as_str()))
            path.push({ child });
    }
    return out;
}

auto parse(ref<str> input, ParseOptions options) -> Result<HtmlDocument, Error> {
    return parse_html(input, None(), options);
}

auto parse_fragment(ref<str> input, ref<str> context_tag) -> Result<HtmlDocument, Error> {
    return parse_html(input, Some(context_tag));
}
} // namespace veccss::html
