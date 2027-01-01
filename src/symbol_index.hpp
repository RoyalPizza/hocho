#pragma once

#include "parser.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Step 3 of understanding C and C++: every declaration in the project, by name. Only the UI
// thread touches it; the worker threads parse files and hand over the results.

struct SymbolRef
{
    int file = -1;
    int symbol = -1;
};

struct IndexName
{
    std::string text;
    std::vector<SymbolRef> refs;
    uint32_t hash = 0;
};

struct IndexFile
{
    std::string path;
    uint64_t write_time = 0;
    bool is_system = false; // one of Windows' headers, not of the project
    FileSymbols symbols;
    std::vector<int> names; // of each symbol, as a number into SymbolIndex::names
};

struct SymbolIndex
{
    std::vector<IndexFile> files;
    std::unordered_map<std::string, int> file_ids; // by files_key
    std::vector<IndexName> names;
    std::vector<int> slots; // hash table of names, with linear probing; -1 is free
    std::array<std::vector<int>, 256> names_by_letter; // the first one, lower case
    int symbol_count = 0;                              // of the project
};

// Forget everything.
void symbol_index_clear(SymbolIndex& index);

// Put in a file's symbols, replacing what it had before.
void symbol_index_set_file(SymbolIndex& index, const std::string& path, uint64_t write_time,
                           FileSymbols&& symbols, bool is_system = false);

// Take a file's symbols out, for one that was deleted.
void symbol_index_remove_file(SymbolIndex& index, const std::string& path);

// The file's number, or -1.
int symbol_index_file(const SymbolIndex& index, const std::string& path);

// Where a name is declared, or nullptr if it isn't in the project.
const std::vector<SymbolRef>* symbol_index_find(const SymbolIndex& index, std::string_view name);

// The names that start with prefix, in any case, as numbers into index.names.
void symbol_index_with_prefix(const SymbolIndex& index, std::string_view prefix,
                              std::vector<int>& names);

// The first of a name's places in the project, or else in Windows' headers.
SymbolRef symbol_index_best(const SymbolIndex& index, const std::vector<SymbolRef>& refs);

const Symbol& symbol_index_symbol(const SymbolIndex& index, SymbolRef ref);
std::string_view symbol_index_text(const SymbolIndex& index, SymbolRef ref, PoolText text);
