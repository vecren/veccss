export module veccss:html.document;
import :model;
import :css;
using namespace rstd::prelude;
using namespace rstd::literals;

export namespace veccss::html {
auto is_custom_element_name(ref<str> name) -> bool;

struct LinkedStyle {
    NodeId node;
    usize before_sheet;
};

struct HtmlDocument {
    // Optional last chance to release unreachable detached trees before a bulk insertion.
    using Reclaim = dyn<rstd::Fn<void()>>;
    Document tree { NameCase::AsciiInsensitive };
    Vec<StyleSheet> sheets;
    String title;
    Vec<LinkedStyle> linked_styles;
    bool scripting {};

    auto canvas_background(slice<ComputedStyle> styles) const -> NodeId;
    auto create_element(ref<str> name, NodeId document = 0, Namespace ns = Namespace::Html, bool preserve_case = false) -> NodeId;
    auto parse_document(ref<str> markup, usize limit, Option<ref<Reclaim>> reclaim = {}) -> Result<NodeId, Error>;
    auto create_html_document(Option<ref<str>> title, usize limit, Option<ref<Reclaim>> reclaim = {}) -> Result<NodeId, Error>;
    auto attach_shadow(NodeId host, ShadowMode mode) -> Option<NodeId>;
    void refresh_shadow_styles();
    void set_attribute(NodeId id, ref<str> name, ref<str> value, Namespace ns = Namespace::None);
    auto remove_attribute(NodeId id, ref<str> name) -> bool;
    void set_attribute_ns(NodeId id, ref<str> uri, ref<str> name, ref<str> value);
    auto remove_attribute_ns(NodeId id, ref<str> uri, ref<str> local_name) -> bool;
    auto clone_node(NodeId id, bool deep, usize limit, Option<ref<Reclaim>> reclaim = {}) -> Result<NodeId, Error>;
    auto set_inner_html(NodeId id, ref<str> markup, usize limit, Option<ref<Reclaim>> reclaim = {}, NodeId context_id = no_node) -> Result<empty, Error>;
    auto inner_html(NodeId id) const -> String;
    auto outer_html(NodeId id) const -> String;

  private:
    struct ShadowSheet {
        StyleSheet sheet;
        bool used {};
    };
    Vec<NodeHandle> shadow_roots_;
    rstd::collections::HashMap<String, ShadowSheet> shadow_sources_;
};

struct ParseOptions {
    bool raw_text_cdata {};
    bool scripting {};
    Namespace context_namespace { Namespace::Html };
    CompatibilityMode context_mode { CompatibilityMode::NoQuirks };
};
auto parse(ref<str> input, ParseOptions options = {}) -> Result<HtmlDocument, Error>;
// The context controls parsing. The result's root owns the fragment children.
auto parse_fragment(ref<str> input, ref<str> context_tag = "body"_str, ParseOptions options = {}) -> Result<HtmlDocument, Error>;
} // namespace veccss::html
