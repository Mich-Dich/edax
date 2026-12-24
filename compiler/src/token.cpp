#include "edax/token.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <ostream>

namespace edax {

namespace {

struct KindInfo {
    std::string_view name;
    std::string_view spelling;
    bool             keyword;
    bool             type_keyword;
};

constexpr std::array kind_table = {
#define EDAX_TOKEN(name, spelling) KindInfo{#name, spelling, false, false},
#define EDAX_KEYWORD(word) KindInfo{"kw_" #word, #word, true, false},
#define EDAX_TYPE_KEYWORD(word) KindInfo{"kw_" #word, #word, true, true},
#include "edax/token_kinds.def"
};

const KindInfo& info(TokenKind kind) { return kind_table.at(static_cast<std::size_t>(kind)); }

} // namespace

std::string_view token_kind_name(TokenKind kind) { return info(kind).name; }
std::string_view token_kind_spelling(TokenKind kind) { return info(kind).spelling; }
bool             is_keyword(TokenKind kind) { return info(kind).keyword; }
bool             is_type_keyword(TokenKind kind) { return info(kind).type_keyword; }

namespace {

// The keywords by length and first and last letter, chained where several share those
constexpr std::size_t keyword_slot(std::string_view word) {
    auto letter = [](char c) { return static_cast<std::size_t>(static_cast<unsigned char>(c)); };
    return (word.size() * 29 + letter(word.front()) * 7 + letter(word.back())) % 512;
}
struct KeywordTable {
    std::array<std::uint8_t, 512>               first{};   // index + 1 in kind_table; 0: none
    std::array<std::uint8_t, kind_table.size()> next{};
    std::size_t                                 longest = 0;
};
constexpr KeywordTable keyword_table = [] {
    static_assert(kind_table.size() < 255);
    KeywordTable t;
    for (std::size_t i = 0; i < kind_table.size(); ++i) {
        if (!kind_table[i].keyword) continue;
        std::size_t slot = keyword_slot(kind_table[i].spelling);
        t.next[i]        = t.first[slot];
        t.first[slot]    = static_cast<std::uint8_t>(i + 1);
        t.longest        = std::max(t.longest, kind_table[i].spelling.size());
    }
    return t;
}();

} // namespace

std::optional<TokenKind> keyword_kind(std::string_view word) {
    if (word.empty() || word.size() > keyword_table.longest) return std::nullopt;
    for (std::size_t i = keyword_table.first[keyword_slot(word)]; i != 0; i = keyword_table.next[i - 1]) {
        if (kind_table[i - 1].spelling == word) return static_cast<TokenKind>(i - 1);
    }
    return std::nullopt;
}

std::ostream& operator<<(std::ostream& out, TokenKind kind) { return out << token_kind_name(kind); }

std::string to_string(u128 value) {
    if (value == 0) {
        return "0";
    }
    std::string digits;
    while (value != 0) {
        digits.push_back(static_cast<char>('0' + static_cast<int>(value % 10)));
        value /= 10;
    }
    std::reverse(digits.begin(), digits.end());
    return digits;
}

} // namespace edax
