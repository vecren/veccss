export module veccss:model;
import rstd;
using namespace rstd::prelude;
using namespace rstd::literals;

export namespace veccss {
using Scalar = double;
inline constexpr Scalar max_layout_extent = 16'777'216;
using Index = unsigned;
using NodeId = unsigned;
inline constexpr NodeId no_node = ~NodeId {};

struct NodeHandle {
    NodeId id { no_node };
    rstd::uint64_t generation {};
    auto operator==(const NodeHandle &) const -> bool = default;
};

struct ConnectedIframe {
    NodeHandle element;
    rstd::uint64_t source_revision {};
};

class AttributeTokens {
    ref<str> input_;
    usize position_ {};

  public:
    explicit AttributeTokens(ref<str> input) : input_(input) {}
    auto next() -> Option<ref<str>>;
};

enum class Error { InvalidInput,
                   Limit,
                   Backend };

struct Point {
    Scalar x {}, y {};
};
struct LinearTransform {
    Scalar a { 1 }, b {}, c {}, d { 1 };
    // A zero depth scale makes the full transform singular without changing projected bounds.
    bool collapsed_depth {};
    auto operator==(const LinearTransform &) const -> bool = default;
    auto uniform() const -> bool { return !collapsed_depth && !b && !c && a == d; }
    auto identity() const -> bool { return uniform() && a == 1; }
    auto determinant() const -> Scalar { return a * d - b * c; }
    auto invertible() const -> bool { return !collapsed_depth && determinant() != 0; }
    auto map(Point p) const -> Point { return { a * p.x + c * p.y, b * p.x + d * p.y }; }
    auto compose(LinearTransform m) const -> LinearTransform {
        const auto x = map({ m.a, m.b }), y = map({ m.c, m.d });
        return { x.x, x.y, y.x, y.y, collapsed_depth || m.collapsed_depth };
    }
};
struct Size {
    Scalar width {}, height {};
    auto operator==(const Size &) const -> bool = default;
};
struct Rect {
    Scalar x {}, y {}, width {}, height {};
    auto contains(Point point) const -> bool {
        return point.x >= x && point.y >= y && point.x < x + width && point.y < y + height;
    }
};
struct Color {
    unsigned char red {}, green {}, blue {}, alpha {};
    auto operator==(const Color &) const -> bool = default;
};
struct TextRange {
    Index begin {}, end {};
    auto operator==(const TextRange &) const -> bool = default;
};

#if LITO_FEAT_INTERACTIVE_CONTROLS
struct TextControlSelection {
    Index start {}, end {};
    bool backward {};
    auto directed() const -> TextRange { return backward ? TextRange { end, start } : TextRange { start, end }; }
    auto operator==(const TextControlSelection &) const -> bool = default;
};
enum class ControlValueSource { Script,
                                User };
enum class ControlConversion { Number,
                               Date };
#endif

enum class NodeKind { Document,
                      DocumentType,
                      Element,
                      Text,
                      CDataSection,
                      Comment,
                      ProcessingInstruction,
                      DocumentFragment,
                      Vacant };
enum class InsertionError { Hierarchy,
                            NotFound };
enum class NameCase { Sensitive,
                      AsciiInsensitive };
enum class ShadowMode { Open,
                        Closed };
struct ShadowOptions {
    bool clonable {}, serializable {}, delegates_focus {}, manual_slot_assignment {}, declarative {}, available_to_internals {};
};
enum class TopLayerKind { None,
                          Modal,
                          Popover };
enum class ContentRole { Normal,
                         LineBreak,
                         Image,
                         Frame,
                         TextInput,
                         TextArea,
                         Progress,
                         Select };
enum class ControlKind { None,
                         Text,
                         Checkbox,
                         Radio,
                         Select,
                         Button,
                         Hidden };
enum class InputValueMode { Value,
                            Default,
                            DefaultOn,
                            Filename };
enum class InputNumber { Other,
                         Number,
                         Range,
                         Date,
                         Month,
                         Week,
                         Time,
                         Local };
struct InputType {
    ref<str> name;
    ControlKind control { ControlKind::Text };
    InputValueMode mode { InputValueMode::Value };
    InputNumber numeric { InputNumber::Other };
    bool selectable {};
};
enum class CompatibilityMode { NoQuirks,
                               LimitedQuirks,
                               Quirks };
enum class DocumentFormat { Html,
                            Xhtml,
                            Xml,
                            Svg };
enum class Namespace { None,
                       Html,
                       Svg,
                       MathML,
                       XLink,
                       Xml,
                       Xmlns };
auto namespace_uri(Namespace ns) -> ref<str>;
auto namespace_from_uri(ref<str> uri) -> Option<Namespace>;

enum class NameError { InvalidCharacter,
                       Namespace };
enum class NameKind { Element,
                      Attribute };
struct QualifiedName {
    Namespace ns;
    ref<str> local, prefix { ""_str }, custom_uri { ""_str };
};
auto valid_element_name(ref<str> name) -> bool;
auto parse_qualified_name(ref<str> uri, ref<str> name, NameKind kind) -> Result<QualifiedName, NameError>;

struct Attribute {
    String name, value;
    Namespace ns { Namespace::None };
    Option<Box<String>> custom_uri;
    auto namespace_uri() const [[clang::lifetimebound]] -> ref<str>;
    auto local_name() const [[clang::lifetimebound]] -> ref<str>;
};
struct DocumentTypeIds {
    String public_id, system_id;
};
struct ElementNamespace {
    String uri, qualified;
    usize prefix_length {};
};
struct TableHints {
    String cell, row, section, column_group;
};
struct Progress {
    Scalar maximum { 1 };
    Option<Scalar> amount;
    auto value() const -> Scalar { return amount ? rstd::cmp::min(*amount, maximum) : 0; }
    auto position() const -> Scalar { return amount ? value() / maximum : -1; }
};
struct Node {
    NodeKind kind { NodeKind::Document };
    Namespace ns { Namespace::None };
    DocumentFormat format { DocumentFormat::Xml };
    CompatibilityMode compatibility { CompatibilityMode::NoQuirks };
    NodeId parent { no_node };
    NodeId document {};
    String name, text, hint, link, resource;
    Option<Box<TableHints>> table_hints;
    Option<Box<Progress>> progress_state;
    Option<Box<DocumentTypeIds>> document_type_ids;
    Option<Box<ElementNamespace>> element_namespace;
    Option<Size> local_image;
    Scalar image_density { 1 };
    Vec<Attribute> attributes;
    Vec<NodeId> children;
    // Shadow roots are fragments. Neither edge participates in ordinary DOM traversal.
    NodeId shadow_root { no_node }, host { no_node };
    // Template contents share the arena without participating in the composed tree.
    NodeId template_contents { no_node }, template_owner { no_node }, template_document { no_node };
    ShadowMode mode { ShadowMode::Open };
    ShadowOptions shadow_options;
    TopLayerKind top_layer { TopLayerKind::None };
    ContentRole role { ContentRole::Normal };
    int list_start { 1 };
    Option<int> list_value;
    Index column_span { 1 }, row_span { 1 };
    bool image_broken {};
    bool pending_script {};
    bool force_async {};
    // Includes this node and shadow descendants, excluding inert template contents.
    Index subtree_iframes {};
    rstd::uint64_t generation {};
#if LITO_FEAT_INCREMENTAL_STYLE
    rstd::uint64_t removed_at {};
#endif

