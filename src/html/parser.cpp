module veccss;
import rstd;
import :ascii;
import :html.parser;
import :html;
import :html.syntax;
import :html.element;
import :html.style;
import :html.tokenizer;
#if LITO_FEAT_HTML5
import :html.events;
#endif

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html::detail {
namespace {
auto doctype_mode(const Token &token) -> CompatibilityMode {
    if (token.force_quirks || token.value.as_str() != "html"_str ||
        ascii::equal(token.system_id.as_str(), "http://www.ibm.com/data/dtd/v11/ibmxhtml1-transitional.dtd"_str))
        return CompatibilityMode::Quirks;
    if (token.public_id.is_empty())
        return CompatibilityMode::NoQuirks;
    const auto normalized = ascii::lowercase(token.public_id.as_str());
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
            if (ascii::equal(key, value))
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
                                       (tag == "annotation-xml"_str && (ascii::equal(encoding, "text/html"_str) || ascii::equal(encoding, "application/xhtml+xml"_str))));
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
                return ascii::equal(attr.value.as_str(), "hidden"_str);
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

} // namespace

#if !LITO_FEAT_HTML5
struct ParserEvents {
    constexpr ParserEvents(HtmlDocument &, Option<Error> &, bool) {}
    constexpr auto recording() const -> bool { return false; }
    constexpr auto incremental() const -> bool { return false; }
    constexpr auto paused() const -> bool { return false; }
    constexpr void pause(NodeId) {}
    constexpr auto take_script() -> NodeId { return no_node; }
    constexpr void changed(NodeId, bool) {}
    constexpr void child_change(NodeId, bool, bool, bool) {}
    constexpr void character_change(NodeId, bool) {}
    constexpr void replace_children(NodeId, bool, slice<NodeId>) {}
    constexpr void remove_children(NodeId, bool) {}
    constexpr void merge(NodeId, usize) {}
    constexpr void remember_format(NodeId, const Node &) {}
    constexpr auto format_source(NodeId) const -> const Node * { return nullptr; }
    constexpr auto copy_format(NodeId) -> NodeId { return no_node; }
};
#endif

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
    NodeId root_ { result_.tree.root() };
    const HtmlDocument &registry_;
    Option<Error> failure_;
    [[no_unique_address]] ParserEvents events_;
    bool collect_styles_, declarative_shadow_roots_;
    bool titled_ {};
    Vec<NodeId> inert_;
    rstd::collections::HashSet<usize> metadata_nodes_;
    Vec<TemplateState> templates_;
    Vec<NodeId> stack_, formatting_;
    usize copied_bytes_ {};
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
        return fragment_ ? root_ : html_;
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
            if (ascii::equal(node.name.as_str(), tag)) {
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
            tree.set_compatibility_mode(root_, CompatibilityMode::Quirks);
        html_ = append_element(root_, "html"_str);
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

    void child_change(NodeId id, bool added = true, bool appended = true) {
        events_.child_change(id, in_inert_template(), added, appended);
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
            events_.replace_children(target, in_inert_template(), removed);
        };
        Option<ref<HtmlDocument::ContentReplaced>> callback;
        if (events_.recording())
            callback = Some(HtmlDocument::ContentReplaced::from_ref(replaced).as_ref());
        auto changed = result_.refresh_selected_content(root, max_nodes, {}, mode, callback, pending);
        if (!changed)
            failure_ = Some(changed.unwrap_err());
    }

    void selected_option_changed(NodeId option) {
        auto &tree = result_.tree;
        if (!events_.incremental() || !tree.has_selected_content() || in_inert_template())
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
                    return { owner, id, !fragment_ && owner == root_ };
                }
            }
            return { root_ };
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
                events_.character_change(prev, in_inert_template());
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
        if (auto original = events_.format_source(id))
            return *original;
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
        events_.remember_format(id, node);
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
        if (const auto copy = events_.copy_format(id); copy != no_node)
            return copy;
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
            const auto common = start == usize() ? root_ : stack_[start - usize(1)];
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
            events_.remove_children(block_id, in_inert_template());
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
                auto raw = value.trim_ascii();
                if (raw->starts_with("<![CDATA["_str) && raw->ends_with("]]>"_str))
                    value = cut(raw, usize(9), size(raw) - usize(3));
            }
            if (!value->is_empty())
                child_change(result_.tree.append_text(text_element_->node, value));
            const auto id = text_element_->node;
            text_element_ = None();
            if (collect_styles_ && !in_template() && (name(id) == "title"_str || name(id) == "style"_str))
                metadata_nodes_.insert(usize(id));
            if (closed && options_.scripting && events_.incremental() && !in_inert_template() && name(id) == "script"_str)
                events_.pause(id);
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
        if (!mode || (!ascii::equal(*mode, "open"_str) && !ascii::equal(*mode, "closed"_str)))
            return None();
        ShadowOptions options {
            .clonable = attribute("shadowrootclonable"_str).is_some(),
            .serializable = attribute("shadowrootserializable"_str).is_some(),
            .delegates_focus = attribute("shadowrootdelegatesfocus"_str).is_some(),
            .manual_slot_assignment = ascii::equal(attribute("shadowrootslotassignment"_str).unwrap_or(""_str), "manual"_str),
            .declarative = true,
            .available_to_internals = true,
        };
        if (!registry_.allows_shadow(name(host)))
            return None();
        auto root = result_.tree.attach_shadow(host, ascii::equal(*mode, "open"_str) ? ShadowMode::Open : ShadowMode::Closed, options);
        if (root)
            events_.changed(host, false);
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
            if (tag != "table"_str || result_.tree.compatibility_mode(root_) != CompatibilityMode::Quirks)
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
            events_.merge(id, first);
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
    TreeBuilder(TreeBuilder &&) = delete;
