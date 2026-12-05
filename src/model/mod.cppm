export module veccss:model;
export import rstd;
using namespace rstd::prelude;

export namespace veccss {
using Scalar = double;
using Index = unsigned;
using NodeId = unsigned;
inline constexpr NodeId no_node = ~NodeId {};

enum class Error { InvalidInput,
                   Limit,
                   Backend };

struct Point {
    Scalar x {}, y {};
};
struct Size {
    Scalar width {}, height {};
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

enum class NodeKind { Document,
                      Element,
                      Text };
enum class NameCase { Sensitive,
                      AsciiInsensitive };
enum class ContentRole { Normal,
                         LineBreak,
                         Image };
struct Attribute {
    String name, value;
};
struct Node {
    NodeKind kind { NodeKind::Document };
    NodeId parent { no_node };
    String name, text, hint, link, resource;
    Vec<Attribute> attributes;
    Vec<NodeId> children;
    ContentRole role { ContentRole::Normal };
    int list_start { 1 };
    Option<int> list_value;
    Index column_span { 1 }, row_span { 1 };

    auto attribute(ref<str> name) const [[clang::lifetimebound]] -> Option<ref<str>>;
};

class Document {
    Vec<Node> nodes_;
    NameCase names_;
    auto append(NodeId parent, Node value) -> NodeId;

  public:
    explicit Document(NameCase names = NameCase::Sensitive);
    Document(Document &&) = default;
    auto operator=(Document &&) -> Document & = default;
    auto root() const -> NodeId { return 0; }
    auto nodes() const [[clang::lifetimebound]] -> slice<Node> { return nodes_.as_slice(); }
    auto node(NodeId id) const [[clang::lifetimebound]] -> const Node & { return nodes_[usize(id)]; }
    auto names_equal(ref<str> a, ref<str> b) const -> bool;
    auto attribute(NodeId id, ref<str> name) const [[clang::lifetimebound]] -> Option<ref<str>>;

    // The parent and target IDs refer to nodes in this document.
    auto append_element(NodeId parent, ref<str> name, ContentRole role = ContentRole::Normal) -> NodeId;
    auto append_text(NodeId parent, ref<str> text) -> NodeId;
    void set_attribute(NodeId node, ref<str> name, ref<str> value);
    void set_hint(NodeId node, ref<str> css);
    void set_link(NodeId node, ref<str> target);
    void set_resource(NodeId node, ref<str> source);
    void set_list_start(NodeId node, int start);
    void set_list_value(NodeId node, int value);
    void set_table_span(NodeId node, Index columns, Index rows);
};
} // namespace veccss
