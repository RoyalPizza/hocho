#pragma once

#include "lexer.hpp"

#include "imgui.h"

#include <string>

// The look of the app, from dev-standards/themes: Dear ImGui's colours and shapes, and the
// colours of the code view. The interface always uses Segoe UI.

enum class Theme
{
    SUNSET,  // warm greys and orange (default), after the scheme of that name in 10x
    MATSURI, // festival night: navy, lantern colours
    GRAPHITE,
    DAYLIGHT,
    WASHI,
};

constexpr int THEME_COUNT = 5;

struct ThemeColors
{
    bool is_light = false;
    ImU32 title_bar = 0;
    ImU32 code_background = 0;
    ImU32 current_line = 0;
    ImU32 selection = 0;
    ImU32 selection_inactive = 0;
    ImU32 match = 0; // what find found
    ImU32 line_number = 0;
    ImU32 line_number_current = 0;
    ImU32 cursor = 0;
    ImU32 text = 0;
    ImU32 text_dim = 0;
    ImU32 border = 0;
    ImU32 panel = 0;
    ImU32 row_hover = 0; // a row of a list under the mouse
    ImU32 folder = 0;
    ImU32 folder_edge = 0;
    ImU32 tree_selected = 0;
    ImU32 tree_title = 0;
    ImU32 accent = 0;
    ImU32 error = 0;
    ImU32 warning = 0;
    ImU32 success = 0;

    ImU32 selection_text = 0;   // 0: selected text keeps its colours
    ImU32 symbol_highlight = 0; // other places of the name the cursor is on
    ImU32 bracket_highlight = 0;
    ImU32 indent_line = 0;
    ImU32 margin = 0;        // behind the line numbers
    ImU32 list = 0;          // behind results, output and files to pick
    ImU32 list_selected = 0; // the row that Enter takes
    ImU32 tab_active = 0;    // in the pane with the focus
    ImU32 tab_inactive = 0;  // the open one in another pane
    ImU32 tab_text = 0;
    ImU32 source_file = 0;
    ImU32 header_file = 0;
    ImU32 menu_highlight = 0;

    ImU32 keyword = 0;
    ImU32 type_keyword = 0;
    ImU32 type = 0; // a struct or class
    ImU32 enum_type = 0;
    ImU32 enum_value = 0;
    ImU32 type_alias = 0;
    ImU32 name_space = 0;
    ImU32 function = 0;
    ImU32 member_function = 0;
    ImU32 variable = 0;
    ImU32 member = 0;
    ImU32 number = 0;
    ImU32 string = 0;
    ImU32 comment = 0;
    ImU32 directive = 0;
    ImU32 macro = 0;
    ImU32 punctuation = 0;

    // Markdown
    ImU32 heading = 0;
    ImU32 bold = 0;
    ImU32 italic = 0;
    ImU32 link = 0;
    ImU32 code_text = 0;
    ImU32 quote = 0;
    ImU32 list_mark = 0;
};

// The name for people, and the one in the settings file.
const char* theme_name(Theme theme);
const char* theme_key(Theme theme);

// The theme with this settings key. Returns false, and leaves theme alone, for an unknown one.
bool theme_from_key(const std::string& key, Theme& theme);

// Set Dear ImGui's style for the theme at this monitor scale, and the theme's own colours.
void theme_apply(Theme theme, float dpi_scale);

const ThemeColors& theme_colors();

// The colour of a token, before looking up what a name means.
ImU32 theme_token_color(TokenKind kind);
