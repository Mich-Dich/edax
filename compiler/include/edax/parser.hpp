#pragma once
// Parser: tokens -> AST (spec 01-19 syntax).
//
// Recursive descent for declarations and statements, precedence climbing for expressions
// (spec 16). On a syntax error the parser reports one diagnostic, skips to a synchronization
// point (end of statement / declaration / closing delimiter) and continues, so one run reports
// independent errors without cascades.

#include "edax/ast.hpp"
#include "edax/diagnostics.hpp"
#include "edax/token.hpp"

#include <vector>

namespace edax {

// Parses a whole file. `tokens` must end with eof (as produced by tokenize()).
ast::File parse(const SourceFile& file, FileId id, const std::vector<Token>& tokens,
                DiagnosticEngine& diags);

// Parses a whole file of the copy of a template (spec 14) whose class and struct methods that can
// wait for their first use (ast::body_on_demand) keep only the span of their body. `tokens`
// were parsed before without errors.
ast::File parse_deferring_bodies(const SourceFile& file, FileId id, const std::vector<Token>& tokens, DiagnosticEngine& diags);

// Parses a file of the standard library: its functions and methods that can wait for their first
// use (ast::body_on_demand, and no annotations) keep the span of their body and an empty one.
ast::File parse_library(const SourceFile& file, FileId id, const std::vector<Token>& tokens, DiagnosticEngine& diags);

// Parses a function body, `{ ... }`: one that parse_deferring_bodies or parse_library skipped.
ast::BlockPtr parse_body(const SourceFile& file, FileId id, const std::vector<Token>& tokens, DiagnosticEngine& diags);

// Parses a single expression (unit tests). Reports an error if tokens remain.
ast::ExprPtr parse_expression(const SourceFile& file, FileId id, const std::vector<Token>& tokens,
                              DiagnosticEngine& diags);

} // namespace edax
