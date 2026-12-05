module veccss;
import :html.tokenizer;
import rstd.parse;

using namespace rstd::prelude;
using namespace rstd::literals;
using namespace rstd::parse;

namespace veccss::html::detail {
namespace {
constexpr usize max_attributes { 1024 };

auto peek(const Cursor<u8> &cursor, usize ahead = {}) -> unsigned {
    auto value = cursor.peek(ahead);
    return value ? value->get().to_primitive() : 256;
}

auto white(unsigned c) -> bool { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
auto lower(unsigned c) -> unsigned { return c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c; }
auto letter(unsigned c) -> bool { return lower(c) >= 'a' && lower(c) <= 'z'; }
auto digit(unsigned c) -> bool { return c >= '0' && c <= '9'; }
auto name_byte(u8 byte) -> bool {
    const auto c = byte.to_primitive();
    return letter(c) || digit(c) || c == '-' || c == ':' || c == '_' || c == '.';
}

auto name(ref<str> text) -> String {
    String result;
    for (auto byte : text->as_bytes())
        result.push_ascii(char(lower(byte.to_primitive())));
    return result;
}

struct Entity {
    ref<str> name;
    char32_t value;
};
constexpr Entity entities[] {
#include "entities.inc"
};

auto compare(ref<str> a, ref<str> b) -> int {
    const auto left = a->as_bytes(), right = b->as_bytes();
    for (usize i {}; i < left.len() && i < right.len(); ++i) {
        if (left[i] != right[i])
            return left[i] < right[i] ? -1 : 1;
    }
    return left.len() < right.len() ? -1 : left.len() > right.len() ? 1
                                                                    : 0;
}

auto entity_value(ref<str> name) -> Option<char32_t> {
    unsigned first {}, end = sizeof(entities) / sizeof(*entities);
    while (first < end) {
        const auto middle = first + (end - first) / 2;
        const auto order = compare(name, entities[middle].name);
        if (order == 0)
            return Some(char32_t(entities[middle].value));
        if (order < 0)
            end = middle;
        else
            first = middle + 1;
    }
    return None();
}

auto numeric_reference(Cursor<u8> &cursor) -> Option<char32_t> {
    (void)cursor.take();
    const bool hex = lower(peek(cursor)) == 'x';
    if (hex)
        (void)cursor.take();
    const auto base = hex ? 16u : 10u;
    const auto first = cursor.position();
    unsigned number {};
    for (;;) {
        const auto c = lower(peek(cursor));
        const auto value = digit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                                                     : 16;
        if (value >= base)
            break;
        number = number <= 0x10ffff ? number * base + value : 0x110000;
        (void)cursor.take();
    }
    if (cursor.position() == first)
        return None();
    if (!number || number > 0x10ffff || (number >= 0xd800 && number <= 0xdfff))
        number = 0xfffd;
    return Some(char32_t(number));
}

auto character_reference(const TextInput &input, Cursor<u8> &cursor, bool attribute) -> Option<char32_t> {
    if (peek(cursor) == '#')
        return numeric_reference(cursor);
    const auto span = consume_while(cursor, [](u8 byte) {
        const auto c = byte.to_primitive();
        return letter(c) || digit(c);
    });
    if (span.is_empty() || (attribute && peek(cursor) == '='))
        return None();
    return entity_value(input.text(span).unwrap());
}

enum class DecodeMode { Text,
                        Attribute,
                        Raw };

auto decode(ref<str> text, DecodeMode mode = DecodeMode::Text) -> String {
    const auto input = text_input(text);
    Cursor<u8> cursor(input);
    String result;
    usize copied {};
    while (auto byte = cursor.take()) {
        const auto first = cursor.position() - usize(1);
        const auto c = byte->get().to_primitive();
        if (c == '&' && mode != DecodeMode::Raw) {
            const auto after_ampersand = cursor.checkpoint();
            if (auto value = character_reference(input, cursor, mode == DecodeMode::Attribute)) {
                (void)consume_literal(cursor, ";"_str);
                result.push_str(input.text({ copied, first }).unwrap());
                result.push(*value);
                copied = cursor.position();
            } else {
                cursor.rewind(after_ampersand);
            }
        } else if (c == 0 || c == '\r') {
            result.push_str(input.text({ copied, first }).unwrap());
            result.push(c == 0 ? char32_t(0xfffd) : char32_t('\n'));
            if (c == '\r')
                (void)consume_literal(cursor, "\n"_str);
            copied = cursor.position();
        }
    }
    result.push_str(input.text({ copied, input.len() }).unwrap());
    return result;
}

void skip_space(Cursor<u8> &cursor) {
    (void)consume_while(cursor, [](u8 byte) {
        return white(byte.to_primitive());
    });
}

auto read_value(const TextInput &input, Cursor<u8> &cursor) -> String {
    skip_space(cursor);
    const auto quote = peek(cursor);
    if (quote == '\'' || quote == '"') {
        (void)cursor.take();
        const auto span = consume_until(cursor, [quote](u8 byte) {
            return byte.to_primitive() == quote;
        });
        (void)cursor.take();
        return decode(input.text(span).unwrap(), DecodeMode::Attribute);
    }
    const auto span = consume_until(cursor, [](u8 byte) {
        const auto c = byte.to_primitive();
        return white(c) || c == '>' || c == '<';
    });
    return decode(input.text(span).unwrap(), DecodeMode::Attribute);
}
} // namespace

Tokenizer::Tokenizer(ref<str> input) : input_(text_input(input)), cursor_(input_) {
    (void)consume_literal(cursor_, "\uFEFF"_str);
}

void Tokenizer::enter_text(TextMode mode, ref<str> end_tag) {
    mode_ = mode;
    end_tag_ = String::make(end_tag);
}

auto Tokenizer::starts(ref<str> value, usize offset, bool ignore_case) const -> bool {
    if (offset > cursor_.remaining() || value->len() > cursor_.remaining() - offset)
        return false;
    for (auto byte : value->as_bytes()) {
        const auto actual = peek(cursor_, offset++), expected = unsigned(byte.to_primitive());
        if (actual != expected && (!ignore_case || lower(actual) != lower(expected)))
            return false;
    }
    return true;
}

auto Tokenizer::at_text_end() const -> bool {
    if (end_tag_.is_empty() || !starts("</"_str) || !starts(end_tag_.as_str(), usize(2), true))
        return false;
    const auto trailing = peek(cursor_, usize(2) + end_tag_.len());
    return white(trailing) || trailing == '>' || trailing == '/';
}

void Tokenizer::skip_declaration() {
    if (consume_literal(cursor_, "<!--"_str)) {
        while (!cursor_.is_eof() && !consume_literal(cursor_, "-->"_str))
            (void)cursor_.take();
        return;
    }
    (void)cursor_.advance(usize(2));
    unsigned quote {}, subset {};
    while (auto byte = cursor_.take()) {
        const auto c = byte->get().to_primitive();
        if (quote) {
            if (c == quote)
                quote = 0;
        } else if (c == '\'' || c == '"') {
            quote = c;
        } else if (c == '[') {
            ++subset;
        } else if (c == ']' && subset) {
            --subset;
        } else if (c == '>' && !subset) {
            return;
        }
    }
}

auto Tokenizer::read_tag() -> Result<Option<Token>, Error> {
    const auto first = cursor_.checkpoint();
    (void)cursor_.take();
    const bool closing = consume_literal(cursor_, "/"_str).is_some();
    if (!letter(peek(cursor_))) {
        cursor_.rewind(first);
        return Ok(None<Token>());
    }
    const auto tag_name = consume_while(cursor_, name_byte);
    Token token { closing ? TokenKind::EndTag : TokenKind::StartTag, name(input_.text(tag_name).unwrap()) };
    usize attribute_count {};
    while (!cursor_.is_eof()) {
        skip_space(cursor_);
        if (consume_literal(cursor_, ">"_str))
            return Ok(Some(rstd::move(token)));
        if (peek(cursor_) == '<' || cursor_.is_eof())
            break;
        const auto attribute_name = consume_while(cursor_, name_byte);
        if (attribute_name.is_empty()) {
            (void)cursor_.take();
            continue;
        }
        auto attribute = name(input_.text(attribute_name).unwrap());
        skip_space(cursor_);
        auto value = consume_literal(cursor_, "="_str) ? read_value(input_, cursor_) : attribute.clone();
        if (closing)
            continue;
        if (++attribute_count > max_attributes)
            return Err(Error::Limit);
        bool duplicate {};
        for (const auto &entry : token.attributes) {
            if (entry.name == attribute) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
            token.attributes.push({ rstd::move(attribute), rstd::move(value) });
    }
    cursor_.rewind(first);
    return Ok(None<Token>());
}

auto Tokenizer::read_text() -> Token {
    const auto start = cursor_.checkpoint();
    (void)cursor_.take();
    if (mode_ == TextMode::Data) {
        (void)consume_until(cursor_, [](u8 byte) {
            return byte == u8('<');
        });
    } else {
        while (!cursor_.is_eof() && !at_text_end())
            (void)cursor_.take();
    }
    const auto content = input_.text(cursor_.span_from(start)).unwrap();
    return { TokenKind::Text, decode(content, mode_ == TextMode::RawText ? DecodeMode::Raw : DecodeMode::Text) };
}

auto Tokenizer::next() -> Result<Token, Error> {
    while (!cursor_.is_eof()) {
        if (mode_ != TextMode::Data) {
            if (!at_text_end())
                return Ok(read_text());
            auto tag = read_tag();
            if (tag.is_err())
                return Err(tag.unwrap_err());
            if (tag->is_some()) {
                mode_ = TextMode::Data;
                return Ok(rstd::move(tag).unwrap().unwrap());
            }
            return Ok(read_text());
        }
        if (peek(cursor_) == '<') {
            const auto following = peek(cursor_, usize(1));
            if (following == '!' || following == '?') {
                skip_declaration();
                continue;
            }
            auto tag = read_tag();
            if (tag.is_err())
                return Err(tag.unwrap_err());
            if (tag->is_some())
                return Ok(rstd::move(tag).unwrap().unwrap());
        }
        return Ok(read_text());
    }
    return Ok(Token { TokenKind::Eof });
}
} // namespace veccss::html::detail
