#pragma once

#include "lexer.hpp"
#include "parser.hpp"
#include "text_buffer.hpp"

#include <cstdint>
#include <string>
#include <vector>

// An open file: its text, and everything kept per line of it. Edits only change the buffer;
// document_update then moves the rest along.

// Folded, it shows first_line and hides the lines after it up to last_line.
struct Fold
{
    int first_line = 0;
    int last_line = 0;
    bool is_folded = false;
};

// An error or warning from the last build.
struct Diagnostic
{
    int line = 0;
    int column = -1; // in bytes, or -1 for the whole line
    bool is_error = true;
    std::string message;
};

struct Document
{
    int id = 0;
    std::string path;
    std::string name;
    TextBuffer buffer;
    size_t changes_applied = 0; // of buffer.changes
    std::string indent = "    ";
    bool is_code = false; // C or C++, going by its extension

    std::vector<LexState> line_states; // how each line starts
    int valid_states = 1;              // how many of them are right

    FileSymbols symbols; // from the last parse, its places moved along with edits since
    int parsed_version = -1;    // of the buffer, when symbols was made
    bool is_parsing = false;    // the text was sent off to be parsed
    std::vector<Fold> folds;    // by first line
    std::vector<Diagnostic> diagnostics;

    uint64_t write_time = 0;         // of the file when last read or written
    bool is_changed_on_disk = false; // and here too: the user has to choose
};

// An empty document, and its end. Documents don't move in memory while views draw them.
Document* document_create(int id);
void document_destroy(Document* document);

// Read the file. Returns false and says why in error.
bool document_load(Document& document, const std::string& path, std::string& error);

// Read the file again, as one edit that can be undone. Returns false if it can't be read.
bool document_reload(Document& document);

// Write the file. Returns false if that fails.
bool document_save(Document& document);

// Move line states, folds, errors and symbols along with the edits since the last call.
void document_update(Document& document);

// The state a line starts in, working it out if needed.
LexState document_line_state(Document& document, int line);

// Take over what the parser found in the buffer as it was at version. Ignored if it has
// changed since; another parse is then on its way.
void document_set_symbols(Document& document, const FileSymbols& symbols, int version);

// Fold or unfold everything, or unfold whatever hides a line.
void document_fold_all(Document& document, bool is_folded);
void document_reveal_line(Document& document, int line);
