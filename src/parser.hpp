#pragma once

#include "lexer.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Step 2 of understanding C and C++: find the declarations in a file. This is not a compiler:
// it never checks anything, doesn't expand macros or #include, reads every #if branch it can,
// and skips what it can't follow. Any input is fine, also half typed code.

enum class SymbolKind : uint8_t
{
    NAMESPACE,
    STRUCT, // and class and union
    ENUM,
    ENUM_MEMBER,
    TYPEDEF,
    FUNCTION,
    VARIABLE,
    MEMBER, // a variable in a struct
    MACRO,
};

// A piece of FileSymbols::pool.
struct PoolText
{
    int start = 0;
    int len = 0;
};

// For Player* players[4] the type is Player. For std::vector<Player> players the type is
// vector and the element Player.
struct Symbol
{
    SymbolKind kind = SymbolKind::VARIABLE;
    bool is_definition = true; // false for a prototype or forward declaration
    bool is_array = false;     // declared with [] behind the name
    int parent = -1;           // the struct, enum or namespace around it, in the same file
    PoolText name;
    uint32_t name_hash = 0;
    PoolText container; // the name of the struct or namespace it belongs to, or empty
    PoolText type;      // of a variable, or what a function returns; a struct's base
    PoolText element;
    PoolText signature; // the declaration on one line, for people
    int line = 0;       // of the name
    int column = 0;     // in bytes
    int start = 0;      // where the declaration starts
    int body_start = 0; // the '{' and just past the '}', equal when there is no body
    int body_end = 0;
    int first_line = 0; // of the name
    int last_line = 0;  // of the '}'
};

// A function or struct with a body, to find the one around a place quickly.
struct Body
{
    int start = 0; // as in Symbol
    int body_start = 0;
    int body_end = 0;
    int symbol = 0;
    int outer = -1; // the body around this one, or -1
};

struct FileSymbols
{
    std::string pool;
    std::vector<Symbol> symbols;
    std::vector<Body> bodies;       // by start
    std::vector<PoolText> includes; // the names in #include
};

// A variable or parameter inside a function.
struct Local
{
    std::string name;
    std::string type; // "auto" when it has to come from the initializer
    std::string element;
    std::string signature;
    std::string initializer; // what follows '=', or what a range-based for goes over
    bool is_range = false;
    bool is_array = false;
    int binding = -1; // its place in auto [a, b], or -1
    int position = 0; // of the name, in the text given to parser_locals
};

// Find every declaration in a file's text. With line_states, also give how each line starts.
void parser_parse(std::string_view text, FileSymbols& file,
                  std::vector<LexState>* line_states = nullptr);

// The innermost body around a place, or -1.
int parser_body_at(const FileSymbols& file, int offset);

uint32_t parser_hash(std::string_view name);

// Find the locals and parameters visible at the end of text, innermost last. The text runs
// from the start of a function (Symbol::start) to the cursor.
void parser_locals(std::string_view text, std::vector<Local>& locals);

std::string_view parser_text(const FileSymbols& file, PoolText text);