    auto is_html() const -> bool { return kind == NodeKind::Element && ns == Namespace::Html; }
    auto is_iframe() const -> bool { return is_html() && name.as_str() == "iframe"_str; }
    auto is_details() const -> bool { return is_html() && name.as_str() == "details"_str; }
    auto is_svg_viewport() const -> bool { return ns == Namespace::Svg && name.as_str() == "svg"_str; }
    auto is_svg_image() const -> bool { return ns == Namespace::Svg && name.as_str() == "image"_str; }
    auto is_image_element() const -> bool { return (is_html() && name.as_str() == "img"_str) || is_svg_image(); }
    auto is_text() const -> bool { return kind == NodeKind::Text || kind == NodeKind::CDataSection; }
    auto is_slottable() const -> bool { return kind == NodeKind::Element || is_text(); }
    auto is_character_data() const -> bool {
        return is_text() || kind == NodeKind::Comment || kind == NodeKind::ProcessingInstruction;
    }
    auto namespace_uri() const [[clang::lifetimebound]] -> ref<str>;
    auto qualified_name() const [[clang::lifetimebound]] -> ref<str>;
    auto prefix() const [[clang::lifetimebound]] -> ref<str>;
    auto element_name() const [[clang::lifetimebound]] -> QualifiedName;
    auto same_element_type(const Node &other) const -> bool;
    auto public_id() const [[clang::lifetimebound]] -> ref<str>;
    auto system_id() const [[clang::lifetimebound]] -> ref<str>;
    auto attribute(ref<str> name) const [[clang::lifetimebound]] -> Option<ref<str>>;
    auto has_image() const -> bool;
    auto density_corrected_size(Size decoded) const -> Size;
    auto progress() const -> Progress { return progress_state ? **progress_state : Progress {}; }
    auto is_replaced_control() const -> bool {
        return role == ContentRole::TextInput || role == ContentRole::TextArea || role == ContentRole::Select || role == ContentRole::Progress;
    }
    auto is_replaced() const -> bool { return has_image() || role == ContentRole::Frame || is_replaced_control(); }
    auto parent_or_host() const -> NodeId { return parent != no_node ? parent : host; }
    auto storage_parent() const -> NodeId { return template_owner != no_node ? template_owner : parent_or_host(); }
};

class TreeCursor;
class Document;

class NodeIterator {
    friend class Document;
    struct Pointer {
        NodeId node;
        bool before;
    };
    struct Position {
        NodeHandle root;
        mutable Pointer reference;
        mutable Option<Pointer> candidate;
    };
    rstd::rc::Rc<Position> position_;
    explicit NodeIterator(NodeHandle root);

