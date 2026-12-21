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

struct ViewportStyle {
    NodeId background { no_node };
    NodeId overflow { no_node };
};

struct HtmlDocument {
    // Optional last chance to release unreachable detached trees before a bulk insertion.
    using Reclaim = dyn<rstd::Fn<void()>>;
    using ContentReplaced = dyn<rstd::Fn<void(NodeId, slice<NodeId>)>>;
    Document tree { NameCase::AsciiInsensitive };
    Vec<StyleSheet> sheets;
    String title;
    Vec<LinkedStyle> linked_styles;
    bool scripting {};

    enum class TableCollection { Bodies,
                                 Rows,
                                 Cells };
    auto table_items(NodeId root, TableCollection collection) const -> Vec<NodeId>;
    auto tab_index(NodeId id) const -> Option<int>;
    auto viewport_style(slice<ComputedStyle> styles) const -> ViewportStyle;
    auto canvas_background(slice<ComputedStyle> styles) const -> NodeId { return viewport_style(styles).background; }
    auto create_element(ref<str> name, NodeId document = 0, Namespace ns = Namespace::Html, bool preserve_case = false) -> NodeId;
    auto create_element_ns(QualifiedName name, NodeId document = 0) -> NodeId;
    auto parse_document(ref<str> markup, usize limit, Option<ref<Reclaim>> reclaim = {},
                        bool declarative_shadow_roots = false) -> Result<NodeId, Error>;
    auto create_html_document(Option<ref<str>> title, usize limit, Option<ref<Reclaim>> reclaim = {}) -> Result<NodeId, Error>;
    void disable_shadow(String name) { shadow_disabled_.insert(rstd::move(name)); }
    auto allows_shadow(ref<str> name) const -> bool;
    auto attach_shadow(NodeId host, ShadowMode mode, ShadowOptions options = {}) -> Option<NodeId>;
    auto inline_sheet(NodeId id) -> Result<StyleSheet, Error> { return inline_sheet(id, {}, nullptr); }
    void insert_loaded_sheet(usize index, StyleSheet sheet, NodeHandle owner, bool imported);
    void replace_linked_sheet(NodeHandle owner, StyleSheet sheet);
    auto invalidate_style_block(NodeId id) -> bool;
    void refresh_style_sheets();
    void refresh_shadow_styles() { refresh_style_sheets(); }
    void set_attribute(NodeId id, ref<str> name, ref<str> value, Namespace ns = Namespace::None);
    auto remove_attribute(NodeId id, ref<str> name) -> bool;
    void set_attribute_ns(NodeId id, ref<str> uri, ref<str> name, ref<str> value);
    auto remove_attribute_ns(NodeId id, ref<str> uri, ref<str> local_name) -> bool;
    auto clone_node(NodeId id, bool deep, usize limit, Option<ref<Reclaim>> reclaim = {},
                    NodeId document = no_node) -> Result<NodeId, Error>;
    enum class SelectionUpdate { Changed,
                                 Force,
                                 FinishMultiple };
    auto refresh_selected_content(NodeId root, usize limit, Option<ref<Reclaim>> reclaim, SelectionUpdate mode,
                                  Option<ref<ContentReplaced>> replaced, NodeId pending_option) -> Result<empty, Error>;
    auto refresh_selected_content(NodeId root, usize limit, Option<ref<Reclaim>> reclaim = {}, bool force = false,
                                  Option<ref<ContentReplaced>> replaced = {}, NodeId pending_option = no_node) -> Result<empty, Error> {
        return refresh_selected_content(root, limit, reclaim, force ? SelectionUpdate::Force : SelectionUpdate::Changed, replaced, pending_option);
    }
    auto set_inner_html(NodeId id, ref<str> markup, usize limit, Option<ref<Reclaim>> reclaim = {},
                        NodeId context_id = no_node, bool declarative_shadow_roots = false) -> Result<empty, Error>;
    auto inner_html(NodeId id, bool serializable_roots = false, slice<NodeId> shadow_roots = {}) const -> String;
    auto outer_html(NodeId id) const -> String;
    auto svg_revision(NodeId id, const StyleCache &styles) const -> rstd::uint64_t;
    auto svg_markup(NodeId id, slice<ComputedStyle> styles) const -> String;

  private:
    auto inline_sheet(NodeId id, NodeHandle scope, StyleSheet *previous) -> Result<StyleSheet, Error>;
    struct Selection {
        NodeHandle target, owner, option;
        auto operator==(const Selection &) const -> bool = default;
    };
    rstd::collections::HashMap<NodeId, Selection> selected_contents_;
    struct StyleSource {
        StyleSheet sheet;
        bool used {};
    };
    rstd::collections::HashSet<String> shadow_disabled_;
    rstd::collections::HashMap<String, StyleSource> style_sources_;
    rstd::collections::HashSet<NodeId> changed_styles_;
    rstd::uint64_t next_sheet_ {};
};

struct ParseOptions {
    bool raw_text_cdata {};
    bool scripting {};
    Namespace context_namespace { Namespace::Html };
    CompatibilityMode context_mode { CompatibilityMode::NoQuirks };
    Option<bool> declarative_shadow_roots;
    bool skip_bom { true };
};
struct ParserObservation {
    bool child_list {}, character_data {}, old_text {};
};
struct ParserMutation {
    NodeId target, previous { no_node }, next { no_node };
    Vec<NodeId> observed, added, removed;
    bool character_data {};
    Option<String> previous_text;
};
struct ParserChange {
    NodeId target;
    bool children {};
};
struct MergedAttributes {
    NodeHandle target;
    usize first;
};

// The document must outlive the parser. A pause exposes a closed script.
// An inserted script may write again. Returning false queues it for the next advance.
class DocumentParser {
    struct State;
    Box<State> state_;

  public:
    DocumentParser(HtmlDocument &document, String input, ParseOptions options = {});
    // A script-created stream starts writable on a document whose children have been removed.
    explicit DocumentParser(HtmlDocument &document);
    ~DocumentParser();
    auto stream_open() const -> bool;
    void close_stream();
    auto blocked() const -> bool;
    auto advance() -> Result<NodeId, Error>;
    void observe(NodeId target, ParserObservation direct, ParserObservation subtree);
    auto take_mutations() -> Vec<ParserMutation>;
    // Tree changes since the previous publication, independent of MutationObserver registrations.
    auto take_changes() -> Vec<ParserChange>;
    // Consume before modifying the nodes published by advance or write.
    auto take_merged_attributes() -> Vec<MergedAttributes>;
    // Without an executor, defer the inserted input until advance().
    auto write(ref<str> markup) -> bool;
    using InsertedScript = dyn<rstd::Fn<bool(NodeId)>>;
    auto write(ref<str> markup, ref<InsertedScript> execute) -> Result<empty, Error>;
};

auto parse(ref<str> input, ParseOptions options = {}) -> Result<HtmlDocument, Error>;
// The context controls parsing. The result's root owns the fragment children.
auto parse_fragment(ref<str> input, ref<str> context_tag = "body"_str, ParseOptions options = {}) -> Result<HtmlDocument, Error>;
} // namespace veccss::html
