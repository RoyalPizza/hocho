#pragma once

#include "parser.hpp"
#include "symbol_index.hpp"

#include <string>
#include <string_view>
#include <vector>

// Step 4 of understanding C and C++: what a name in the code most likely means. For
// player.health it finds where player was declared, looks up its type, and finds health in it.
// It guesses; when it can't tell, it gives every possibility.

struct CodeContext
{
    const SymbolIndex* index = nullptr;
    const FileSymbols* file = nullptr; // the file being edited, up to date
    std::string_view text;             // from the start of that file to the cursor
    std::string path;
};

struct Suggestion
{
    std::string text;
    std::string signature;
    SymbolKind kind = SymbolKind::VARIABLE;
    bool is_keyword = false;
    int score = 0; // higher is better
};

struct Place
{
    std::string path; // empty: the file being edited, at offset
    int offset = -1;
    int line = 0;
    int column = 0;
    std::string signature;
};

// The names that fit at the cursor, best first. replace_start is where the word being typed
// starts. Empty when nothing fits, or in comments and strings. Before a letter is typed, only
// members are offered (after '.', '->' and '::').
void resolver_complete(const CodeContext& context, std::vector<Suggestion>& suggestions,
                       int& replace_start);

// Where the name that ends at the cursor is defined, best first. line is the one the name is
// on: asked at a definition, it gives the declarations instead.
void resolver_definitions(const CodeContext& context, int line, std::vector<Place>& places);

// The signatures of the function whose arguments the cursor is in, and which argument it is
// at. Returns false outside a call.
bool resolver_call(const CodeContext& context, std::vector<std::string>& signatures,
                   int& argument);
