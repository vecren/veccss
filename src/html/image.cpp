module veccss;
import rstd;
import :ascii;
import :model;
import :css;
import :css.tokenizer;
import :css.values;
import :html;
import :html.syntax;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html {
namespace {
using namespace detail;

auto matches_media(ref<str> media, Scalar width) -> bool {
    if (media.trim_ascii()->is_empty())
        return true;
    css::Tokenizer list { media };
    do {
        const auto condition = list.read_components(","_str).trim_ascii();
        if (!condition->is_empty())
            if (auto query = MediaQuery::parse(condition); query && query->matches(Some(Scalar(width))))
                return true;
    } while (list.take(','));
    return false;
}

auto source_length(ref<str> text, Size viewport) -> Option<Scalar> {
    const css::Computation context { viewport, viewport };
    if (auto length = css::length(text)) {
        if (length->has_percentage() || length->value < 0)
            return None();
        return Some(css::computed_length(*length, 16, 16, context).value);
    }
    auto expression = css::calculation(text);
    if (!expression || expression->is_number())
        return None();
    for (const auto &term : expression->terms)
        if (term.has_percentage())
            return None();
    const auto length = css::computed_sum(expression->terms.as_slice(), 16, 16, context);
    return Some(rstd::cmp::max(0.0, length.value));
}

auto source_size(ref<str> sizes, Size viewport) -> Scalar {
    css::Tokenizer list { sizes };
    do {
        const auto item = list.read_components(","_str).trim_ascii();
        css::Tokenizer cursor { item };
        usize last {};
        while (cursor.skip_space(), !cursor.end()) {
            last = cursor.position();
            cursor.read_components(""_str, true);
        }
        if (!item->is_empty() && matches_media(cut(item, {}, last), viewport.width))
            if (auto value = source_length(cut(item, last, size(item)), viewport))
                return *value;
    } while (list.take(','));
    return viewport.width;
}

struct Descriptors {
    Option<Scalar> width, density;
    bool height {};

    auto add(ref<str> token) -> bool {
        const auto end = size(token) - usize(1);
        const auto unit = byte(token, end);
        if (end == usize() || (unit != 'w' && unit != 'h' && unit != 'x'))
            return false;
        const auto number = cut(token, {}, end);
        if (unit == 'x') {
            if (width || height || density || byte(number, {}) == '+')
                return false;
            for (usize i {}; i < end; ++i) {
                const auto c = byte(number, i);
                if (c == '.' && !ascii::digit(byte(number, i + usize(1))))
                    return false;
                if (!ascii::digit(c) && c != '.' && c != '+' && c != '-' && c != 'e' && c != 'E')
                    return false;
            }
            auto value = rstd::from_str<f64>(number);
            if (!value || value->to_primitive() < 0)
                return false;
            density = Some(value->to_primitive());
            return true;
        }
        if (density || (unit == 'w' ? width.is_some() : height))
            return false;
        Scalar count {};
        for (auto c : number->as_bytes()) {
            if (!ascii::digit(c.to_primitive()))
                return false;
            count = count * 10 + (c.to_primitive() - '0');
        }
        if (count == 0)
            return false;
        if (unit == 'w')
            width = Some(Scalar(count));
        else
            height = true;
        return true;
    }
};

struct Candidate {
    ref<str> url { ""_str };
    Scalar density { 1 };
};

auto choose(ref<str> set, ref<str> fallback, ref<str> sizes, Size viewport, Scalar ratio) -> Candidate {
    Candidate best;
    bool implicit = true;
    Option<Scalar> slot;
    auto consider = [&](ref<str> url, Scalar density) {
        if (best.url->is_empty() || (best.density < ratio ? density > best.density : density >= ratio && density < best.density))
            best = { url, density };
    };
    usize i {};
    while (i < size(set)) {
        while (ascii::space(byte(set, i)) || byte(set, i) == ',')
            ++i;
        const auto start = i;
        // Commas in a URL, notably data:, only delimit candidates at the end of its token.
        while (i < size(set) && !ascii::space(byte(set, i)))
            ++i;
        auto end = i;
        while (end > start && byte(set, end - usize(1)) == ',')
            --end;
        if (end == start)
            break;
        Descriptors descriptors;
        bool valid = true;
        if (end == i) {
            while (i < size(set)) {
                while (ascii::space(byte(set, i)))
                    ++i;
                if (i == size(set))
                    break;
                if (byte(set, i) == ',') {
                    ++i;
                    break;
                }
                const auto first = i;
                bool parens = false;
                while (i < size(set)) {
                    const auto c = byte(set, i);
                    if (!parens && (ascii::space(c) || c == ','))
                        break;
                    if (c == '(' || c == ')')
                        parens = c == '(';
                    ++i;
                }
                if (!descriptors.add(cut(set, first, i)))
                    valid = false;
            }
        }
        if (!valid || (descriptors.height && !descriptors.width))
            continue;
        Scalar density = descriptors.density.unwrap_or(1.0);
        if (descriptors.width) {
            if (!slot)
                slot = Some(source_size(sizes, viewport));
            density = *slot > 0 ? *descriptors.width / *slot : f64::INFINITY_.to_primitive();
        }
        if (descriptors.width || density == 1)
            implicit = false;
        consider(cut(set, start, end), density);
    }
    if (implicit && !fallback->is_empty())
        consider(fallback, 1);
    return best;
}

auto supported_type(const Node &source, ImageTypeSupport supports) -> bool {
    auto type = source.attribute("type"_str);
    if (!type)
        return true;
    const auto token = type->trim_ascii();
    usize end {};
    while (end < size(token) && byte(token, end) != ';')
        ++end;
    auto mime = ascii::lowercase(cut(token, {}, end).trim_ascii());
    return supports ? supports(mime.as_str())
                    : among(mime.as_str(), { "image/png"_str, "image/jpeg"_str, "image/gif"_str, "image/webp"_str, "image/svg+xml"_str, "image/bmp"_str });
}

auto select(const Document &tree, NodeId id, Size viewport, Scalar ratio, ImageTypeSupport supports) -> Candidate {
    const auto &image = tree.node(id);
    const auto sizes = image.attribute("sizes"_str).unwrap_or(""_str);
    if (image.parent != no_node) {
        const auto &parent = tree.node(image.parent);
        if (parent.is_html() && parent.name.as_str() == "picture"_str)
            for (auto child : parent.children) {
                if (child == id)
                    break;
                const auto &source = tree.node(child);
                if (!source.is_html() || source.name.as_str() != "source"_str)
                    continue;
                const auto set = source.attribute("srcset"_str);
                if (!set || !matches_media(source.attribute("media"_str).unwrap_or(""_str), viewport.width) || !supported_type(source, supports))
                    continue;
                auto selected = choose(*set, ""_str, source.attribute("sizes"_str).unwrap_or(sizes), viewport, ratio);
                if (!selected.url->is_empty())
                    return selected;
            }
    }
    return choose(image.attribute("srcset"_str).unwrap_or(""_str), image.attribute("src"_str).unwrap_or(""_str), sizes, viewport, ratio);
}
}

auto HtmlDocument::select_image_source(NodeId id, Size viewport, Scalar pixel_ratio, ImageTypeSupport supports) -> bool {
    if (!tree.contains(id))
        return false;
    const auto &node = tree.node(id);
    if (node.is_svg_image()) {
        auto href = tree.unqualified_attribute(id, "href"_str);
        if (!href)
            href = tree.attribute_ns(id, namespace_uri(Namespace::XLink), "href"_str);
        auto selected = href.unwrap_or(""_str).trim_ascii();
        if (node.resource.as_str() == selected)
            return false;
        tree.set_resource(id, selected);
        return true;
    }
    if (!node.is_html() || node.name.as_str() != "img"_str)
        return false;
    const auto selected = select(tree, id, viewport, pixel_ratio > 0 ? pixel_ratio : 1, supports);
    if (node.resource.as_str() == selected.url && node.image_density == selected.density)
        return false;
    tree.set_resource(id, selected.url, selected.density);
    return true;
}
} // namespace veccss::html
