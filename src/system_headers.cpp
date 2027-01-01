#include "system_headers.hpp"

#include "files.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

constexpr const wchar_t* KITS_KEY = L"SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots";
constexpr const char* PARTS[] = { "um", "shared", "ucrt" };

static std::vector<std::string> folders;
static bool is_looked_up = false;

static void find_folders();

const std::vector<std::string>& system_headers_folders()
{
    if (!is_looked_up)
    {
        is_looked_up = true;
        find_folders();
    }
    return folders;
}

std::vector<std::string> system_headers_candidates(const std::string& name)
{
    std::vector<std::string> candidates;
    for (const std::string& folder : system_headers_folders())
    {
        candidates.push_back(files_absolute(folder, name));
    }
    bool is_c_header =
        name.size() > 1 && name[0] == 'c' && name.find_first_of("./\\") == std::string::npos;
    if (is_c_header && !candidates.empty())
    {
        // <cstdio> is C's stdio.h
        candidates.push_back(files_absolute(folders.back(), name.substr(1) + ".h"));
    }
    return candidates;
}

static void find_folders()
{
    wchar_t root[MAX_PATH] = {};
    DWORD size = sizeof(root);
    LSTATUS status = RegGetValueW(HKEY_LOCAL_MACHINE, KITS_KEY, L"KitsRoot10",
                                  RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY, nullptr, root, &size);
    if (status != ERROR_SUCCESS)
    {
        return;
    }

    // Folders are named like 10.0.26100.0: the last by name that has windows.h is the newest
    std::string include = files_absolute("", files_to_utf8(root) + "Include");
    std::string newest;
    WIN32_FIND_DATAW data = {};
    HANDLE find = FindFirstFileW(files_to_wide(include + "\\10.*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
    {
        return;
    }
    do
    {
        std::string version = files_to_utf8(data.cFileName);
        if (version > newest &&
            files_write_time(include + "\\" + version + "\\um\\windows.h") != 0)
        {
            newest = version;
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
    for (const char* part : PARTS)
    {
        if (!newest.empty())
        {
            folders.push_back(include + "\\" + newest + "\\" + part);
        }
    }
}
