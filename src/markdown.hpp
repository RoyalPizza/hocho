#pragma once

#include "lexer.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Markdown, in two ways: coloured while it is edited, a line at a time as with C++, and cut into
// blocks for the preview. Covers what GitHub shows: headings, lists, tasks, tables, quotes, code,
// links and images. HTML tags are left out, except for images and line breaks.

// Add the tokens of a line. In a block of C or C++, those are C++ tokens.
LexState markdown_line(std::string_view line, LexState state, std::vector<Token>& tokens);

enum class BlockKind
{
    PARAGRAPH,
    HEADING,
    LIST_ITEM,
    CODE,
    RULE,
    TABLE_ROW,
};

constexpr uint8_t SPAN_BOLD = 1;
constexpr uint8_t SPAN_ITALIC = 2;
constexpr uint8_t SPAN_CODE = 4;
constexpr uint8_t SPAN_STRIKE = 8;
constexpr uint8_t SPAN_IMAGE = 16; // text is what to show without it

// Text in one style. A '\n' in it is a line break.
struct Span
{
    std::string text;
    std::string url; // of a link or image, or empty
    uint8_t style = 0;
    int width = 0; // an image's, if given
};

enum class CellAlign
{
    LEFT,
    CENTER,
    RIGHT,
};

struct Cell
{
    std::vector<Span> spans;
    CellAlign align = CellAlign::LEFT;
};

struct Block
{
    BlockKind kind = BlockKind::PARAGRAPH;
    int line = 0;              // in the source, where it starts
    int level = 0;             // of a heading, 1 to 6
    int indent = 0;            // how many lists it is in
    int quote = 0;             // how many quotes it is in
    int number = -1;           // of an ordered item, or -1
    int task = -1;             // 0 open, 1 done, or -1
    bool is_first_row = false; // of a table: its heading
    std::vector<Span> spans;
    std::vector<Cell> cells;
    std::string text; // of code
    bool is_cpp = false;
};

void markdown_parse(std::string_view text, std::vector<Block>& blocks);

// What GitHub calls a heading in links: lower case, with dashes for spaces.
std::string markdown_anchor(const std::vector<Span>& spans);
