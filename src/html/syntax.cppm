module veccss:html.syntax;
import :model;
import rstd;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html::detail {
enum class TextMode {
    Data,
    Rcdata,
    RawText,
    PlainText,
};

inline auto size(ref<str> text) -> usize { return text->len(); }
inline auto byte(ref<str> text, usize offset) -> unsigned {
    return offset < size(text) ? text->as_bytes()[offset].to_primitive() : 0;
}
inline auto cut(ref<str> text, usize first, usize last) -> ref<str> {
    return text[Range<usize> { first, last }];
}

inline auto among(ref<str> name, initializer_list<ref<str>> values) -> bool {
    for (auto value : values)
        if (name == value)
            return true;
    return false;
}

auto text_mode(ref<str> name, bool scripting) -> TextMode;
auto is_void(ref<str> tag) -> bool;

auto position(const auto &list, NodeId id) -> usize {
    for (auto i = list.len(); i > usize();)
        if (list[--i] == id)
            return i;
    return list.len();
}
} // namespace veccss::html::detail
