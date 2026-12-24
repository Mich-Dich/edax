#pragma once

#include "edax/source.hpp"

#include <cstdint>
#include <iosfwd>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace edax {

enum class TokenKind : std::uint16_t {
#define EDAX_TOKEN(name, spelling) name,
#include "edax/token_kinds.def"
};

// The enumerator name, e.g. "kw_u32", "l_paren", "int_literal".
std::string_view token_kind_name(TokenKind kind);
// Human-facing spelling for messages, e.g. "u32", "(", "integer literal".
std::string_view token_kind_spelling(TokenKind kind);

bool is_keyword(TokenKind kind);
bool is_type_keyword(TokenKind kind);
// Looks up a keyword or built-in type name.
std::optional<TokenKind> keyword_kind(std::string_view word);

__extension__ typedef unsigned __int128 u128;

// What a literal token means, beyond its text
struct TokenLiteral {
    u128             int_value = 0;   // int_literal: value (suffix not applied, no range check)
    std::string_view suffix;          // int/float literal: "u32", "f64", ... or empty
    std::string      value;           // char/string/raw/format literal: decoded UTF-8 contents
};

// Kept small: a program that imports std has about 200 000 of them.
struct Token {
    TokenKind                     kind = TokenKind::eof;
    Span                          span;
    std::string_view              text;      // exact source text (lexeme)
    std::unique_ptr<TokenLiteral> literal;   // only for literals that need one

    Token() = default;
    Token(Token&&) noexcept            = default;
    Token& operator=(Token&&) noexcept = default;
    Token(const Token& o) : kind(o.kind), span(o.span), text(o.text), literal(o.literal ? std::make_unique<TokenLiteral>(*o.literal) : nullptr) {}
    Token& operator=(const Token& o) { return *this = Token(o); }

    [[nodiscard]] bool is(TokenKind k) const { return kind == k; }

    [[nodiscard]] u128             int_value() const { return literal ? literal->int_value : 0; }
    [[nodiscard]] std::string_view suffix() const { return literal ? literal->suffix : std::string_view(); }
    // Of a doc_comment: its text after "//".
    [[nodiscard]] std::string_view value() const {
        if (kind == TokenKind::doc_comment) return text.substr(2, text.size() - (text.ends_with('\r') ? 3 : 2));
        return literal ? std::string_view(literal->value) : std::string_view();
    }
};

std::ostream& operator<<(std::ostream& out, TokenKind kind);
std::string   to_string(u128 value);

} // namespace edax
