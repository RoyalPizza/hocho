#pragma once

#include "imgui.h"

#include <string>
#include <vector>

// The pieces of the interface that Dear ImGui doesn't have, or not as this editor wants them.

// The font for the letters in file icons.
void widgets_set_bold_font(ImFont* font);

// A size at 100%, for the scale of the monitor.
float scaled(float size);

enum class Icon
{
    CLOSE,
    UP,
    DOWN,
    PLAY,
    STOP,
    MATCH_CASE,
    WHOLE_WORD,
    PREVIEW,
};

// A flat square button with an icon. Lit while is_on. Returns true when clicked.
bool icon_button(const char* id, Icon icon, bool is_on, const char* tooltip, ImU32 color = 0);

struct TabItem
{
    int id = 0;
    std::string label;
    std::string tooltip;
    bool is_modified = false;
};

struct TabStripResult
{
    int clicked = -1;
    int closed = -1;
    int moved_from = -1; // dragged past a neighbour
    int moved_to = -1;
};

// A row of tabs over the rest of the width, less keep_free, with a line below in the colour of
// the open one. scroll is kept by the caller. With is_revealing, the open tab is scrolled to.
TabStripResult tab_strip(const char* id, const std::vector<TabItem>& items, int active,
                         bool is_focused, bool can_close, bool is_revealing, float& scroll,
                         float keep_free);

// The height of a tab strip.
float tab_strip_height();

void draw_arrow(ImDrawList* draw, ImVec2 center, bool is_open);
void draw_folder(ImDrawList* draw, ImVec2 left);
void draw_tree_arrow(ImDrawList* draw, ImVec2 center, bool is_open);

// The icon for a kind of file, from "C++", "H" and the like; a page of text when empty.
// left is the middle of its left edge.
void draw_badge(ImDrawList* draw, ImVec2 left, const std::string& badge);
float badge_width();

// Hocho's knife, in a square of this size.
void draw_logo(ImDrawList* draw, ImVec2 min, float size);

// The label for a file's extension, or empty.
const char* file_badge(const std::string& extension);
