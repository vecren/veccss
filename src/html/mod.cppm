export module veccss:html;
import rstd;
import :model;
import :css;
using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html::detail {
class TreeBuilder;
}

export namespace veccss::html {
#if LITO_FEAT_HTML5
using ImageTypeSupport = bool (*)(ref<str>);
auto is_custom_element_name(ref<str> name) -> bool;
using EncodingDeclaration = dyn<rstd::Fn<bool(ref<str>)>>;
void prescan_encoding(slice<u8> bytes, ref<EncodingDeclaration> accept);

struct ViewportStyle {
    NodeId background { no_node };
    NodeId overflow { no_node };
};
#endif

struct LinkedStyle {
    NodeId node;
    usize before_sheet;
};

struct HtmlDocument {
    static constexpr usize node_limit { 262144 };
    Document tree { NameCase::AsciiInsensitive };
    Vec<StyleSheet> sheets;
    String title;
    Vec<LinkedStyle> linked_styles;
    bool scripting {};

#if !LITO_FEAT_HTML5
  private:
    friend class detail::TreeBuilder;
#endif
    // Optional last chance to release unreachable detached trees before a bulk insertion.
    using Reclaim = dyn<rstd::Fn<void()>>;
    using ContentReplaced = dyn<rstd::Fn<void(NodeId, slice<NodeId>)>>;
    auto allows_shadow(ref<str> name) const -> bool;
    auto inline_sheet(NodeId id) -> Result<StyleSheet, Error> { return inline_sheet(id, {}, nullptr); }
    auto import_node(const Document &source, NodeId child, NodeId document, bool deep, usize limit,
                     Option<ref<Reclaim>> reclaim = {}) -> Result<NodeId, Error>;
    auto clone_node(NodeId id, bool deep, usize limit, Option<ref<Reclaim>> reclaim = {},
                    NodeId document = no_node) -> Result<NodeId, Error>;
    enum class SelectionUpdate { Changed,
                                 Force,
                                 FinishMultiple };
    auto refresh_selected_content(NodeId root, usize limit, Option<ref<Reclaim>> reclaim, SelectionUpdate mode,
                                  Option<ref<ContentReplaced>> replaced, NodeId pending_option) -> Result<empty, Error>;

#if LITO_FEAT_HTML5
    enum class AdoptionMode { Node,
                              Insertion };
    struct Adoption {
        struct Transfer {
            NodeId source, destination;
        };
        NodeId root, changed_parent;
        Vec<Transfer> transfers;
    };
    auto adopt_from(Document &source, NodeId child, NodeId document, AdoptionMode mode, usize limit, Option<ref<Reclaim>> reclaim = {})
        -> Result<Adoption, Error>;
    enum class TableCollection { Bodies,
                                 Rows,
                                 Cells };
    auto table_items(NodeId root, TableCollection collection) const -> Vec<NodeId>;
    // Updates the selected resource and density without changing content attributes.
    auto select_image_source(NodeId id, Size viewport = {}, Scalar pixel_ratio = 1, ImageTypeSupport supports = nullptr) -> bool;
    auto tab_index(NodeId id) const -> Option<int>;
    auto viewport_style(slice<ComputedStyle> styles) const -> ViewportStyle;
    auto canvas_background(slice<ComputedStyle> styles) const -> NodeId { return viewport_style(styles).background; }
    auto create_element(ref<str> name, NodeId document = 0, Namespace ns = Namespace::Html, bool preserve_case = false) -> NodeId;
    auto create_element_ns(QualifiedName name, NodeId document = 0) -> NodeId;
    auto parse_document(ref<str> markup, usize limit, Option<ref<Reclaim>> reclaim = {},
                        bool declarative_shadow_roots = false) -> Result<NodeId, Error>;
    auto create_html_document(Option<ref<str>> title, usize limit, Option<ref<Reclaim>> reclaim = {}) -> Result<NodeId, Error>;
    void disable_shadow(String name) { shadow_disabled_.insert(rstd::move(name)); }
    auto attach_shadow(NodeId host, ShadowMode mode, ShadowOptions options = {}) -> Option<NodeId>;
    void insert_loaded_sheet(usize index, StyleSheet sheet, NodeHandle owner, bool imported);
    void replace_linked_sheet(NodeHandle owner, StyleSheet sheet);
    auto invalidate_style_block(NodeId id) -> bool;
    void refresh_style_sheets();
    void refresh_shadow_styles() { refresh_style_sheets(); }
    void set_attribute(NodeId id, ref<str> name, ref<str> value, Namespace ns = Namespace::None);
    auto remove_attribute(NodeId id, ref<str> name) -> bool;
    void set_attribute_ns(NodeId id, ref<str> uri, ref<str> name, ref<str> value);
    auto remove_attribute_ns(NodeId id, ref<str> uri, ref<str> local_name) -> bool;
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
#endif

    auto can_insert(usize count, usize limit, Option<ref<Reclaim>> reclaim) const -> bool;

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
#if LITO_FEAT_HTML5
    rstd::collections::HashSet<String> shadow_disabled_;
#endif
    rstd::collections::HashMap<String, StyleSource> style_sources_;
#if LITO_FEAT_HTML5
    rstd::collections::HashSet<NodeId> changed_styles_;
#endif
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

#if LITO_FEAT_HTML5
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
struct ScriptPosition {
    unsigned line { 1 }, column { 1 };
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
    struct InertDocument {
        NodeId root;
    };
    DocumentParser(HtmlDocument &document, InertDocument target);
    ~DocumentParser();
    auto stream_open() const -> bool;
    void close_stream();
    auto blocked() const -> bool;
    auto advance() -> Result<NodeId, Error>;
    auto script_position(NodeId script) const -> Option<ScriptPosition>;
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
#endif

auto parse(ref<str> input, ParseOptions options = {}) -> Result<HtmlDocument, Error>;
// The context controls parsing. The result's root owns the fragment children.
auto parse_fragment(ref<str> input, ref<str> context_tag = "body"_str, ParseOptions options = {}) -> Result<HtmlDocument, Error>;
} // namespace veccss::html