  public:
    auto reference() const -> NodeId { return position_->reference.node; }
    auto before() const -> bool { return position_->reference.before; }
    void begin();
    auto advance(const Document &tree, bool forward) -> NodeId;
    void finish(bool accepted);
};

class Document {
  public:
    enum class Insertion { Insert,
                           Replace,
                           ReplaceAll,
                           Move };

  private:
    Vec<Node> nodes_;
    Vec<NodeId> free_;
    Vec<NodeId> top_layer_, shadow_roots_;
    struct Slot {
        Vec<NodeHandle> manual;
        Vec<NodeId> assigned;
        NodeId root { no_node };
        bool fallback_changed {}, manual_changed {}, signaled {};
    };
    mutable rstd::collections::HashMap<NodeId, Slot> slots_;
    mutable rstd::collections::HashMap<NodeId, NodeId> assignments_;
    mutable Vec<NodeId> signaled_slots_;
    mutable bool slots_dirty_ {};
    mutable rstd::collections::HashMap<NodeId, Vec<NodeId>> disclosure_order_;
    void invalidate_children(NodeId parent, NodeId changed = no_node);
    void update_slots() const;
    NodeHandle target_ {};
    NodeId focused_ { no_node };
    NodeId hovered_ { no_node };
    mutable Vec<NodeId> hover_path_;
    Vec<NodeId> pressed_path_;
    void interaction_path(NodeId target, Vec<NodeId> &path) const;
    bool focus_visible_ {};
    void clear_interaction_state(NodeId subtree);
    void disconnect(NodeId parent, NodeId child);
#if LITO_FEAT_INCREMENTAL_STYLE
    rstd::uint64_t removal_revision_ {};
#endif
    NameCase names_;
    rstd::uint64_t radio_revision_ {};
    struct RadioOwner {
        NodeHandle radio, owner;
    };
    Vec<RadioOwner> associated_radios_;
    rstd::uint64_t iframe_revision_ {};
    Vec<ConnectedIframe> connected_iframes_;
    bool has_selected_content_ {};
    bool has_iframes_ {};
    usize pending_scripts_ {};
    Vec<rstd::rc::Weak<NodeIterator::Position>> iterators_;
    usize prune_iterators_ { 32 };
    void before_removal(NodeId parent, NodeId child = no_node);
    struct ControlState {
        const InputType *input {};
        Option<NodeId> selected;
        Option<bool> detached_selected;
        Option<bool> checked;
#if LITO_FEAT_INTERACTIVE_CONTROLS
        bool dirty_checked {};
        bool indeterminate {};
        bool form_associated {};
        bool dirty_value {};
        Option<String> value;
        Option<double> number;
        TextControlSelection text_selection;
        String custom_validity;
#endif
    };
    // A clone can insert into the same table while borrowing the source state.
    rstd::collections::HashMap<NodeId, Box<ControlState>> controls_;
    auto control_state(NodeId id) const [[clang::lifetimebound]] -> const ControlState &;
    auto edit_control(NodeId id) [[clang::lifetimebound]] -> ControlState &;
    static auto normalized_lines(ref<str> value, bool multiline) -> String;
    static auto parse_control_number(ref<str> value, bool strict) -> Option<double>;
    mutable rstd::collections::HashMap<NodeId, Box<String>> option_texts_;
    void update_text_controls(NodeId id);
    bool selection_changed_ {};
    static auto is_option(const Node &node) -> bool;
    void options_removed(NodeId parent, NodeId child);
    void attribute_changed(NodeId id, ref<str> name);
    auto in_datalist(NodeId id) const -> bool;
    auto image_button(NodeId id) const -> bool;
#if LITO_FEAT_INTERACTIVE_CONTROLS
    void update_control_input(NodeId id, ref<str> name, const InputType &previous);
    auto set_input_value(NodeId id, ref<str> value, bool dirty, ControlValueSource source) -> bool;
    struct NumericInput;
    auto set_numeric_value(NodeId id, ref<str> value, bool dirty) -> Option<bool>;
    auto store_control_value(NodeId id, String value, Option<double> number, bool dirty) -> bool;
#endif
    void erase_attribute(NodeId id, usize index);
    void reconcile_radio(NodeId id);
    auto radio_peers(NodeId id) const -> Vec<NodeId>;
    void uncheck_radio_peers(NodeId id);
    void refresh_radio_owners(NodeId changed);
    void reconcile_inserted(NodeId id);
    void set_parent(NodeId child, NodeId parent, bool moving = false);
    auto append(NodeId parent, Node value) -> NodeId;
    auto ensure_template_document(NodeId document) -> NodeId;
    void adopt(NodeId id, NodeId document);
    auto insert_nodes(NodeId parent, NodeId child, NodeId reference, Insertion mode) -> Result<empty, InsertionError>;
    void reparent(NodeId parent, NodeId child, NodeId reference, bool moving = false);
    auto detach_child(NodeId parent, NodeId child, bool moving) -> bool;
    void detach_children(NodeId parent);

