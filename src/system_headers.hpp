#pragma once

#include <string>
#include <vector>

// Where Windows' own headers are on this PC: the newest Windows SDK. Hocho reads the ones a
// project includes, so that it knows RECT and CreateFileW like the project's own names.

// The folders to look in, or none if there is no SDK. Looks it up once.
const std::vector<std::string>& system_headers_folders();

// The places a header could be, for the name in #include <name>.
std::vector<std::string> system_headers_candidates(const std::string& name);
