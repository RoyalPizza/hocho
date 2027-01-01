#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Files and paths. Paths are UTF-8 with backslashes.

// Convert between UTF-8 and the UTF-16 that Windows wants.
std::wstring files_to_wide(std::string_view text);
std::string files_to_utf8(const wchar_t* text, int len = -1);

// Read a whole file as bytes. Returns false if it can't be read.
bool files_read(const std::string& path, std::string& content);

// Replace a file's content, through a temporary file so a crash can't leave half a file.
// Returns false if it can't be written; the old content is then still there.
bool files_write(const std::string& path, std::string_view content);

// Delete a file. Returns false if it can't be.
bool files_remove(const std::string& path);

// The time the file was last written, or 0 if it doesn't exist.
uint64_t files_write_time(const std::string& path);

// The full path of a path that may be relative to directory, with "." and ".." resolved.
std::string files_absolute(const std::string& directory, const std::string& path);

// The folder a path is in, without the last backslash.
std::string files_directory(const std::string& path);

// The last part of a path.
std::string files_name(const std::string& path);

// The part after the last dot of the name, lower case, or empty.
std::string files_extension(const std::string& path);

// Lower case, for comparing paths the way Windows does.
std::string files_key(const std::string& path);

struct FileEntry
{
    std::string path;
    uint64_t write_time = 0;
};

// Add every file below directory with one of these extensions (lower case). Skips folders
// that start with a dot. Returns false if the directory can't be read.
bool files_list(const std::string& directory, const std::vector<std::string>& extensions,
                std::vector<FileEntry>& entries);
