#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

// Step 1 of understanding C and C++: cut text into tokens. Works on one line at a time, so an
// edit only needs the lines it touched again. What a line leaves open (a block comment, a raw
// string) is handed to the next line as a LexState.

enum class TokenKind : uint8_t
{
    IDENTIFIER,
    KEYWORD,
    TYPE_KEYWORD, // int, char, void and the like
    NUMBER,
    STRING,
    CHARACTER,
    COMMENT,
    DIRECTIVE, // # and its word, as in #define
    PUNCTUATION,

    // Only in markdown
    PLAIN,
    HEADING,
    BOLD,
    ITALIC,
    LINK,
    CODE_TEXT,
    QUOTE,
    LIST_MARK,
    MARK, // fences, rules and tags
};

struct Token
{
    int start = 0; // in the line
    int len = 0;
    TokenKind kind = TokenKind::PUNCTUATION;
    bool is_in_directive = false; // on a # line, or a line continuing one
};

enum class LexStateKind : uint32_t
{
    NORMAL,
    BLOCK_COMMENT,
    LINE_COMMENT, // the line before ended in a backslash
    STRING,       // the same, inside a string
    RAW_STRING,
    DIRECTIVE, // the same, on a # line
};

// How a line starts. The value holds the kind, and for a raw string a hash of its delimiter.
struct LexState
{
    uint32_t value = 0;
};

// Add the tokens of a line (without its '\n') to tokens. Returns the state after it.
LexState lexer_line(std::string_view line, LexState state, std::vector<Token>& tokens);

// Whether a byte can be part of a name.
bool lexer_is_name(char c);
