#include "files.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdio>

constexpr const char* TEMPORARY_SUFFIX = ".hocho-tmp";
constexpr int MAX_FOLDER_DEPTH = 64; // a link that points to its own parent would never end

static bool write_bytes(const std::wstring& path, std::string_view content);
static uint64_t to_number(const FILETIME& time);
static bool list_folder(const std::string& directory, const std::vector<std::string>& extensions,
                        std::vector<FileEntry>& entries, int depth);

std::wstring files_to_wide(std::string_view text)
{
    if (text.empty())
    {
        return std::wstring();
    }
    int len = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
    std::wstring wide(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), wide.data(), len);
    return wide;
}

std::string files_to_utf8(const wchar_t* text, int len)
{
    if (len < 0)
    {
        len = (int)wcslen(text);
    }
    if (len == 0)
    {
        return std::string();
    }
    int size = WideCharToMultiByte(CP_UTF8, 0, text, len, nullptr, 0, nullptr, nullptr);
    std::string utf8(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, len, utf8.data(), size, nullptr, nullptr);
    return utf8;
}

bool files_read(const std::string& path, std::string& content)
{
    content.clear();
    HANDLE file = CreateFileW(files_to_wide(path).c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    LARGE_INTEGER size = {};
    bool is_read = GetFileSizeEx(file, &size) && size.QuadPart < INT32_MAX;
    if (is_read)
    {
        content.resize((size_t)size.QuadPart);
        DWORD read = 0;
        is_read = ReadFile(file, content.data(), (DWORD)content.size(), &read, nullptr) != 0;
        content.resize(is_read ? read : 0);
    }
    CloseHandle(file);
    return is_read;
}

bool files_write(const std::string& path, std::string_view content)
{
    std::wstring wide = files_to_wide(path);
    if (GetFileAttributesW(wide.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        return write_bytes(wide, content);
    }

    std::wstring temporary = files_to_wide(path + TEMPORARY_SUFFIX);
    if (write_bytes(temporary, content) &&
        ReplaceFileW(wide.c_str(), temporary.c_str(), nullptr, 0, nullptr, nullptr))
    {
        return true;
    }
    DeleteFileW(temporary.c_str());

    // Some network drives can't replace, and some folders don't allow new files
    return write_bytes(wide, content);
}

bool files_remove(const std::string& path)
{
    return DeleteFileW(files_to_wide(path).c_str()) != 0;
}

uint64_t files_write_time(const std::string& path)
{
    WIN32_FILE_ATTRIBUTE_DATA data = {};
    if (!GetFileAttributesExW(files_to_wide(path).c_str(), GetFileExInfoStandard, &data))
    {
        return 0;
    }
    return to_number(data.ftLastWriteTime);
}

std::string files_absolute(const std::string& directory, const std::string& path)
{
    bool is_absolute =
        path.size() > 1 &&
        (path[1] == ':' || ((path[0] == '\\' || path[0] == '/') && path[1] == path[0]));
    std::wstring joined =
        files_to_wide(is_absolute || directory.empty() ? path : directory + "\\" + path);
    DWORD size = GetFullPathNameW(joined.c_str(), 0, nullptr, nullptr);
    if (size == 0)
    {
        return path;
    }
    std::wstring full(size, L'\0');
    DWORD len = GetFullPathNameW(joined.c_str(), size, full.data(), nullptr);
    std::string result = files_to_utf8(full.c_str(), (int)len);
    if (result.size() > 3 && result.back() == '\\')
    {
        result.pop_back();
    }
    return result;
}

std::string files_directory(const std::string& path)
{
    size_t slash = path.find_last_of("\\/");
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

std::string files_name(const std::string& path)
{
    size_t slash = path.find_last_of("\\/");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string files_extension(const std::string& path)
{
    std::string name = files_name(path);
    size_t dot = name.find_last_of('.');
    return dot == std::string::npos ? std::string() : files_key(name.substr(dot + 1));
}

std::string files_key(const std::string& path)
{
    std::string key = path;
    for (char& c : key)
    {
        if (c >= 'A' && c <= 'Z')
        {
            c = (char)(c - 'A' + 'a');
        }
        else if (c == '/')
        {
            c = '\\';
        }
    }
    return key;
}

bool files_list(const std::string& directory, const std::vector<std::string>& extensions,
                std::vector<FileEntry>& entries)
{
    return list_folder(directory, extensions, entries, 0);
}

static bool write_bytes(const std::wstring& path, std::string_view content)
{
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wb") != 0 || file == nullptr)
    {
        return false;
    }
    bool is_written = fwrite(content.data(), 1, content.size(), file) == content.size();
    bool is_closed = fclose(file) == 0;
    return is_written && is_closed;
}

static uint64_t to_number(const FILETIME& time)
{
    return ((uint64_t)time.dwHighDateTime << 32) | time.dwLowDateTime;
}

static bool list_folder(const std::string& directory, const std::vector<std::string>& extensions,
                        std::vector<FileEntry>& entries, int depth)
{
    WIN32_FIND_DATAW data = {};
    HANDLE find =
        FindFirstFileExW(files_to_wide(directory + "\\*").c_str(), FindExInfoBasic, &data,
                         FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (find == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    do
    {
        std::string name = files_to_utf8(data.cFileName);
        if (name.empty() || name[0] == '.')
        {
            continue;
        }
        std::string path = directory + "\\" + name;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (depth < MAX_FOLDER_DEPTH)
            {
                list_folder(path, extensions, entries, depth + 1);
            }
            continue;
        }
        if (std::find(extensions.begin(), extensions.end(), files_extension(name)) !=
            extensions.end())
        {
            entries.push_back({ path, to_number(data.ftLastWriteTime) });
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return true;
}