#if LITO_FEAT_HTML5
    TreeBuilder(HtmlDocument &output, NodeId inert)
        : result_(output), root_(inert == no_node ? output.tree.root() : inert), registry_(output),
          events_(output, failure_, true), collect_styles_(inert == no_node),
          declarative_shadow_roots_(false), options_ { .scripting = inert == no_node, .skip_bom = false }, fragment_(false) {
        if (inert == no_node) {
            result_.title.clear();
            result_.refresh_style_sheets();
        }
        result_.tree.set_compatibility_mode(root_, CompatibilityMode::NoQuirks);
    }
#endif

    TreeBuilder(HtmlDocument &output, Option<ref<str>> context, ParseOptions options, ref<str> encoding,
                bool collect_styles, bool incremental, const HtmlDocument *registry = nullptr)
        : result_(output), registry_(registry ? *registry : output), events_(output, failure_, incremental), collect_styles_(collect_styles),
          declarative_shadow_roots_(options.declarative_shadow_roots.unwrap_or(!context)), options_(options),
          fragment_(context && (options.context_namespace != Namespace::Html || !ascii::equal(*context, "html"_str))),
          context_(options.context_namespace == Namespace::Html ? ascii::lowercase(context.unwrap_or(""_str)) : String::make(context.unwrap_or(""_str))),
          context_encoding_(String::make(encoding)) {
        result_.scripting = options.scripting;
        if (collect_styles_) {
            auto defaults = default_sheet(options.scripting);
            if (!defaults)
                failure_ = Some(defaults.unwrap_err());
            else
                result_.sheets.push(rstd::move(defaults).unwrap());
        }
        result_.tree.set_compatibility_mode(root_, context ? options.context_mode : CompatibilityMode::Quirks);
        if (context)
            boundary_ = Boundary::Inside;
        if (!fragment_) {
            html_ = context ? root_ : result_.tree.append_element(root_, "html"_str);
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
            return place(id, { root_, html_ });
        case Boundary::BeforeHead:
            return place(id, { html_, head_ });
        case Boundary::Inside:
            return place(id, { parent() });
        case Boundary::AfterBody:
            return place(id, { html_ });
        case Boundary::AfterHtml:
            return place(id, { root_ });
        }
    }

    void doctype(const Token &token) {
        skip_newline_ = false;
        if (!initial_ || fragment_ || !context_.is_empty())
            return;
        initial_ = false;
        auto &tree = result_.tree;
        tree.set_compatibility_mode(root_, doctype_mode(token));
        auto node = tree.create_document_type(root_, token.value.as_str(), token.public_id.as_str(), token.system_id.as_str());
        place(node, { root_, html_ });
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
        else if (events_.incremental() && tag_name == "selectedcontent"_str && !in_inert_template()) {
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
                } else if (!ascii::space(c)) {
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
                if (const auto c = byte(value, i); ascii::space(c))
                    spaces.push_ascii(char(c));
            insert_text(spaces.as_str());
            return;
        }
        if (!fragment_ && !in_template() && body_ == no_node) {
            usize spaces {};
            while (spaces < size(value) && ascii::space(byte(value, spaces)))
                ++spaces;
            if (after_head_ || in_head())
                insert_text(cut(value, {}, spaces));
            if (spaces == size(value))
                return;
            start_body();
            initial_ = false;
            value = cut(value, spaces, size(value));
        }
        if ((frameset_ok_ || boundary_ != Boundary::Inside) && !value.trim_ascii()->is_empty()) {
            frameset_ok_ = false;
            boundary_ = Boundary::Inside;
        }
        if (current_name() == "colgroup"_str || template_columns()) {
            usize spaces {};
            while (spaces < size(value) && ascii::space(byte(value, spaces)))
                ++spaces;
            insert_text(cut(value, usize(), spaces));
            if (spaces == size(value) || stack_.is_empty() || template_columns())
                return;
            stack_.pop_back();
            value = cut(value, spaces, size(value));
        }
        const auto foster = table_container(current_name());
        if (foster && value.trim_ascii()->is_empty()) {
            insert_text(value);
            return;
        }
        reconstruct(foster);
        insert_text(value, foster);
    }

    auto events() -> ParserEvents & { return events_; }
    auto paused() const -> bool { return events_.paused(); }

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
                if (tree.nodes().len() + tree.template_contents_cost(id) > max_nodes)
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
            refresh_selection(root_, SelectionUpdate::Changed, pending);
            if (failure_)
                return Err(failure());
        }
        // Foster parenting may have changed the relative order of these sheets.
        if (!metadata_nodes_.is_empty()) {
            auto walk = tree.subtree(root_);
            while (auto id = walk.next()) {
                if (!metadata_nodes_.contains(usize(*id)))
                    continue;
                const auto tag = name(*id);
                if (tag == "title"_str) {
                    if (!titled_)
                        result_.title = String::make(element_text(tree.node(*id)).trim_ascii());
                    titled_ = true;
                } else if (auto parsed = stylesheet(*id, tag == "link"_str); !parsed)
                    return Err(parsed.unwrap_err());
            }
            metadata_nodes_.clear();
        }
        return Ok(events_.take_script());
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

