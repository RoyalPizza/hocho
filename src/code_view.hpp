#pragma once

#include "document.hpp"
#include "resolver.hpp"
#include "symbol_index.hpp"

#include "imgui.h"

#include <string>
#include <vector>

// The code itself: draws the visible lines of a document and edits it. Several views can show
// one document. Positions are byte offsets into its buffer.

struct Completion
{
    bool is_open = false;
    std::vector<Suggestion> items;
    int selected = 0;
    int first_shown = 0;
    int replace_start = 0;
};

struct CallHint
{
    bool is_open = false;
    std::vector<std::string> signatures;
    int argument = 0;
};

struct CodeView
{
    int document_id = 0;
    int cursor = 0;
    int anchor = 0;     // the other end of the selection; equal to cursor when there is none
    ImS64 scroll_y = 0; // in pixels
    float scroll_x = 0.0f;
    int wanted_column = -1;        // kept while moving up and down past short lines
    size_t changes_seen = 0;       // of buffer.changes, when moving along with other views' edits
    bool is_reveal_wanted = false; // scroll to the cursor in the next frame
    bool is_reveal_centered = false;
    bool is_focus_wanted = false;

    bool is_selecting = false; // with the mouse
    int select_unit = 1;       // clicks: 1 letter, 2 word, 3 line
    int select_start = 0;      // the word or line the selection began with
    int select_end = 0;

    Completion completion;
    CallHint hint;
    double last_input_time = 0.0;
};

// What a view needs to know from outside.
struct CodeViewInput
{
    const SymbolIndex* index = nullptr;
    const std::vector<int>* matches = nullptr; // found by find, in order
    int match_len = 0;
    ImFont* font = nullptr;
    float font_size = 0.0f; // at 100%
    bool is_keyboard_blocked = false;
};

struct CodeViewResult
{
    bool is_focused = false;
    bool is_definition_wanted = false; // of the name that ends at definition_offset
    int definition_offset = 0;
    bool is_include_wanted = false; // a file named in #include
    std::string include;
};

// Draw the view over the rest of the current window and handle its input.
CodeViewResult code_view_draw(CodeView& view, Document& document, const CodeViewInput& input);

// Move the cursor along with edits made through other views.
void code_view_follow(CodeView& view, const Document& document);

// Put the cursor somewhere and scroll there.
void code_view_go_to(CodeView& view, Document& document, int offset);
void code_view_go_to_line(CodeView& view, Document& document, int line, int column);

// Select part of the text and scroll there.
void code_view_select(CodeView& view, Document& document, int start, int end);

std::string code_view_selection(const CodeView& view, const Document& document);

// What the Edit menu does.
void code_view_undo(CodeView& view, Document& document);
void code_view_redo(CodeView& view, Document& document);
void code_view_cut(CodeView& view, Document& document);
void code_view_copy(const CodeView& view, const Document& document);
void code_view_paste(CodeView& view, Document& document);
void code_view_select_all(CodeView& view, const Document& document);

// Replace part of the text, with the cursor after it.
void code_view_replace(CodeView& view, Document& document, int start, int end,
                       std::string_view text);

// The column of an offset as people count it: tabs and wide letters take more than one.
int code_view_column(const Document& document, int offset);
