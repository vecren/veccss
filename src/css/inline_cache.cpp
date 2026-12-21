module veccss;
import rstd;
import :model;
import :css;
import :css.declaration;
import :css.inline_cache;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::css {

#if !LITO_FEAT_CSSOM
InlineCache::Entry::Entry(ref<str> text) : source(String::make(text)), entries(inline_properties(text)) {}
#endif

auto InlineCache::get(NodeId id, ref<str> source) -> Entry & {
    if (entries_.len() <= usize(id))
        entries_.resize_with(usize(id) + usize(1), [] {
            return None<Entry>();
        });
    auto &cached = entries_[usize(id)];
#if LITO_FEAT_CSSOM
    if (!cached || cached->state_->source.as_str() != source)
#else
    if (!cached || cached->source.as_str() != source)
#endif
        cached = Some(Entry(source));
    return *cached;
}

auto InlineCache::properties(NodeId id, ref<str> source) -> const Vec<Declaration> & {
#if LITO_FEAT_CSSOM
    return get(id, source).state_->entries;
#else
    return get(id, source).entries;
#endif
}

void InlineCache::remove(NodeId id) {
    if (usize(id) < entries_.len())
        entries_[usize(id)] = None();
}

#if LITO_FEAT_CSSOM
auto InlineCache::inline_style(const Document &document, NodeId id) -> const StyleDeclaration & {
    return get(id, document.unqualified_attribute(id, "style"_str).unwrap_or(""_str));
}

void InlineCache::commit(Document &document, NodeId id, StyleDeclaration &style) {
    style.state_->source = style.css_text();
    document.set_attribute(id, "style"_str, style.state_->source.as_str());
}

void InlineCache::set_inline_text(Document &document, NodeId id, ref<str> text) {
    auto &style = get(id, text);
    commit(document, id, style);
}

auto InlineCache::set_inline_property(Document &document, NodeId id, ref<str> name, ref<str> value, bool important) -> bool {
    auto &style = get(id, document.unqualified_attribute(id, "style"_str).unwrap_or(""_str));
    if (!style.state_->edit(name, value, important))
        return false;
    commit(document, id, style);
    return true;
}
#endif

} // namespace veccss::css