auto parse_html(ref<str> input, Option<ref<str>> context, ParseOptions options, bool collect_styles,
                ref<str> encoding, const HtmlDocument *registry) -> Result<HtmlDocument, Error> {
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
} // namespace veccss::html::detail

#if LITO_FEAT_HTML5
namespace veccss::html {
using namespace detail;

static auto meta_charset(ref<str> content) -> Option<ref<str>> {
    auto remaining = content;
    while (auto fields = remaining->split_once("charset"_str)) {
        remaining = fields->get<1>().trim_ascii();
        if (!remaining->starts_with("="_str))
            continue;
        auto value = cut(remaining, usize(1), size(remaining)).trim_ascii();
        const auto quote = byte(value, {});
        if (quote == '"' || quote == 39) {
            for (usize i(1); i < size(value); ++i)
                if (byte(value, i) == quote)
                    return Some(cut(value, usize(1), i));
            return None();
        }
        usize end {};
        while (end != size(value) && !ascii::space(byte(value, end)) && byte(value, end) != ';')
            ++end;
        return Some(cut(value, usize(), end));
    }
    return None();
}

static auto declared_encoding(const Token &token, ref<EncodingDeclaration> accept) -> bool {
    bool pragma = false;
    Option<ref<str>> label, content;
    for (const auto &attr : token.attributes) {
        const auto name = attr.name.as_str(), value = attr.value.as_str();
        if (name == "charset"_str)
            label = Some(attr.value.as_str());
        else if (name == "content"_str)
            content = Some(attr.value.as_str());
        else if (name == "http-equiv"_str)
            pragma = ascii::equal(value, "content-type"_str);
    }
    if (label) {
        return (*accept)(*label);
    } else if (pragma && content) {
        auto lower = ascii::lowercase(*content);
        if (auto name = meta_charset(lower.as_str()); name && (*accept)(*name))
            return true;
    }
    return false;
}

void prescan_encoding(slice<u8> bytes, ref<EncodingDeclaration> accept) {
    constexpr usize minimum { 1024 };
    Tokenizer::Context context;
    usize offset {}, window = minimum;
    bool head = true;
    while (offset < bytes.len() && (head || offset < minimum)) {
        const auto count = rstd::cmp::min(window, bytes.len() - offset);
        auto input = String::with_capacity(count);
        // Keep byte offsets exact while tokenizing the ASCII-compatible markup.
        for (auto c : bytes[Range<usize> { offset, offset + count }])
            input.push(char32_t(c < u8(128) ? c.to_primitive() : 0x7f));
        Tokenizer tokenizer(input.as_str(), rstd::move(context), offset + count == bytes.len());
        while (head || offset + tokenizer.position() < minimum) {
            auto token = tokenizer.next(ForeignMode::Html);
            if (!token || token->kind == TokenKind::Eof)
                return;
            if (token->kind == TokenKind::Boundary)
                break;
            const bool start = token->kind == TokenKind::StartTag;
            if (!start && token->kind != TokenKind::EndTag)
                continue;
            const auto tag = token->value.as_str();
            if (start) {
                if (tag == "meta"_str && declared_encoding(*token, accept))
                    return;
                if (auto mode = text_mode(tag, true); mode != TextMode::Data)
                    tokenizer.enter_text(mode, tag);
            }
            if (tag != "script"_str && tag != "noscript"_str && tag != "style"_str &&
                tag != "link"_str && tag != "meta"_str && tag != "object"_str &&
                tag != "title"_str && tag != "base"_str &&
                (!start || (tag != "html"_str && tag != "head"_str)))
                head = false;
        }
        offset += tokenizer.position();
        window = rstd::cmp::max(minimum, (count - tokenizer.position()) * usize(2));
        context = tokenizer.release();
    }
}

struct DocumentParser::State {
    TreeBuilder builder;
    String input, pending;
    Tokenizer::Context context;
    usize offset, total, consumed {}, copied {}, scripts {};
    NodeId blocked { no_node };
    bool paused {}, done {}, stream_open {};
    ScriptPosition cursor, opening;
    NodeId last_script { no_node };
    bool carriage_return {};

