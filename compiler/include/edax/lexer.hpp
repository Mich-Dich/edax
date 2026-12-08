#pragma once
// Lexer: turns one SourceFile into tokens (spec 01-lexical).
//
// The lexer never stops at an error. It reports the problem, produces a TokenKind::error token
// (or a best-effort literal) and carries on, so one run shows every lexical error in a file.

#include "edax/diagnostics.hpp"
#include "edax/source.hpp"
#include "edax/token.hpp"

#include <string>
#include <vector>

namespace edax {

class Lexer {
public:
    Lexer(const SourceFile& file, FileId id, DiagnosticEngine& diags);
    // Lexes only the bytes [begin, end) of the file; spans stay absolute (f-string holes).
    Lexer(const SourceFile& file, FileId id, DiagnosticEngine& diags, std::size_t begin, std::size_t end);

    // Next token. After the end of input it keeps returning `eof`. A `"..."` right after an f-string piece
    // (only whitespace and comments between) is lexed as an f-string piece too: the parser joins adjacent
    // string literals, and the `f` of the first piece covers them all.
    Token next();

    // All tokens up to and including `eof`.
    std::vector<Token> tokenize();

private:
    [[nodiscard]] bool at_end(std::size_t ahead = 0) const;
    [[nodiscard]] char peek(std::size_t ahead = 0) const;
    [[nodiscard]] Span span(std::size_t begin, std::size_t end) const;
    [[nodiscard]] Token make(TokenKind kind, std::size_t begin) const;

    // Skips whitespace and non-doc comments. Returns a doc_comment token if it meets one.
    bool  skip_trivia(Token& doc_comment);
    void  skip_block_comment();
    void  check_utf8_at_cursor();

    Token next_token();
    Token lex_identifier(std::size_t begin);
    Token lex_number(std::size_t begin);
    Token lex_char(std::size_t begin);
    Token lex_string(std::size_t begin, TokenKind kind);
    Token lex_punctuation(std::size_t begin);
    Token lex_invalid(std::size_t begin);

    // Reads one escape sequence (cursor on the backslash), appending the decoded value to `out`.
    void lex_escape(std::string& out);

    const SourceFile& file_;
    FileId            id_;
    std::string_view  text_;
    DiagnosticEngine& diags_;
    std::size_t       pos_ = 0;
    // the kind of the last token returned (doc comments aside): a plain string after an f-string continues it
    TokenKind         last_kind_ = TokenKind::eof;
};

// Convenience: lex a whole file.
std::vector<Token> tokenize(const SourceFile& file, FileId id, DiagnosticEngine& diags);
std::vector<Token> tokenize_range(const SourceFile& file, FileId id, DiagnosticEngine& diags, std::size_t begin,
                                  std::size_t end);

} // namespace edax
