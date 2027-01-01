#include "search.hpp"

#include "lexer.hpp"

#include <emmintrin.h>
#include <intrin.h>

#include <algorithm>
#include <cstring>

constexpr size_t MAX_LINE_SHOWN = 240;
constexpr int SCORE_LETTER = 1;
constexpr int SCORE_TOGETHER = 6;
constexpr int SCORE_WORD_START = 5;
constexpr int SCORE_IN_NAME = 4;
constexpr int SCORE_NAME_START = 20;
constexpr int SCORE_WHOLE_NAME = 40;

// The first and last letter of what is searched for, in both cases.
struct Candidates
{
    char first_lower = 0;
    char first_upper = 0;
    char last_lower = 0;
    char last_upper = 0;
    size_t last_offset = 0;
};

static char to_lower(char c);
static char to_upper(char c);
static bool is_match(const char* text, std::string_view needle, bool is_case_sensitive);
static void make_candidates(Candidates& candidates, std::string_view needle,
                            bool is_case_sensitive);
static const char* next_candidate(const char* from, const char* end, const Candidates& candidates);

void search_find(std::string_view text, std::string_view needle, const SearchOptions& options,
                 int max_count, std::vector<int>& positions)
{
    positions.clear();
    if (needle.empty() || needle.size() > text.size())
    {
        return;
    }
    const char* begin = text.data();
    const char* end = begin + text.size() - needle.size() + 1;
    Candidates candidates = {};
    make_candidates(candidates, needle, options.is_case_sensitive);
    const char* at = next_candidate(begin, end, candidates);
    while (at != nullptr && (int)positions.size() < max_count)
    {
        bool is_found = is_match(at, needle, options.is_case_sensitive);
        if (is_found && options.is_whole_word)
        {
            size_t start = (size_t)(at - begin);
            size_t after = start + needle.size();
            is_found = (start == 0 || !lexer_is_name(text[start - 1])) &&
                       (after == text.size() || !lexer_is_name(text[after]));
        }
        if (is_found)
        {
            positions.push_back((int)(at - begin));
        }
        at = next_candidate(at + (is_found ? needle.size() : 1), end, candidates);
    }
}

int search_score_path(std::string_view path, std::string_view typed)
{
    size_t slash = path.find_last_of("\\/");
    size_t name_start = slash == std::string_view::npos ? 0 : slash + 1;
    std::string_view name = path.substr(name_start);
    std::string_view base = name.substr(0, name.find_last_of('.'));

    // The file name alone first, then the whole path
    for (int attempt = 0; attempt < 2; attempt++)
    {
        size_t from = attempt == 0 ? name_start : 0;
        int score = 0;
        bool is_together = false;
        size_t i = from;
        size_t matched = 0;
        while (i < path.size() && matched < typed.size())
        {
            char wanted = to_lower(typed[matched]);
            if (wanted == ' ')
            {
                matched++;
                continue;
            }
            wanted = wanted == '/' ? '\\' : wanted;
            if (to_lower(path[i]) != wanted)
            {
                is_together = false;
                i++;
                continue;
            }
            bool is_word_start =
                i == 0 || !lexer_is_name(path[i - 1]) || path[i - 1] == '_' ||
                (path[i] >= 'A' && path[i] <= 'Z' && path[i - 1] >= 'a' && path[i - 1] <= 'z');
            score += SCORE_LETTER + (is_together ? SCORE_TOGETHER : 0) +
                     (is_word_start ? SCORE_WORD_START : 0) +
                     (i >= name_start ? SCORE_IN_NAME : 0);
            is_together = true;
            matched++;
            i++;
        }
        if (matched < typed.size())
        {
            continue;
        }
        if (name.size() >= typed.size() && is_match(name.data(), typed, false))
        {
            score += SCORE_NAME_START;
            score +=
                base.size() == typed.size() || name.size() == typed.size() ? SCORE_WHOLE_NAME : 0;
        }
        return score * 64 - (int)std::min(path.size(), (size_t)63); // shorter paths first
    }
    return -1;
}

