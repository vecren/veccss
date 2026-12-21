module veccss;
import rstd;
#if LITO_FEAT_CSSOM
import :css.inline_cache;
#endif
import :model;
import :css;
import :css.resolver;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss {

namespace {
auto compute_document(const Document &document, slice<StyleSheet> sheets, Option<Scalar> width,
                      Option<Scalar> height, css::InlineCache *cache) -> Result<Vec<ComputedStyle>, Error> {
    css::StyleResolver resolver;
    const auto nodes = document.nodes();
    resolver.resize(nodes.len());
    resolver.prepare(document, sheets, width, height);
    css::StylePass pass { .inline_cache = cache };
    auto subtree = [&](NodeId start) {
        auto cursor = document.shadow_including_subtree(start);
        while (auto id = cursor.next())
            resolver.resolve(document, *id, pass);
    };
    subtree(document.root());
    for (usize i { 1 }; i < nodes.len(); ++i) {
        const auto id = static_cast<NodeId>(i.to_primitive());
        if (nodes[i].parent_or_host() == no_node && document.contains(id))
            subtree(id);
    }
    return Ok(rstd::move(resolver.styles));
}
} // namespace

auto compute_styles(const Document &document, slice<StyleSheet> sheets, Option<Scalar> viewport_width,
                    Option<Scalar> viewport_height) -> Result<Vec<ComputedStyle>, Error> {
    return compute_document(document, sheets, viewport_width, viewport_height, nullptr);
}

#if LITO_FEAT_CSSOM
InlineStyles::InlineStyles() : cache_(Box<css::InlineCache>::make()) {}
InlineStyles::~InlineStyles() = default;
InlineStyles::InlineStyles(InlineStyles &&) noexcept = default;
auto InlineStyles::operator=(InlineStyles &&) noexcept -> InlineStyles & = default;
auto InlineStyles::inline_style(const Document &document, NodeId id) -> const StyleDeclaration & {
    return cache_->inline_style(document, id);
}
void InlineStyles::set_inline_text(Document &document, NodeId id, ref<str> text) {
    cache_->set_inline_text(document, id, text);
}
auto InlineStyles::set_inline_property(Document &document, NodeId id, ref<str> name, ref<str> value, bool important) -> bool {
    return cache_->set_inline_property(document, id, name, value, important);
}
auto InlineStyles::compute_styles(const Document &document, slice<StyleSheet> sheets, Option<Scalar> viewport_width,
                                  Option<Scalar> viewport_height) -> Result<Vec<ComputedStyle>, Error> {
    return compute_document(document, sheets, viewport_width, viewport_height, &*cache_);
}
#endif

} // namespace veccss
