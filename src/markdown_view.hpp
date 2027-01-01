#pragma once

#include "symbol_index.hpp"
#include "text_buffer.hpp"

#include "imgui.h"

#include <string>
#include <vector>

// A markdown file as it is meant to be read. It can't be edited, and follows the text as that is.

enum class PieceKind
{
    TEXT,
    CODE_LINE, // in the colours of C++
    FILL,
    FRAME,
    IMAGE,
    CHECK, // a ticked box
};

// Something to draw, at a place in the whole page.
struct PagePiece
{
    PieceKind kind = PieceKind::TEXT;
    ImVec2 min;
    ImVec2 max;
    ImU32 color = 0;
    ImFont* font = nullptr;
    float font_size = 0.0f;
    std::string text; // or an image's file
    int link = -1;    // into Page::links
    bool is_struck = false;
};

struct PageAnchor
{
    std::string name;
    float y = 0.0f;
};

// The page laid out, and what for.
struct Page
{
    std::vector<PagePiece> pieces; // from top to bottom
    std::vector<std::string> links;
    std::vector<PageAnchor> anchors; // headings
    float height = 0.0f;
    float tallest = 0.0f; // of the pieces, to know where to start drawing
    int version = -1;
    float width = 0.0f;
    float scale = 0.0f;
    float text_size = 0.0f;
    ImU32 color = 0;
};

struct MarkdownView
{
    Page page;
    float scroll = 0.0f;
    int wanted_line = -1;  // of the source, to scroll to
    int seen_version = -1; // of the text, and when it was first seen: long pages wait for a pause
    double change_time = 0.0;
};

struct MarkdownInput
{
    const TextBuffer* buffer = nullptr;
    const SymbolIndex* index = nullptr;
    std::string directory; // of the file, for its images
    ImFont* code_font = nullptr;
    float text_size = 0.0f; // at 100%
    bool is_keyboard_blocked = false;
};

// The fonts for bold and italic text. Any may be missing.
void markdown_view_set_fonts(ImFont* bold, ImFont* italic, ImFont* bold_italic);

// Draw the page over the rest of the window. Returns true and the address when a link was
// clicked that leads out of the page.
bool markdown_view_draw(MarkdownView& view, const MarkdownInput& input, std::string& link);