  public:
    explicit Document(NameCase names = NameCase::Sensitive);
    Document(Document &&) = default;
    auto operator=(Document &&) -> Document & = default;
    auto root() const -> NodeId { return 0; }
    auto nodes() const [[clang::lifetimebound]] -> slice<Node> { return nodes_.as_slice(); }
    auto node_count() const -> usize { return nodes_.len() - free_.len(); }
    auto contains(NodeId id) const -> bool { return usize(id) < nodes_.len() && node(id).kind != NodeKind::Vacant; }
    auto handle(NodeId id) const -> NodeHandle { return contains(id) ? NodeHandle { id, node(id).generation } : NodeHandle {}; }
    // Released subtrees must no longer be observable. Their IDs can be reused by subsequent insertions.
    auto release_detached(slice<NodeId> roots) -> usize;
    auto node(NodeId id) const [[clang::lifetimebound]] -> const Node & { return nodes_[usize(id)]; }
    auto equal_node(NodeId id, const Document &other, NodeId other_id) const -> bool;
    auto names_equal(ref<str> a, ref<str> b) const -> bool;
    auto names_equal(NodeId id, ref<str> a, ref<str> b) const -> bool;
    auto matches_name(NodeId id, ref<str> name) const -> bool;
    auto tag_name(NodeId id) const -> String;
    auto element_by_id(NodeId root, ref<str> name, bool include_root = false) const -> NodeId;
    auto elements_by_tag(NodeId root, ref<str> name, Option<ref<str>> namespace_uri = {}) const -> Vec<NodeId>;
    auto elements_by_class(NodeId root, ref<str> names) const -> Vec<NodeId>;
    auto attribute(NodeId id, ref<str> name) const [[clang::lifetimebound]] -> Option<ref<str>>;
    auto language(NodeId id) const [[clang::lifetimebound]] -> ref<str>;
    auto unqualified_attribute(NodeId id, ref<str> name) const [[clang::lifetimebound]] -> Option<ref<str>>;
    auto attribute_ns(NodeId id, ref<str> uri, ref<str> local_name) const [[clang::lifetimebound]] -> Option<ref<str>>;
    // Preorder including the start node. Structural changes invalidate the cursor.
    auto subtree(NodeId start, bool include_templates = false) const [[clang::lifetimebound]] -> TreeCursor;
    auto shadow_including_subtree(NodeId start) const [[clang::lifetimebound]] -> TreeCursor;
    auto sibling(NodeId id, bool previous, bool elements = false) const -> NodeId;
    auto node_iterator(NodeId root) -> NodeIterator;
    auto tree_root(NodeId start, bool composed = false) const -> NodeId;
    auto host_including_contains(NodeId ancestor, NodeId descendant) const -> bool;
    auto retarget(NodeId target, NodeId against) const -> NodeId;
    auto has_slots() const -> bool { return !slots_.is_empty(); }
    auto assigned_slot(NodeId id, bool open_only = false) const -> NodeId;
    auto assigned_nodes(NodeId slot, bool flatten = false) const -> Vec<NodeId>;
    auto assign_slot(NodeId slot, slice<NodeId> nodes) -> bool;
    auto take_slot_changes() -> Vec<NodeId>;
    auto main_summary(NodeId id) const -> NodeId;
    auto layout_children(NodeId id) const [[clang::lifetimebound]] -> slice<NodeId>;
    auto layout_parent(NodeId id) const -> NodeId;
    auto interaction_parent(NodeId id) const -> NodeId;
    auto set_hovered_element(NodeId id) -> bool;
    auto hovered_elements() const [[clang::lifetimebound]] -> slice<NodeId>;
    auto set_pressed_element(NodeId id) -> bool;
    auto pressed_elements() const [[clang::lifetimebound]] -> slice<NodeId> { return pressed_path_.as_slice(); }
    auto focused_element() const -> NodeId { return focused_; }
    auto target_element() const -> NodeId;
    auto set_target_element(NodeId id) -> bool;
    auto focus_visible() const -> bool { return focus_visible_; }
    void set_focused_element(NodeId id, bool visible);
    auto top_layer() const [[clang::lifetimebound]] -> slice<NodeId> { return top_layer_.as_slice(); }
    auto set_top_layer(NodeId id, TopLayerKind kind) -> bool;

