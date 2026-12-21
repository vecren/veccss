module veccss:css.inline_cache;
import rstd;
import :model;
import :css;
import :css.declaration;

using namespace rstd::prelude;

namespace veccss::css {

class InlineCache {
#if LITO_FEAT_CSSOM
    using Entry = StyleDeclaration;
#else
    struct Entry {
        String source;
        Vec<Declaration> entries;
        explicit Entry(ref<str> text);
    };
#endif
    Vec<Option<Entry>> entries_;
    auto get(NodeId id, ref<str> source) -> Entry &;
#if LITO_FEAT_CSSOM
    void commit(Document &document, NodeId id, StyleDeclaration &style);
#endif

  public:
    auto properties(NodeId id, ref<str> source) -> const Vec<Declaration> &;
    void remove(NodeId id);
#if LITO_FEAT_CSSOM
    auto inline_style(const Document &document, NodeId id) -> const StyleDeclaration &;
    void set_inline_text(Document &document, NodeId id, ref<str> text);
    auto set_inline_property(Document &document, NodeId id, ref<str> name, ref<str> value, bool important) -> bool;
#endif
};

} // namespace veccss::css
