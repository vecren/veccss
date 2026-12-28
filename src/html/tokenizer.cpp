module veccss;
import :html.tokenizer;
import :html.syntax;
import :ascii;
import rstd;
import rstd.parse.cursor;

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

auto letter(unsigned c) -> bool { return ascii::lower(c) >= 'a' && ascii::lower(c) <= 'z'; }
auto name_byte(u8 byte) -> bool {
    const auto c = byte.to_primitive();
    return !ascii::space(c) && c != '/' && c != '>';
}

auto name(ref<str> text) -> String {
    String result;
    auto chars = text->chars();
    while (auto c = chars.next()) {
        const auto value = c->to_primitive();
        result.push(char32_t(value ? ascii::lower(value) : 0xfffd));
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
    const bool hex = ascii::lower(peek(cursor)) == 'x';
    if (hex)
        (void)cursor.take();
    const auto base = hex ? 16u : 10u;
    const auto first = cursor.position();
    unsigned number {};
    for (;;) {
        const auto c = ascii::lower(peek(cursor));
        const auto value = ascii::digit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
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
            0x20ac,
            0x0081,
            0x201a,
            0x0192,
            0x201e,
            0x2026,
            0x2020,
            0x2021,
            0x02c6,
            0x2030,
            0x0160,
            0x2039,
            0x0152,
            0x008d,
            0x017d,
            0x008f,
            0x0090,
            0x2018,
            0x2019,
            0x201c,
            0x201d,
            0x2022,
            0x2013,
            0x2014,
            0x02dc,
            0x2122,
            0x0161,
            0x203a,
            0x0153,
            0x009d,
            0x017e,
            0x0178,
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
    while (length < max_name && (letter(peek(cursor, length)) || ascii::digit(peek(cursor, length))))
        ++length;
    for (; length > usize(); --length) {
        const auto after = peek(cursor, length);
        if (attribute && (after == '=' || letter(after) || ascii::digit(after)))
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
                        Cdata,
                        Foreign,
                        ForeignCdata,
                        Raw };

auto decode(ref<str> text, DecodeMode mode = DecodeMode::Text) -> String {
    const auto input = text_input(text);
    Cursor<u8> cursor(input);
    String result;
    usize copied {};
    while (auto byte = cursor.take()) {
        const auto first = cursor.position() - usize(1);
        const auto c = byte->get().to_primitive();
        if (c == '&' && mode != DecodeMode::Raw && mode != DecodeMode::Cdata && mode != DecodeMode::ForeignCdata) {
            auto reference = attempt(cursor);
            if (auto value = character_reference(input, cursor, mode == DecodeMode::Attribute)) {
                result.push_str(input.text({ copied, first }).unwrap());
                result.push(value->first);
                if (value->second)
                    result.push(value->second);
                copied = cursor.position();
                reference.commit();
            }
        } else if (c == '\r' || (c == 0 && mode != DecodeMode::Foreign && mode != DecodeMode::ForeignCdata)) {
            result.push_str(input.text({ copied, first }).unwrap());
            if (c != 0 || (mode != DecodeMode::Text && mode != DecodeMode::Cdata))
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
        return ascii::space(byte.to_primitive());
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
        return ascii::space(c) || c == '>';
    });
    return decode(input.text(span).unwrap(), DecodeMode::Attribute);
}
} // namespace

Tokenizer::Tokenizer(ref<str> input, bool skip_bom) : input_(text_input(input)), cursor_(input_) {
    if (skip_bom)
        (void)consume_literal(cursor_, "\uFEFF"_str);
}

#if LITO_FEAT_HTML5
Tokenizer::Tokenizer(ref<str> input, Context state, bool final)
    : input_(text_input(input)), cursor_(input_), mode_(state.mode), end_tag_(rstd::move(state.end_tag)), final_(final) {}
#endif

void Tokenizer::enter_text(TextMode mode, ref<str> end_tag) {
#if LITO_FEAT_HTML5
    if (end_tag == "script"_str)
        script_start_ = Some(cursor_.position());
#endif
    mode_ = mode;
    end_tag_ = mode == TextMode::PlainText ? String {} : String::make(end_tag);
}

auto Tokenizer::starts_ignoring_case(ref<str> value, usize offset) const -> bool {
    if (offset > cursor_.remaining() || value->len() > cursor_.remaining() - offset)
        return false;
    for (auto byte : value->as_bytes()) {
        const auto actual = peek(cursor_, offset++), expected = unsigned(byte.to_primitive());
        if (ascii::lower(actual) != ascii::lower(expected))
            return false;
    }
    return true;
}

auto Tokenizer::at_text_end() const -> bool {
    if (end_tag_.is_empty() || !starts_with(cursor_, "</"_str) || !starts_ignoring_case(end_tag_.as_str(), usize(2)))
        return false;
    const auto trailing = peek(cursor_, usize(2) + end_tag_.len());
    return ascii::space(trailing) || trailing == '>' || trailing == '/';
}

auto Tokenizer::read_doctype() -> Token {
    (void)cursor_.advance(usize(9));
    skip_space(cursor_);
    auto span = consume_until(cursor_, [](u8 byte) {
        return ascii::space(byte.to_primitive()) || byte == u8('>');
    });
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
    const auto has_public = starts_ignoring_case("public"_str);
    if (has_public || starts_ignoring_case("system"_str)) {
        (void)cursor_.advance(usize(6));
        if (has_public && !identifier(token.public_id)) {
            token.force_quirks = true;
        } else {
            skip_space(cursor_);
            if (!has_public || peek(cursor_) != '>')
                token.force_quirks = !identifier(token.system_id);
        }
    } else if (peek(cursor_) != '>') {
        token.force_quirks = true;
    }
    (void)consume_until(cursor_, [](u8 byte) {
        return byte == u8('>');
    });
    if (cursor_.is_eof() && !final_)
        return { TokenKind::Boundary };
    if (cursor_.is_eof())
        token.force_quirks = true;
    (void)cursor_.take();
    return token;
}

auto Tokenizer::read_bogus_comment() -> Token {
    const auto data = consume_until(cursor_, [](u8 byte) {
        return byte == u8('>');
    });
    if (cursor_.is_eof() && !final_)
        return { TokenKind::Boundary };
    (void)cursor_.take();
    return { TokenKind::Comment, decode(input_.text(data).unwrap(), DecodeMode::Raw) };
}

auto Tokenizer::read_comment() -> Token {
    if (consume_literal(cursor_, ">"_str) || consume_literal(cursor_, "->"_str))
        return { TokenKind::Comment };
    const auto start = cursor_.checkpoint();
    while (!cursor_.is_eof() && !starts_with(cursor_, "-->"_str) && !starts_with(cursor_, "--!>"_str))
        (void)cursor_.take();
    auto data = input_.text(cursor_.span_from(start)).unwrap();
    if (cursor_.is_eof()) {
        if (!final_)
            return { TokenKind::Boundary };
        for (auto pending : { "--!"_str, "--"_str, "-"_str })
            if (auto text = data->strip_suffix(pending)) {
                data = *text;
                break;
            }
    } else {
        (void)cursor_.advance(usize(starts_with(cursor_, "-->"_str) ? 3 : 4));
    }
    return { TokenKind::Comment, decode(data, DecodeMode::Raw) };
}

auto Tokenizer::read_processing_instruction() -> Token {
    const auto start = cursor_.checkpoint();
    (void)cursor_.take();
    auto bogus = [&] {
        cursor_.rewind(start);
        return read_bogus_comment();
    };
    if (cursor_.is_eof())
        return { TokenKind::Eof };
    if (peek(cursor_) != '_' && !letter(peek(cursor_)))
        return bogus();
    const auto target = consume_while(cursor_, [](u8 byte) {
        const auto c = byte.to_primitive();
        return c == '-' || c == '_' || letter(c) || ascii::digit(c);
    });
    if (cursor_.is_eof())
        return { TokenKind::Eof };
    const auto delimiter = peek(cursor_);
    if (!ascii::space(delimiter) && delimiter != '>' && delimiter != '?')
        return bogus();
    const auto raw_name = input_.text(target).unwrap();
    const auto normalized = name(raw_name);
    if (normalized.as_str() == "xml"_str || normalized.as_str() == "xml-stylesheet"_str)
        return bogus();
    skip_space(cursor_);
    const auto span = consume_until(cursor_, [](u8 byte) {
        return byte == u8('>');
    });
    if (cursor_.is_eof())
        return { TokenKind::Eof };
    (void)cursor_.take();
    const auto data = input_.text(span).unwrap();
    Token token { TokenKind::ProcessingInstruction, decode(data->strip_suffix("?"_str).unwrap_or(data), DecodeMode::Raw) };
    token.target = String::make(raw_name);
    return token;
}

auto Tokenizer::read_cdata(bool replace_null) -> Token {
    const auto start = cursor_.checkpoint();
    while (!cursor_.is_eof() && !starts_with(cursor_, "]]>"_str))
        (void)cursor_.take();
    const auto data = input_.text(cursor_.span_from(start)).unwrap();
    if (cursor_.is_eof() && !final_)
        return { TokenKind::Boundary };
    (void)consume_literal(cursor_, "]]>"_str);
    return { TokenKind::Text, decode(data, replace_null ? DecodeMode::ForeignCdata : DecodeMode::Cdata) };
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
        if (consume_literal(cursor_, "/"_str)) {
            if (consume_literal(cursor_, ">"_str)) {
                token.self_closing = true;
                return Ok(Some(rstd::move(token)));
            }
            continue;
        }
        const auto start = cursor_.checkpoint();
        (void)cursor_.take();
        (void)consume_while(cursor_, [](u8 c) {
            return name_byte(c) && c != u8('=');
        });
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

auto Tokenizer::read_text(bool foreign) -> Token {
    const auto start = cursor_.checkpoint();
    auto decoding = DecodeMode::Raw;
    if (mode_ == TextMode::Data) {
        decoding = foreign ? DecodeMode::Foreign : DecodeMode::Text;
        (void)cursor_.take();
        (void)consume_until(cursor_, [](u8 byte) {
            return byte == u8('<');
        });
    } else if (end_tag_.as_str() == "script"_str) {
        enum class Escape { None,
                            Single,
                            Double };
        auto escape = Escape::None;
        while (!cursor_.is_eof()) {
            if (at_text_end()) {
                if (escape != Escape::Double)
                    break;
                escape = Escape::Single;
            } else if (escape == Escape::None && starts_with(cursor_, "<!--"_str)) {
                escape = Escape::Single;
            } else if (escape != Escape::None && starts_with(cursor_, "-->"_str)) {
                escape = Escape::None;
            } else if (escape == Escape::Single && starts_ignoring_case("<script"_str)) {
                const auto delimiter = peek(cursor_, usize(7));
                if (ascii::space(delimiter) || delimiter == '/' || delimiter == '>')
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
    if (!final_ && cursor_.is_eof()) {
        // Keep a possible closing tag or script escape sequence until its token is complete.
        if (mode_ == TextMode::RawText || mode_ == TextMode::Rcdata)
            return { TokenKind::Boundary };
        const auto span = cursor_.span_from(start);
        const auto data = input_.text(span).unwrap();
        auto count = data.len();
        if (data.ends_with("\r"_str))
            --count;
        else if (mode_ == TextMode::Data) {
            auto i = count;
            while (i > usize()) {
                const auto c = data[i - usize(1)].to_primitive();
                if (c == '&') {
                    count = i - usize(1);
                    break;
                }
                if (!letter(c) && !ascii::digit(c) && c != '#')
                    break;
                --i;
            }
        }
        if (count == usize())
            return { TokenKind::Boundary };
        cursor_.rewind(start);
        (void)cursor_.advance(count);
    }
    const auto content = input_.text(cursor_.span_from(start)).unwrap();
    return { TokenKind::Text, decode(content, decoding) };
}

auto Tokenizer::next(ForeignMode mode) -> Result<Token, Error> {
    if (final_)
        return read_next(mode);
    auto trial = attempt(cursor_);
    auto next = read_next(mode);
    if (next && (next->kind == TokenKind::Boundary || next->kind == TokenKind::Eof))
        return Ok(Token { TokenKind::Boundary });
    trial.commit();
    return next;
}

auto Tokenizer::read_next(ForeignMode mode) -> Result<Token, Error> {
    while (!cursor_.is_eof()) {
        if (mode_ != TextMode::Data) {
            if (!at_text_end())
                return Ok(read_text());
            auto tag = read_tag();
            if (tag.is_err())
                return Err(tag.unwrap_err());
            if (tag->is_some()) {
                if (!final_ && (**tag).kind == TokenKind::Eof)
                    return Ok(Token { TokenKind::Boundary });
                mode_ = TextMode::Data;
                return Ok(rstd::move(tag).unwrap().unwrap());
            }
            return Ok(read_text());
        }
        if (peek(cursor_) == '<') {
            const auto following = peek(cursor_, usize(1));
            if (!final_ && (cursor_.remaining() == usize(1) ||
                            (following == '/' && cursor_.remaining() == usize(2))))
                return Ok(Token { TokenKind::Boundary });
            if (following == '!' && starts_ignoring_case("<!doctype"_str))
                return Ok(read_doctype());
            if (following == '!') {
                (void)cursor_.advance(usize(2));
                if (consume_literal(cursor_, "--"_str))
                    return Ok(read_comment());
                if (mode != ForeignMode::Html && consume_literal(cursor_, "[CDATA["_str))
                    return Ok(read_cdata(mode == ForeignMode::Foreign));
                return Ok(read_bogus_comment());
            }
            if (following == '?') {
                (void)cursor_.take();
                return Ok(read_processing_instruction());
            }
            if (following == '/' && cursor_.remaining() > usize(2) && !letter(peek(cursor_, usize(2)))) {
                (void)cursor_.advance(usize(2));
                if (consume_literal(cursor_, ">"_str))
                    continue;
                return Ok(read_bogus_comment());
            }
            auto tag = read_tag();
            if (tag.is_err())
                return Err(tag.unwrap_err());
            if (tag->is_some())
                return Ok(rstd::move(tag).unwrap().unwrap());
        }
        return Ok(read_text(mode == ForeignMode::Foreign));
    }
    return Ok(Token { TokenKind::Eof });
}
} // namespace veccss::html::detail