    State(HtmlDocument &document, NodeId inert)
        : builder(document, inert), offset {}, total {}, paused(true), stream_open(true) {}

    State(HtmlDocument &document, String source, ParseOptions options)
        : builder(document, None(), options, ""_str, true, true), input(rstd::move(source)),
          offset(Tokenizer(input.as_str(), options.skip_bom).position()), total(input.len()) {}

    void advance_position(ref<str> text) {
        for (auto ch : text.chars()) {
            const auto cp = ch.to_primitive();
            if (cp == '\r' || cp == '\n') {
                if (cp != '\n' || !carriage_return)
                    ++cursor.line;
                cursor.column = 1;
            } else {
                cursor.column += cp > 0xffff ? 2 : 1;
            }
            carriage_return = cp == '\r';
        }
    }

    auto next(ref<str> source, bool final) -> Result<NodeId, Error> {
        Tokenizer tokenizer(source, rstd::move(context), final);
        auto result = pump(builder, tokenizer);
        context = tokenizer.release();
        consumed = tokenizer.position();
        if (result) {
            usize start {};
            if (auto position = tokenizer.script_start()) {
                advance_position(cut(source, {}, *position));
                opening = cursor;
                start = *position;
            }
            advance_position(cut(source, start, consumed));
            last_script = *result;
        }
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
    : state_(Box<State>::make(document, no_node)) {}
DocumentParser::DocumentParser(HtmlDocument &document, InertDocument target)
    : state_(Box<State>::make(document, target.root)) {}
DocumentParser::~DocumentParser() = default;

auto DocumentParser::stream_open() const -> bool { return state_->stream_open; }
void DocumentParser::close_stream() { state_->stream_open = false; }
auto DocumentParser::blocked() const -> bool { return state_->blocked != no_node; }

void DocumentParser::observe(NodeId target, ParserObservation direct, ParserObservation subtree) {
    state_->builder.events().observe(target, direct, subtree);
}
auto DocumentParser::take_changes() -> Vec<ParserChange> { return state_->builder.events().take_changes(); }
auto DocumentParser::take_mutations() -> Vec<ParserMutation> { return state_->builder.events().take_mutations(); }
auto DocumentParser::take_merged_attributes() -> Vec<MergedAttributes> {
    return state_->builder.events().take_merged_attributes();
}

auto DocumentParser::script_position(NodeId script) const -> Option<ScriptPosition> {
    if (script == no_node || script != state_->last_script)
        return None();
    return Some(ScriptPosition(state_->opening));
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
} // namespace veccss::html
#endif
