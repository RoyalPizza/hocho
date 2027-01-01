#pragma once

#include <string>
#include <string_view>
#include <vector>

// A project file (<name>.hocho, TOML): the folders and file types that belong to the project,
// and its build commands.

struct BuildCommand
{
    std::string name;
    std::string run; // what would be typed in a terminal
};

struct Project
{
    std::string path; // empty: no project open
    std::string directory;
    std::string name;
    std::vector<std::string> folders;    // full paths
    std::vector<std::string> extensions; // lower case, without the dot
    std::vector<BuildCommand> commands;
};

// Read a project file. Returns false and says why in error.
bool project_load(const std::string& path, Project& project, std::string& error);

// The same, from text that is already in memory.
bool project_parse(const std::string& path, std::string_view text, Project& project,
                   std::string& error);

// What a new project file contains.
std::string project_template();
