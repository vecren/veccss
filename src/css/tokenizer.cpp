module veccss;
import :css;
import :css.tokenizer;
import rstd.parse;

using namespace rstd::prelude;
using namespace rstd::literals;
using rstd::parse::consume_while;

namespace veccss::css {
namespace {
auto ident_char(unsigned char byte) -> bool {
    const auto ch = lower(byte);
    return byte >= 0x80 || byte == '_' || byte == '-' || digit(byte) || (ch >= 'a' && ch <= 'z');
}

auto hex_digit(unsigned char byte) -> int {
    if (digit(byte))
        return byte - '0';
    const auto ch = lower(byte);
    return ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1;
}

auto newline(unsigned char byte) -> bool { return byte == '\n' || byte == '\r' || byte == '\f'; }

auto contains_byte(ref<str> text, unsigned char byte) -> bool {
    for (const auto value : text->as_bytes())
        if (value == u8(byte))
            return true;
    return false;
}

auto closing_byte(unsigned char byte) -> unsigned char {
    switch (byte) {
    case '(':
        return ')';
    case '[':
        return ']';
    case '{':
        return '}';
    default:
        return 0;
    }
}
}

auto Tokenizer::skip_space() -> bool {
    return !consume_while(cursor_, [](u8 byte) {
                return space(byte.to_primitive());
            }).is_empty();
}

auto Tokenizer::starts_identifier() const -> bool {
    const usize offset(peek() == '-' ? 1 : 0);
    const auto byte = peek(offset);
    return (ident_char(byte) && !digit(byte)) || (byte == '\\' && !newline(peek(offset + usize(1))));
}

auto Tokenizer::consume_escape(String *output, bool in_string) -> bool {
    if (!take('\\') || end())
        return false;
    if (newline(peek())) {
        if (!in_string)
            return false;
        if (take('\r'))
            take('\n');
        else
            advance();
        return true;
    }
    if (hex_digit(peek()) >= 0) {
        char32_t code {};
        for (unsigned count {}; count < 6 && hex_digit(peek()) >= 0; ++count, advance())
            code = (code << 4) + char32_t(hex_digit(peek()));
        if (space(peek())) {
            if (take('\r'))
                take('\n');
            else
                advance();
        }
        if (output) {
            if (!code || (code >= 0xd800 && code <= 0xdfff) || code > 0x10ffff)
                code = U'\ufffd';
            output->push(code);
        }
    } else {
        const auto first = position();
        advance();
        consume_while(cursor_, [](u8 byte) {
            return (byte.to_primitive() & 0xc0) == 0x80;
        });
        if (output)
            output->push_str(view(first, position()));
    }
    return true;
}

auto Tokenizer::identifier() -> Option<String> {
    if (!starts_identifier())
        return None();
    String result;
    for (;;) {
        const auto bytes = consume_while(cursor_, [](u8 byte) {
            return ident_char(byte.to_primitive());
        });
        if (!bytes.is_empty())
            result.push_str(input_.text(bytes).unwrap());
        if (peek() != '\\')
            return Some(rstd::move(result));
        if (!consume_escape(&result, false))
            return None();
    }
}

auto Tokenizer::consume_string(String *output) -> bool {
    const auto quote = peek();
    if (quote != '\'' && quote != '"')
        return false;
    advance();
    while (!end()) {
        const auto bytes = consume_while(cursor_, [quote](u8 byte) {
            const auto ch = byte.to_primitive();
            return ch != '\\' && ch != quote && !newline(ch);
        });
        if (output && !bytes.is_empty())
            output->push_str(input_.text(bytes).unwrap());
        if (take(quote))
            return true;
        if (!consume_escape(output, true))
            return false;
    }
    return false;
}

auto Tokenizer::quoted() -> Option<String> {
    String result;
    if (!consume_string(&result))
        return None();
    return Some(rstd::move(result));
}

auto Tokenizer::url_body() -> Option<String> {
    skip_space();
    if (peek() == '\'' || peek() == '"')
        return quoted();
    String value;
    while (!end() && !space(peek()) && peek() != ')') {
        const auto first = position();
        while (!end() && !space(peek()) && peek() != ')' && peek() != '\\') {
            const auto byte = peek();
            if (byte == '\'' || byte == '"' || byte == '(' || byte < 0x20 || byte == 0x7f)
                return None();
            advance();
        }
        value.push_str(view(first, position()));
        if (peek() == '\\' && !consume_escape(&value, false))
            return None();
    }
    return Some(rstd::move(value));
}

auto Tokenizer::read_components(ref<str> stops, bool stop_space) -> ref<str> {
    const auto start = checkpoint();
    Vec<u8> closing;
    while (!end()) {
        const auto ch = peek();
        if (closing.is_empty()) {
            if (stop_space && space(ch))
                break;
            if (contains_byte(stops, ch))
                break;
        }
        if (ch == '\\') {
            consume_escape(nullptr, false);
        } else if (ch == '\'' || ch == '"') {
            consume_string(nullptr);
        } else {
            if (const auto close = closing_byte(ch))
                closing.push(u8(close));
            else if (!closing.is_empty() && closing[closing.len() - usize(1)] == u8(ch))
                closing.pop();
            advance();
        }
    }
    return input_.text(cursor_.span_from(start)).unwrap();
}

auto without_comments(ref<str> source) -> Option<String> {
    if (!source->contains("/*"_str))
        return None();
    Tokenizer input(source);
    String result;
    usize copied {};
    while (!input.end()) {
        const auto ch = input.peek();
        if (ch == '\\') {
            input.consume_escape(nullptr, false);
        } else if (ch == '\'' || ch == '"') {
            input.consume_string(nullptr);
        } else if (ch == '/' && input.peek(usize(1)) == '*') {
            result.push_str(input.view(copied, input.position()));
            result.push_ascii(' ');
            input.advance();
            input.advance();
            while (!input.end() && (input.peek() != '*' || input.peek(usize(1)) != '/'))
                input.advance();
            input.advance();
            input.advance();
            copied = input.position();
        } else {
            input.advance();
        }
    }
    if (copied == usize())
        return None();
    result.push_str(input.view(copied, source->len()));
    return Some(rstd::move(result));
}
}

