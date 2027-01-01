#include "settings.hpp"

#include "files.hpp"
#include "log.hpp"

#include "tomlc17.h"

#include <algorithm>
#include <cstdio>

constexpr const char* FILE_NAME = "\\settings.toml";
constexpr size_t MAX_PROJECTS = 10;
constexpr float MIN_FONT_SIZE = 6.0f;
constexpr float MAX_FONT_SIZE = 40.0f;

static std::string quote(const std::string& text);
static std::string read_string(toml_datum_t table, const char* key);
static float read_number(toml_datum_t table, const char* key, float fallback);

void settings_load(Settings& settings, const std::string& directory)
{
    std::string text;
    if (!files_read(directory + FILE_NAME, text))
    {
        return; // the first start
    }
    toml_result_t toml = toml_parse(text.c_str(), (int)text.size());
    if (!toml.ok)
    {
        log_error("settings.toml: %s", toml.errmsg);
        toml_free(toml);
        return;
    }

    toml_datum_t table = toml.toptab;
    theme_from_key(read_string(table, "colors"), settings.theme);
    settings.font = read_string(table, "font");
    settings.font_size = std::clamp(read_number(table, "code_size", settings.font_size),
                                    MIN_FONT_SIZE, MAX_FONT_SIZE);
    settings.tree_width = read_number(table, "tree_width", settings.tree_width);
    settings.panel_height = read_number(table, "panel_height", settings.panel_height);
    toml_datum_t tree = toml_get(table, "show_files");
    settings.is_tree_shown = tree.type != TOML_BOOLEAN || tree.u.boolean;
    toml_datum_t map = toml_get(table, "show_map");
    settings.is_map_shown = map.type != TOML_BOOLEAN || map.u.boolean;
    toml_datum_t projects = toml_get(table, "project");
    for (int i = 0; projects.type == TOML_ARRAY && i < projects.u.arr.size; i++)
    {
        RecentProject project;
        project.path = read_string(projects.u.arr.elem[i], "path");
        project.command = read_string(projects.u.arr.elem[i], "command");
        toml_datum_t files = toml_get(projects.u.arr.elem[i], "files");
        for (int j = 0; files.type == TOML_ARRAY && j < files.u.arr.size; j++)
        {
            if (files.u.arr.elem[j].type == TOML_STRING)
            {
                project.files.push_back(files.u.arr.elem[j].u.s);
            }
        }
        if (!project.path.empty() && settings.projects.size() < MAX_PROJECTS)
        {
            settings.projects.push_back(project);
        }
    }
    toml_free(toml);
}

bool settings_save(const Settings& settings, const std::string& directory)
{
    char numbers[160];
    snprintf(numbers, sizeof(numbers),
             "code_size = %.1f\ntree_width = %.1f\npanel_height = %.1f\n", settings.font_size,
             settings.tree_width, settings.panel_height);
    std::string text = "colors = " + quote(theme_key(settings.theme)) + "\n";
    text += "font = " + quote(settings.font) + "\n";
    text += numbers;
    text += std::string("show_files = ") + (settings.is_tree_shown ? "true" : "false") + "\n";
    text += std::string("show_map = ") + (settings.is_map_shown ? "true" : "false") + "\n";
    for (size_t i = 0; i < settings.projects.size() && i < MAX_PROJECTS; i++)
    {
        const RecentProject& project = settings.projects[i];
        text += "\n[[project]]\npath = " + quote(project.path) +
                "\ncommand = " + quote(project.command) + "\nfiles = [";
        for (const std::string& file : project.files)
        {
            text += "\n    " + quote(file) + ",";
        }
        text += project.files.empty() ? "]\n" : "\n]\n";
    }
    return files_write(directory + FILE_NAME, text);
}

static std::string quote(const std::string& text)
{
    std::string quoted = "\"";
    for (char c : text)
    {
        if (c == '\\' || c == '"')
        {
            quoted += '\\';
        }
        quoted += c;
    }
    return quoted + "\"";
}

static std::string read_string(toml_datum_t table, const char* key)
{
    toml_datum_t value = toml_get(table, key);
    return value.type == TOML_STRING ? value.u.s : "";
}

static float read_number(toml_datum_t table, const char* key, float fallback)
{
    toml_datum_t value = toml_get(table, key);
    return value.type == TOML_FP64    ? (float)value.u.fp64
           : value.type == TOML_INT64 ? (float)value.u.int64
                                      : fallback;
}
