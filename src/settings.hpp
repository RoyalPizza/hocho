#pragma once

#include "theme.hpp"

#include <string>
#include <vector>

// What Hocho remembers on this PC, in %APPDATA%\Hocho\settings.toml.

struct RecentProject
{
    std::string path;
    std::string command;            // the build command picked last
    std::vector<std::string> files; // that were open
};

struct Settings
{
    Theme theme = Theme::SUNSET;
    std::string font;          // a .ttf file; empty: JetBrains Mono, which is built in
    float font_size = 12.0f;   // in points, as in other editors
    bool is_map_shown = true;  // the code as a scrollbar
    float tree_width = 240.0f; // at 100%
    float panel_height = 220.0f;
    bool is_tree_shown = true;
    std::vector<RecentProject> projects; // latest first
};

// Read the settings. Anything missing or wrong keeps its default.
void settings_load(Settings& settings, const std::string& directory);

// Returns false if they can't be written.
bool settings_save(const Settings& settings, const std::string& directory);