namespace veccss {
template <class Unit>
static auto escaped_identifier(slice<Unit> identifier) -> Vec<Unit> {
    constexpr auto hex = "0123456789abcdef";
    Vec<Unit> result;
    result.reserve(identifier.len());
    for (usize i {}; i < identifier.len(); ++i) {
        const auto c = identifier[i].to_primitive();
        if (!c) {
            if constexpr (sizeof(Unit) == 1) {
                for (auto byte : "\ufffd"_str->as_bytes())
                    result.push(Unit(byte));
            } else {
                result.push(Unit(0xfffd));
            }
        } else if (c >= 0x80) {
            result.push(Unit(c));
        } else if (c <= 0x1f || c == 0x7f ||
                   (css::digit(c) && (i == usize() || (i == usize(1) && identifier[usize()] == Unit('-'))))) {
            result.push(Unit('\\'));
            if (c >= 16)
                result.push(Unit(hex[c >> 4]));
            result.push(Unit(hex[c & 15]));
            result.push(Unit(' '));
        } else {
            if (!css::ident_char(c) || (c == '-' && identifier.len() == usize(1)))
                result.push(Unit('\\'));
            result.push(Unit(c));
        }
    }
    return result;
}

auto serialize_identifier(slice<u16> identifier) -> Vec<u16> {
    return escaped_identifier(identifier);
}

auto css::serialize_identifier(ref<str> text) -> String {
    return String::from_utf8(escaped_identifier(text->as_bytes())).unwrap();
}
}
