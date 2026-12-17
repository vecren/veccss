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
    return !white(c) && c != '/' && c != '>';
}

auto name(ref<str> text) -> String {
    String result;
    auto chars = text->chars();
    while (auto c = chars.next()) {
        const auto value = c->to_primitive();
        result.push(char32_t(value ? lower(value) : 0xfffd));
    }
    return result;
}

struct Reference {
    char32_t first, second {};
};

struct Entity {
    ref<str> name;
    char32_t first, second {};
    bool legacy {};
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

constexpr auto max_name = [] {
    usize length {};
    for (const auto &entity : entities)
        if (entity.name->len() > length)
            length = entity.name->len();
    return length;
}();

auto entity_value(ref<str> name) -> const Entity * {
    unsigned first {}, end = sizeof(entities) / sizeof(*entities);
    while (first < end) {
        const auto middle = first + (end - first) / 2;
        const auto order = compare(name, entities[middle].name);
        if (order == 0)
            return &entities[middle];
        if (order < 0)
            end = middle;
        else
            first = middle + 1;
    }
    return nullptr;
}

auto numeric_reference(Cursor<u8> &cursor) -> Option<Reference> {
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
    if (number >= 0x80 && number <= 0x9f) {
        constexpr char32_t replacements[] {
            0x20ac, 0x0081, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
            0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008d, 0x017d, 0x008f,
            0x0090, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
            0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x009d, 0x017e, 0x0178,
        };
        number = replacements[number - 0x80];
    }
    (void)consume_literal(cursor, ";"_str);
    return Some(Reference { char32_t(number) });
}

auto character_reference(const TextInput &input, Cursor<u8> &cursor, bool attribute) -> Option<Reference> {
    if (peek(cursor) == '#')
        return numeric_reference(cursor);
    const auto first = cursor.position();
    usize length {};
    while (length < max_name && (letter(peek(cursor, length)) || digit(peek(cursor, length))))
        ++length;
    for (; length > usize(); --length) {
        const auto after = peek(cursor, length);
        if (attribute && (after == '=' || letter(after) || digit(after)))
            return None();
        const auto *entry = entity_value(input.text({ first, first + length }).unwrap());
        if (entry && (after == ';' || entry->legacy)) {
            (void)cursor.advance(length + usize(after == ';'));
            return Some(Reference { entry->first, entry->second });
        }
    }
    return None();
}

enum class DecodeMode { Text,
                        Rcdata,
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
                result.push_str(input.text({ copied, first }).unwrap());
                result.push(value->first);
                if (value->second)
                    result.push(value->second);
                copied = cursor.position();
            } else {
                cursor.rewind(after_ampersand);
            }
        } else if (c == 0 || c == '\r') {
            result.push_str(input.text({ copied, first }).unwrap());
            if (c != 0 || mode != DecodeMode::Text)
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
        return white(c) || c == '>';
    });
    return decode(input.text(span).unwrap(), DecodeMode::Attribute);
}
} // namespace

Tokenizer::Tokenizer(ref<str> input) : input_(text_input(input)), cursor_(input_) {
    (void)consume_literal(cursor_, "\uFEFF"_str);
}

void Tokenizer::enter_text(TextMode mode, ref<str> end_tag) {
    mode_ = mode;
    end_tag_ = mode == TextMode::PlainText ? String {} : String::make(end_tag);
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

auto Tokenizer::read_doctype() -> Token {
    (void)cursor_.advance(usize(9));
    skip_space(cursor_);
    auto span = consume_until(cursor_, [](u8 byte) { return white(byte.to_primitive()) || byte == u8('>'); });
    Token token { TokenKind::Doctype, name(input_.text(span).unwrap()) };
    skip_space(cursor_);
    auto identifier = [&](String &out) {
        skip_space(cursor_);
        const auto quote = peek(cursor_);
        if (quote != '\'' && quote != '"')
            return false;
        (void)cursor_.take();
        const auto text = consume_until(cursor_, [quote](u8 byte) {
            return byte.to_primitive() == quote || byte == u8('>');
        });
        out = decode(input_.text(text).unwrap(), DecodeMode::Raw);
        if (peek(cursor_) != quote)
            return false;
        (void)cursor_.take();
        return true;
    };
    const auto has_public = starts("public"_str, {}, true);
    if (has_public || starts("system"_str, {}, true)) {
        (void)cursor_.advance(usize(6));
        if (!has_public || identifier(token.public_id))
            (void)identifier(token.system_id);
    }
    (void)consume_until(cursor_, [](u8 byte) { return byte == u8('>'); });
    (void)cursor_.take();
    return token;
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
        if (cursor_.is_eof())
            break;
        if (consume_literal(cursor_, "/"_str))
            continue;
        const auto start = cursor_.checkpoint();
        (void)cursor_.take();
        (void)consume_while(cursor_, [](u8 c) { return name_byte(c) && c != u8('='); });
        auto attribute = name(input_.text(cursor_.span_from(start)).unwrap());
        skip_space(cursor_);
        auto value = consume_literal(cursor_, "="_str) ? read_value(input_, cursor_) : String {};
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
    // EOF while a tag is open discards the incomplete token.
    return Ok(Some(Token { TokenKind::Eof }));
}

auto Tokenizer::read_text() -> Token {
    const auto start = cursor_.checkpoint();
    auto decoding = DecodeMode::Raw;
    if (mode_ == TextMode::Data) {
        decoding = DecodeMode::Text;
        (void)cursor_.take();
        (void)consume_until(cursor_, [](u8 byte) { return byte == u8('<'); });
    } else if (end_tag_.as_str() == "script"_str) {
        enum class Escape { None, Single, Double };
        auto escape = Escape::None;
        while (!cursor_.is_eof()) {
            if (at_text_end()) {
                if (escape != Escape::Double)
                    break;
                escape = Escape::Single;
            } else if (escape == Escape::None && starts("<!--"_str)) {
                escape = Escape::Single;
            } else if (escape != Escape::None && starts("-->"_str)) {
                escape = Escape::None;
            } else if (escape == Escape::Single && starts("<script"_str, {}, true)) {
                const auto delimiter = peek(cursor_, usize(7));
                if (white(delimiter) || delimiter == '/' || delimiter == '>')
                    escape = Escape::Double;
            }
            (void)cursor_.take();
        }
    } else {
        if (mode_ == TextMode::Rcdata)
            decoding = DecodeMode::Rcdata;
        while (!cursor_.is_eof() && !at_text_end())
            (void)cursor_.take();
    }
    const auto content = input_.text(cursor_.span_from(start)).unwrap();
    return { TokenKind::Text, decode(content, decoding) };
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
            if (following == '!' && starts("<!doctype"_str, {}, true))
                return Ok(read_doctype());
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
