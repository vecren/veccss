module veccss;
import :html.syntax;
import rstd;

using namespace rstd::prelude;
using namespace rstd::literals;

namespace veccss::html::detail {
auto text_mode(ref<str> name, bool scripting) -> TextMode {
    if (name == "plaintext"_str)
        return TextMode::PlainText;
    if (name == "title"_str || name == "textarea"_str)
        return TextMode::Rcdata;
    if ((scripting && name == "noscript"_str) ||
        among(name, { "style"_str, "script"_str, "xmp"_str, "iframe"_str, "noembed"_str, "noframes"_str }))
        return TextMode::RawText;
    return TextMode::Data;
}

auto is_void(ref<str> tag) -> bool {
    return among(tag, { "area"_str, "base"_str, "basefont"_str, "bgsound"_str, "br"_str, "col"_str, "embed"_str, "frame"_str, "hr"_str, "img"_str, "input"_str, "keygen"_str, "link"_str, "meta"_str, "param"_str, "source"_str, "track"_str, "wbr"_str });
}
} // namespace veccss::html::detail
