#pragma once

#include <string>
#include <string_view>
#include <vector>

// Searching text and file names.

struct SearchOptions
{
    bool is_case_sensitive = false;
    bool is_whole_word = false;
};

// Every place needle is in text, without overlaps, up to max_count.
void search_find(std::string_view text, std::string_view needle, const SearchOptions& options,
                 int max_count, std::vector<int>& positions);

// How well typed fits a path: its letters must all be there, in order. Higher is better, and
// letters together, at the start of words, and in the file name count more. -1: doesn't fit.
int search_score_path(std::string_view path, std::string_view typed);

struct SearchHit
{
    int line = 0;
    int column = 0; // in bytes
    int len = 0;
    std::string text;    // the line, without the space before it
    int text_column = 0; // of the match in text
};

// Turn places in a text into lines to show.
void search_hits(std::string_view text, const std::vector<int>& positions, int len,
                 std::vector<SearchHit>& hits);
