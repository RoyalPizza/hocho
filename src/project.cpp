#include "project.hpp"

#include "files.hpp"

#include "tomlc17.h"

static bool read_strings(toml_datum_t table, const char* key, std::vector<std::string>& values,
                         std::string& error);

bool project_load(const std::string& path, Project& project, std::string& error)
{
    std::string text;
    if (!files_read(path, text))
    {
        error = "Can't read " + path;
        return false;
    }
    return project_parse(path, text, project, error);
}

bool project_parse(const std::string& path, std::string_view text, Project& project,
                   std::string& error)
{
    project = Project{};
    if (text.substr(0, 3) == "\xEF\xBB\xBF")
    {
        text.remove_prefix(3);
    }
    std::string terminated(text); // the parser wants a zero at the end
    toml_result_t toml = toml_parse(terminated.c_str(), (int)terminated.size());
    if (!toml.ok)
    {
        error = files_name(path) + ": " + toml.errmsg;
        toml_free(toml);
        return false;
    }

    project.path = path;
    project.directory = files_directory(path);
    project.name = files_name(path);
    project.name = project.name.substr(0, project.name.find_last_of('.'));
    std::vector<std::string> folders;
    bool is_valid = read_strings(toml.toptab, "folders", folders, error) &&
                    read_strings(toml.toptab, "extensions", project.extensions, error);
    for (const std::string& folder : folders)
    {
        project.folders.push_back(files_absolute(project.directory, folder));
    }
    for (std::string& extension : project.extensions)
    {
        extension = files_key(extension);
        if (!extension.empty() && extension[0] == '.')
        {
            extension.erase(0, 1);
        }
    }
    if (project.folders.empty())
    {
        project.folders.push_back(project.directory);
    }
    if (project.extensions.empty())
    {
        project.extensions = { "c", "cpp", "h", "hpp", "md" };
    }

    toml_datum_t commands = toml_get(toml.toptab, "command");
    if (is_valid && commands.type != TOML_UNKNOWN && commands.type != TOML_ARRAY)
    {
        error = "write [[command]], with two brackets";
        is_valid = false;
    }
    for (int i = 0; is_valid && commands.type == TOML_ARRAY && i < commands.u.arr.size; i++)
    {
        toml_datum_t name = toml_get(commands.u.arr.elem[i], "name");
        toml_datum_t run = toml_get(commands.u.arr.elem[i], "run");
        if (name.type != TOML_STRING || run.type != TOML_STRING)
        {
            error = "every [[command]] needs a name and a run";
            is_valid = false;
            break;
        }
        project.commands.push_back({ name.u.s, run.u.s });
    }
    toml_free(toml);
    if (!is_valid)
    {
        error = files_name(path) + ": " + error;
    }
    return is_valid;
}

std::string project_template()
{
    return "# Paths are relative to this file.\n"
           "folders = [\".\"]\n"
           "extensions = [\"c\", \"cpp\", \"h\", \"hpp\", \"md\"]\n"
           "\n"
           "# Add as many commands as you like. F12 runs the one picked in the Build menu.\n"
           "[[command]]\n"
           "name = \"Debug\"\n"
           "run = \"build.bat\"\n"
           "\n"
           "[[command]]\n"
           "name = \"Release\"\n"
           "run = \"build.bat release\"\n";
}

static bool read_strings(toml_datum_t table, const char* key, std::vector<std::string>& values,
                         std::string& error)
{
    toml_datum_t list = toml_get(table, key);
    if (list.type == TOML_UNKNOWN)
    {
        return true;
    }
    bool is_valid = list.type == TOML_ARRAY;
    for (int i = 0; is_valid && i < list.u.arr.size; i++)
    {
        is_valid = list.u.arr.elem[i].type == TOML_STRING;
        if (is_valid)
        {
            values.push_back(list.u.arr.elem[i].u.s);
        }
    }
    if (!is_valid)
    {
        error = std::string(key) + " must be a list of strings, like [\"src\"]";
    }
    return is_valid;
}
