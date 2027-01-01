#pragma once

#include "lexer.hpp"
#include "parser.hpp"
#include "text_buffer.hpp"

#include <cstdint>
#include <string>
#include <vector>

constexpr int MAX_LEXED_LINE = 20000; // bytes; longer lines are drawn in one colour

// An open file: its text, and everything kept per line of it. Edits only change the buffer;
// document_update then moves the rest along.

// Folded, it shows first_line and hides the lines after it up to last_line.
struct Fold
{
    int first_line = 0;
    int last_line = 0;
    bool is_folded = false;
};

// Lines hidden by folds, and how many were before them.
struct HiddenLines
{
    int first = 0;
    int last = 0;
    int count_before = 0;
};

// An error or warning from the last build.
struct Diagnostic
{
    int line = 0;
    int column = -1; // in bytes, or -1 for the whole line
    bool is_error = true;
    std::string message;
};

// Everything between the first and the last edit since the file was parsed. Places before it
// are still right, and those after it have all moved by the same amount.
struct EditedRange
{
    bool is_any = false;
    int start = 0;
    int old_end = 0; // in the text that was parsed
    int new_end = 0; // in the text as it is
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
    bool is_markdown = false;

    std::vector<LexState> line_states; // how each line starts
    int valid_states = 1;              // how many of them are right

    // Its symbols are in the index, as the last parse found them
    EditedRange edited;      // since that parse
    int parsed_version = -1; // of the buffer
    bool is_parsing = false; // the text was sent off to be parsed
    int seen_version = 0;    // and when it was first seen: a large file waits for a pause
    double last_edit_time = 0.0;
    std::vector<Fold> folds;         // by first line
    std::vector<HiddenLines> hidden; // made from folds by document_hidden
    bool is_hidden_old = true;
    std::vector<Diagnostic> diagnostics;

    uint64_t write_time = 0;         // of the file when last read or written
    bool is_changed_on_disk = false; // and here too: the user has to choose
};

// Whether a file is C or C++, going by its extension.
bool document_is_code(const std::string& path);

// Whether lines have colours, and the tokens of one.
bool document_has_colors(const Document& document);
LexState document_lex(const Document& document, std::string_view line, LexState state,
                      std::vector<Token>& tokens);

// An empty document, and its end. Documents don't move in memory while views draw them.
Document* document_create(int id);
void document_destroy(Document* document);

// Read the file. Returns false and says why in error.
bool document_load(Document& document, const std::string& path, std::string& error);

// Read the file again, as one edit that can be undone. Returns false if it can't be read.
bool document_reload(Document& document);

// Write the file. Returns false if that fails.
bool document_save(Document& document);

// Move line states, folds and errors along with the edits since the last call.
void document_update(Document& document);

// The state a line starts in, working it out if needed. Far into a file that is still being
// read, where that would take long, it gives a guess.
LexState document_line_state(Document& document, int line);

// The folds a file can have. Runs on the worker threads.
void document_find_folds(const FileSymbols& symbols, std::vector<Fold>& folds);

// Take over what the parser found in the text as it was after change_count edits of the buffer.
void document_set_parsed(Document& document, std::vector<Fold>&& folds,
                         std::vector<LexState>&& line_states, int version, size_t change_count);

// The hidden lines, with folds inside folds joined.
const std::vector<HiddenLines>& document_hidden(Document& document);

// Turn a place in the text into the same place when it was parsed, and back.
int document_to_parsed(const EditedRange& edited, int offset);
int document_from_parsed(const EditedRange& edited, int offset);

// Fold or unfold everything, or unfold whatever hides a line.
void document_fold_all(Document& document, bool is_folded);
void document_reveal_line(Document& document, int line);

// Fold or unfold what starts on a line.
void document_toggle_fold(Document& document, int line);
