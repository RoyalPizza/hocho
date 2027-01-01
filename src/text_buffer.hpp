#pragma once

#include <string>
#include <string_view>
#include <vector>

// The text of one open file: a gap buffer (the free space sits where the last edit was, so
// typing doesn't move the rest of the file), a table of where lines start, and undo.
// Positions are byte offsets. Lines count from 0 and end in '\n'.

// One replacement, kept so it can be undone.
struct UndoEdit
{
    int position = 0;
    std::string removed;
    std::string inserted;
    int group = 0; // edits of one group are undone together
};

// What an edit did, for whoever keeps positions or lines of this text.
struct TextChange
{
    int position = 0;
    int removed = 0;
    int inserted = 0;
    int line = 0; // the line position is on
    int lines_removed = 0;
    int lines_added = 0;
    bool is_at_line_start = false;
};

struct TextBuffer
{
    std::vector<char> data;
    int gap_start = 0;
    int gap_end = 0;

    // Where each line starts, in a gap buffer too. Those after its gap are counted from the end of
    // the text, so an edit moves them all without touching them.
    std::vector<int> lines = { 0 };
    int lines_gap_start = 1;
    int lines_gap_end = 1;

    bool is_crlf = false; // every line ended in \r\n when loaded; the text here has only \n
    bool has_bom = false;

    std::vector<UndoEdit> undo;
    int undo_count = 0;       // edits applied; later ones can be redone
    int saved_undo_count = 0; // undo_count when last saved, -1 if that state is gone
    int next_group = 1;
    int open_group = 0;

    int version = 0;                 // goes up with every edit
    std::vector<TextChange> changes; // since the owner last cleared it
};

// Replace everything with a file's bytes and forget the undo history.
void text_buffer_load(TextBuffer& buffer, std::string_view file);

// The bytes to write to the file, with its own line endings and byte order mark.
std::string text_buffer_file(const TextBuffer& buffer);

int text_buffer_size(const TextBuffer& buffer);
int text_buffer_line_count(const TextBuffer& buffer);
char text_buffer_at(const TextBuffer& buffer, int position);

// A copy of part of the text, or all of it.
std::string text_buffer_range(const TextBuffer& buffer, int start, int end);
std::string text_buffer_text(const TextBuffer& buffer);

// All of the text in one piece, by moving the gap to an end. Valid until the next edit.
std::string_view text_buffer_view(TextBuffer& buffer);

// Move the gap to a position, so that what is on either side of it is in one piece.
void text_buffer_move_gap(TextBuffer& buffer, int position);

// The line a position is on, where a line starts, and where it ends (at its '\n').
int text_buffer_line_of(const TextBuffer& buffer, int position);
int text_buffer_line_start(const TextBuffer& buffer, int line);
int text_buffer_line_end(const TextBuffer& buffer, int line);

// A line without its '\n'. Points into the buffer, or into scratch if the gap is in the line.
// Valid until the next edit or use of scratch.
std::string_view text_buffer_line(const TextBuffer& buffer, int line, std::string& scratch);

// Replace [start, end) with text. Every edit goes through here. With is_typing, it joins the
// previous edit when it continues it, so undo takes back a word, not a letter.
void text_buffer_replace(TextBuffer& buffer, int start, int end, std::string_view text,
                         bool is_typing = false);

// Edits between these two are undone together.
void text_buffer_begin_group(TextBuffer& buffer);
void text_buffer_end_group(TextBuffer& buffer);

// Take back or redo one group. Sets position to where it happened. Returns false if there is
// nothing to undo or redo.
bool text_buffer_undo(TextBuffer& buffer, int& position);
bool text_buffer_redo(TextBuffer& buffer, int& position);

bool text_buffer_is_modified(const TextBuffer& buffer);
void text_buffer_mark_saved(TextBuffer& buffer);
