module veccss;
import rstd;
import :layout;

using namespace rstd::prelude;

namespace veccss {
ParagraphCache::Entry::Entry(const TextRequest &input, const rstd::sync::Arc<ParagraphLayout> &line, usize count, usize cost)
    : request(input), strings(Vec<String>::with_capacity(count)), spans(Vec<TextSpan>::from(input.spans)),
      images(Vec<InlineImage>::from(input.images)), links(Vec<LinkRange>::from(input.links)),
      inlines(Vec<InlineRange>::from(input.inlines)), spaces(Vec<InlineSpace>::from(input.spaces)),
      line_bands(Vec<TextLineBand>::from(input.line_bands)), result(line.clone()), bytes(cost) {
    // The string array must not grow after we bind the fallback slices.
    auto own = [&](ref<str> value) {
        strings.push(String::make(value));
        return strings[strings.len() - usize(1)].as_str();
    };
    auto save_style = [&](TextStyle &style) {
        style.font_family = own(style.font_family);
        const auto first = strings.len();
        for (const auto &name : style.font_fallbacks)
            strings.push(name.clone());
        style.font_fallbacks = strings.as_slice()[Range<usize> { first, strings.len() }];
        if (!style.font_features.is_empty()) {
            font_features.push(Vec<FontFeature>::from(style.font_features));
            style.font_features = font_features[font_features.len() - usize(1)].as_slice();
        }
        if (!style.font_variations.is_empty()) {
            font_variations.push(Vec<FontVariation>::from(style.font_variations));
            style.font_variations = font_variations[font_variations.len() - usize(1)].as_slice();
        }
        if (!style.shadows.is_empty()) {
            shadows.push(Vec<Shadow>::from(style.shadows));
            style.shadows = shadows[shadows.len() - usize(1)].as_slice();
        }
    };
    request.text = own(input.text);
    request.language = own(input.language);
    save_style(request.style);
    for (auto &span : spans)
        save_style(span.style);
    for (auto &image : images)
        image.source = own(image.source);
    for (auto &link : links)
        link.target = own(link.target);
    request.spans = spans.as_slice();
    request.images = images.as_slice();
    request.links = links.as_slice();
    request.inlines = inlines.as_slice();
    request.spaces = spaces.as_slice();
    request.line_bands = line_bands.as_slice();
}

auto ParagraphCache::lookup(NodeId owner, const TextRequest &request) -> Option<rstd::sync::Arc<ParagraphLayout>> {
    if (auto entries = entries_.get_mut(owner)) {
        for (auto &entry : **entries) {
            if (entry->request == request) {
                entry->used = true;
                return Some(entry->result.clone());
            }
        }
    }
    return None();
}

void ParagraphCache::remember(NodeId owner, const TextRequest &request, const rstd::sync::Arc<ParagraphLayout> &line) {
    // Bound both constraint variants per owner and retained inputs and geometry per document.
    constexpr auto budget = usize(8 * 1024 * 1024);
    auto entries = entries_.get_mut(owner);
    if (entries && (*entries)->len() >= usize(8))
        return;
    auto bytes = usize(sizeof(Entry) + sizeof(ParagraphLayout)) +
                 request.spans.len() * usize(sizeof(TextSpan)) + request.images.len() * usize(sizeof(InlineImage)) +
                 request.links.len() * usize(sizeof(LinkRange)) + request.inlines.len() * usize(sizeof(InlineRange)) +
                 request.spaces.len() * usize(sizeof(InlineSpace)) +
                 request.line_bands.len() * usize(sizeof(TextLineBand)) +
                 (line->images.len() + line->links.len() + line->inlines.len()) * usize(sizeof(TextBox)) +
                 line->selection.len() * usize(sizeof(Rect));
    usize count {};
    auto add = [&](ref<str> value) {
        ++count;
        bytes += usize(sizeof(String)) + value->len();
    };
    auto add_style = [&](const TextStyle &style) {
        add(style.font_family);
        if (!style.font_features.is_empty())
            bytes += usize(sizeof(Vec<FontFeature>)) + style.font_features.len() * usize(sizeof(FontFeature));
        if (!style.font_variations.is_empty())
            bytes += usize(sizeof(Vec<FontVariation>)) + style.font_variations.len() * usize(sizeof(FontVariation));
        if (!style.shadows.is_empty())
            bytes += usize(sizeof(Vec<Shadow>)) + style.shadows.len() * usize(sizeof(Shadow));
        for (const auto &name : style.font_fallbacks)
            add(name.as_str());
    };
    add(request.text);
    add(request.language);
    add_style(request.style);
    for (const auto &span : request.spans)
        add_style(span.style);
    for (const auto &image : request.images)
        add(image.source);
    for (const auto &link : request.links)
        add(link.target);
    if (bytes > budget - bytes_)
        return;
    bytes_ += bytes;
    auto entry = Box<Entry>::make(request, line, count, bytes);
    if (entries)
        (*entries)->push(rstd::move(entry));
    else {
        Variants variants;
        variants.push(rstd::move(entry));
        entries_.insert(NodeId(owner), rstd::move(variants));
    }
}

void ParagraphCache::finish() {
    entries_.retain([&](NodeId, Variants &entries) {
        for (auto i = entries.len(); i > usize();) {
            auto &entry = entries[--i];
            if (!rstd::exchange(entry->used, false)) {
                bytes_ -= entry->bytes;
                entries.remove(i);
            }
        }
        return !entries.is_empty();
    });
}

void ParagraphCache::clear() {
    entries_.clear();
    bytes_ = {};
}
} // namespace veccss