    // All documents in this arena share node identities, including after adoption.
    auto create_document(DocumentFormat format = DocumentFormat::Html) -> NodeId;
    auto create_document(bool html) -> NodeId {
        return create_document(html ? DocumentFormat::Html : DocumentFormat::Xml);
    }
    auto compatibility_mode(NodeId id) const -> CompatibilityMode { return node(node(id).document).compatibility; }
    void set_compatibility_mode(NodeId document, CompatibilityMode mode);
    auto is_html_document(NodeId id) const -> bool { return node(node(id).document).format == DocumentFormat::Html; }
    auto default_element_namespace(NodeId id) const -> Namespace {
        const auto format = node(node(id).document).format;
        return format == DocumentFormat::Html || format == DocumentFormat::Xhtml ? Namespace::Html : Namespace::None;
    }
    auto create_document_type(NodeId document, ref<str> name, ref<str> public_id = ""_str,
                              ref<str> system_id = ""_str) -> NodeId;
    auto create_element(ref<str> name, ContentRole role = ContentRole::Normal, NodeId document = 0,
                        Namespace ns = Namespace::Html) -> NodeId;
    auto create_element_ns(QualifiedName name, ContentRole role = ContentRole::Normal, NodeId document = 0) -> NodeId;
    auto create_cdata_section(ref<str> text, NodeId document = 0) -> NodeId;
    auto create_comment(ref<str> text, NodeId document = 0) -> NodeId;
    auto create_processing_instruction(ref<str> target, ref<str> data, NodeId document = 0) -> NodeId;
    auto create_text(ref<str> text, NodeId document = 0) -> NodeId;
    auto create_fragment(NodeId document = 0) -> NodeId;
    auto template_contents_cost(NodeId id) const -> usize;
    auto ensure_template_contents(NodeId id, bool transfer_children = false) -> NodeId;
    auto shadow_roots() const [[clang::lifetimebound]] -> slice<NodeId> { return shadow_roots_.as_slice(); }
    auto attach_shadow(NodeId host, ShadowMode mode, ShadowOptions options = {}) -> Option<NodeId>;
    // DOM insertion validates a complete fragment and enforces document structure.
    auto validate_insertion(NodeId parent, NodeId child, NodeId reference, Insertion mode, const Document &source) const -> Result<empty, InsertionError>;
    auto pre_insert(NodeId parent, NodeId child, NodeId reference = no_node) -> Result<empty, InsertionError>;
    auto replace_child(NodeId parent, NodeId child, NodeId old) -> Result<empty, InsertionError>;
    auto replace_children(NodeId parent, NodeId child = no_node) -> Result<empty, InsertionError>;
    // Queued selectedcontent updates follow an atomic move, after the option state has changed.
    auto move_before(NodeId parent, NodeId child, NodeId reference = no_node) -> Result<Vec<NodeId>, InsertionError>;
    auto insert_before(NodeId parent, NodeId child, NodeId reference) -> bool;
    auto append_child(NodeId parent, NodeId child) -> bool;
    auto remove_child(NodeId parent, NodeId child) -> bool;
    auto adopt_node(NodeId document, NodeId child) -> bool;
    auto move_children(NodeId from, NodeId to) -> bool;
    auto append_element(NodeId parent, ref<str> name, ContentRole role = ContentRole::Normal, Namespace ns = Namespace::Html) -> NodeId;
    auto append_text(NodeId parent, ref<str> text) -> NodeId;
    auto append_text_data(NodeId text, ref<str> value) -> bool;
    void set_text_content(NodeId node, ref<str> text);
    void set_attribute(NodeId node, ref<str> name, ref<str> value, Namespace ns = Namespace::None);
    auto remove_attribute(NodeId node, ref<str> name) -> bool;
    void set_attribute_ns(NodeId id, ref<str> uri, ref<str> name, ref<str> value);
    auto remove_attribute_ns(NodeId id, ref<str> uri, ref<str> local_name) -> bool;
    auto control_kind(NodeId id) const -> ControlKind;
    auto input_type(NodeId id) const -> const InputType &;
    auto is_password(NodeId id) const -> bool;
    auto label_control(NodeId id) const -> NodeId;
    auto labelable(NodeId id) const -> bool;
    auto control_labels(NodeId id) const -> Vec<NodeId>;
    auto form_owner(NodeId id) const -> NodeId;
    auto form_controls(NodeId form) const -> Vec<NodeId>;
    auto form_elements(NodeId container) const -> Vec<NodeId>;
    auto submit_button(NodeId id) const -> bool;
    auto will_validate(NodeId id) const -> bool;
    auto value_missing(NodeId id) const -> bool;
    auto type_mismatch(NodeId id) const -> bool;
    auto validity(NodeId id) const -> Option<bool>;
    auto control_disabled(NodeId id) const -> bool;
    auto control_checked(NodeId id) const -> bool;
    auto control_indeterminate(NodeId id) const -> bool;
    auto matches_indeterminate(NodeId id) const -> bool;
    auto radio_group(NodeId id) const -> Vec<NodeId>;
    auto checked_radio(NodeId id) const -> NodeId;
    auto radio_revision() const -> rstd::uint64_t { return radio_revision_; }
#if LITO_FEAT_INCREMENTAL_STYLE
    auto removal_revision() const -> rstd::uint64_t { return removal_revision_; }
    auto removed_since(NodeId id, rstd::uint64_t revision) const -> bool;
#endif
    auto option_select(NodeId option) const -> NodeId;
    auto containing_select(NodeId id) const -> NodeId;
    auto selected_content_select(NodeId id) const -> NodeId;
    void set_pending_script(NodeId script, bool pending);
    void clear_force_async(NodeId script) { nodes_[usize(script)].force_async = false; }
    auto has_pending_scripts() const -> bool { return pending_scripts_ != usize(); }
    auto has_selected_content() const -> bool { return has_selected_content_; }
    auto has_iframes() const -> bool { return has_iframes_; }
    auto iframe_revision() const -> rstd::uint64_t { return iframe_revision_; }
    auto connected_iframes() const [[clang::lifetimebound]] -> slice<ConnectedIframe> { return connected_iframes_.as_slice(); }
    auto select_options(NodeId id) const -> Vec<NodeId>;
    auto select_size(NodeId id) const -> unsigned;
    auto text_columns(NodeId id) const -> unsigned;
    auto text_rows(NodeId id) const -> unsigned;
    auto selected_option(NodeId id) const -> NodeId;
    auto option_selected(NodeId option) const -> bool;
    auto option_label(NodeId option) const [[clang::lifetimebound]] -> ref<str>;
    auto option_text(NodeId option) const [[clang::lifetimebound]] -> ref<str>;
    auto control_value(NodeId id) const [[clang::lifetimebound]] -> ref<str>;
    auto control_text(NodeId id) const [[clang::lifetimebound]] -> ref<str>;
    void copy_control_state(NodeId target, const Document &source, NodeId id);
#if LITO_FEAT_INTERACTIVE_CONTROLS
    auto form_associated(NodeId id) const -> bool;
    auto custom_validity(NodeId id) const [[clang::lifetimebound]] -> ref<str>;
    auto text_selection(NodeId id) const -> TextControlSelection;
    void set_form_associated(NodeId id, bool associated);
    void set_control_checked(NodeId id, bool checked, bool dirty = true);
    void set_control_indeterminate(NodeId id, bool indeterminate);
    void cancel_radio_activation(NodeId id, NodeId previous);
    auto interactive_content(NodeId id) const -> bool;
    auto set_selected_option(NodeId id, NodeId option) -> bool;
    auto set_option_selected(NodeId option, bool selected) -> bool;
    void set_custom_validity(NodeId id, ref<str> message);
    struct FormEntry {
        String name, value;
        NodeId file_input { no_node };
    };
    auto form_entries(NodeId form, NodeId submitter = no_node) const -> Result<Vec<FormEntry>, Error>;
    void reset_control(NodeId id);
    auto normalize_control_input(NodeId id, ref<str> value) const -> String;
    auto set_control_value(NodeId id, ref<str> value, ControlValueSource source = ControlValueSource::Script) -> bool;
    auto control_number(NodeId id, ControlConversion mode) const -> Option<double>;
    auto set_control_number(NodeId id, double value, ControlConversion mode) -> bool;
    auto step_control(NodeId id, double count) -> bool;
    auto supports_text_selection(NodeId id) const -> bool;
    auto set_text_selection(NodeId id, TextRange range, bool backward = false) -> bool;
#endif
    void set_hint(NodeId node, ref<str> css);
    void set_table_hints(NodeId table, TableHints hints);
    auto table_hint(NodeId id) const -> Option<ref<str>>;
    void set_link(NodeId node, ref<str> target);
    void set_resource(NodeId node, ref<str> source, Scalar density = 1);
    auto set_image_broken(NodeId node, bool broken) -> bool;
    void set_local_image(NodeId node, Size intrinsic);
    void set_list_start(NodeId node, int start);
    void set_list_value(NodeId node, int value);
    void set_list_value(NodeId node, Option<int> value);
    void set_table_span(NodeId node, Index columns, Index rows);
};

class TreeCursor {
    struct Frame {
        NodeId id;
        usize next {};
    };
    const Document *document_;
    Vec<Frame> path_;
    NodeId pending_;
    bool include_shadow_, include_templates_;
    friend class Document;
    TreeCursor(const Document &document, NodeId start, bool include_shadow, bool include_templates = false)
        : document_(&document), pending_(start), include_shadow_(include_shadow), include_templates_(include_templates) {}

  public:
    auto next() -> Option<NodeId>;
};
} // namespace veccss