void search_hits(std::string_view text, const std::vector<int>& positions, int len,
                 std::vector<SearchHit>& hits)
{
    int line = 0;
    size_t line_start = 0;
    for (int position : positions)
    {
        size_t newline = text.find('\n', line_start);
        while (newline != std::string_view::npos && newline < (size_t)position)
        {
            line++;
            line_start = newline + 1;
            newline = text.find('\n', line_start);
        }
        size_t line_end = std::min(newline, text.size());
        std::string_view shown = text.substr(line_start, line_end - line_start);
        size_t indent = std::min(shown.find_first_not_of(" \t"), (size_t)position - line_start);
        size_t column = (size_t)position - line_start;
        size_t from = column - indent > MAX_LINE_SHOWN / 2 ? column - MAX_LINE_SHOWN / 2 : indent;
        shown = shown.substr(from, MAX_LINE_SHOWN);
        while (!shown.empty() && shown.back() == '\r')
        {
            shown.remove_suffix(1);
        }
        SearchHit hit;
        hit.line = line;
        hit.column = (int)column;
        hit.len = len;
        hit.text = shown;
        hit.text_column = (int)(column - from);
        hits.push_back(std::move(hit));
    }
}

static char to_lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

static char to_upper(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

static bool is_match(const char* text, std::string_view needle, bool is_case_sensitive)
{
    if (is_case_sensitive)
    {
        return memcmp(text, needle.data(), needle.size()) == 0;
    }
    for (size_t i = 0; i < needle.size(); i++)
    {
        if (to_lower(text[i]) != to_lower(needle[i]))
        {
            return false;
        }
    }
    return true;
}

static void make_candidates(Candidates& candidates, std::string_view needle,
                            bool is_case_sensitive)
{
    char first = needle.front();
    char last = needle.back();
    candidates.first_lower = is_case_sensitive ? first : to_lower(first);
    candidates.first_upper = is_case_sensitive ? first : to_upper(first);
    candidates.last_lower = is_case_sensitive ? last : to_lower(last);
    candidates.last_upper = is_case_sensitive ? last : to_upper(last);
    candidates.last_offset = needle.size() - 1;
}

// The next place where both the first and the last letter fit, or nullptr. Looks at 16 places
// at a time: this is where a search spends its time.
static const char* next_candidate(const char* from, const char* end, const Candidates& candidates)
{
    const __m128i first_lower = _mm_set1_epi8(candidates.first_lower);
    const __m128i first_upper = _mm_set1_epi8(candidates.first_upper);
    const __m128i last_lower = _mm_set1_epi8(candidates.last_lower);
    const __m128i last_upper = _mm_set1_epi8(candidates.last_upper);
    while (from + sizeof(__m128i) <= end)
    {
        __m128i first = _mm_loadu_si128((const __m128i*)from);
        __m128i last = _mm_loadu_si128((const __m128i*)(from + candidates.last_offset));
        __m128i is_first =
            _mm_or_si128(_mm_cmpeq_epi8(first, first_lower), _mm_cmpeq_epi8(first, first_upper));
        __m128i is_last =
            _mm_or_si128(_mm_cmpeq_epi8(last, last_lower), _mm_cmpeq_epi8(last, last_upper));
        unsigned long fits = (unsigned long)_mm_movemask_epi8(_mm_and_si128(is_first, is_last));
        if (fits != 0)
        {
            unsigned long index = 0;
            _BitScanForward(&index, fits);
            return from + index;
        }
        from += sizeof(__m128i);
    }
    while (from < end)
    {
        char first = *from;
        char last = from[candidates.last_offset];
        bool is_fitting = (first == candidates.first_lower || first == candidates.first_upper) &&
                          (last == candidates.last_lower || last == candidates.last_upper);
        if (is_fitting)
        {
            return from;
        }
        from++;
    }
    return nullptr;
}
