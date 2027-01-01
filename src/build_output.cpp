#include "build_output.hpp"

#include <algorithm>

static std::string without_colours(std::string_view text);
static bool read_number(std::string_view text, size_t& i, int& number);
static bool find_place(OutputLine& line);
static bool has_word(std::string_view text, std::string_view word);
static std::string_view trim(std::string_view text);

OutputLine build_output_parse(std::string_view text)
{
    OutputLine line;
    line.text = without_colours(text);
    bool has_place = find_place(line);
    std::string_view checked = has_place ? std::string_view(line.message) : line.text;
    size_t tool = checked.find(" : ");
    if (!has_place && tool != std::string_view::npos)
    {
        checked.remove_prefix(tool + 3); // LINK : fatal error LNK1104: ...
    }

    // "error" must come before the first ':' of the message, or a file called error.cpp and a
    // line like "0 errors" would count
    std::string_view head = checked.substr(0, checked.find(": "));
    bool is_head = head.size() < checked.size() || has_place;
    if (is_head && (has_word(head, "error") || has_word(head, "ERROR")))
    {
        line.kind = OutputKind::FAILURE;
    }
    else if (is_head && has_word(head, "warning"))
    {
        line.kind = OutputKind::WARNING;
    }
    return line;
}

// Take out escape sequences like ESC[31m.
static std::string without_colours(std::string_view text)
{
    std::string result;
    size_t i = 0;
    while (i < text.size())
    {
        if (text[i] == '\x1b' && i + 1 < text.size() && text[i + 1] == '[')
        {
            i += 2;
            while (i < text.size() && !(text[i] >= '@' && text[i] <= '~'))
            {
                i++;
            }
            i++;
            continue;
        }
        if (text[i] != '\r')
        {
            result += text[i];
        }
        i++;
    }
    return result;
}

static bool read_number(std::string_view text, size_t& i, int& number)
{
    constexpr int MAX_NUMBER = 100000000;
    size_t start = i;
    number = 0;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9' && number < MAX_NUMBER)
    {
        number = number * 10 + (text[i] - '0');
        i++;
    }
    return i > start;
}

// Look for path(12), path(12,5), path:12: or path:12:5: and what follows.
static bool find_place(OutputLine& line)
{
    std::string_view text = line.text;
    for (size_t i = 1; i < text.size(); i++)
    {
        if (text[i] != '(' && text[i] != ':')
        {
            continue;
        }
        size_t at = i + 1;
        int number = 0;
        int column = 0;
        bool has_column = false;
        if (!read_number(text, at, number) || number == 0)
        {
            continue;
        }
        if (text[i] == '(')
        {
            if (at < text.size() && text[at] == ',')
            {
                at++;
                has_column = read_number(text, at, column);
            }
            if (at >= text.size() || text[at] != ')')
            {
                continue;
            }
            at++;
        }
        else if (at < text.size() && text[at] == ':')
        {
            size_t after = at + 1;
            if (read_number(text, after, column))
            {
                has_column = true;
                at = after;
            }
        }
        else if (at < text.size())
        {
            continue;
        }

        // The path must look like one: a name with a dot and no characters paths can't have
        std::string_view path = trim(text.substr(0, i));
        size_t slash = path.find_last_of("\\/");
        std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
        bool is_path = name.find('.') != std::string_view::npos && name.back() != '.' &&
                       path.find_first_of("\"<>|*?(") == std::string_view::npos &&
                       path.find(": ") == std::string_view::npos;
        if (!is_path)
        {
            continue;
        }
        line.path = path;
        line.line = number - 1;
        line.column = has_column && column > 0 ? column - 1 : -1;
        std::string_view rest = text.substr(at);
        while (!rest.empty() && (rest[0] == ':' || rest[0] == ' '))
        {
            rest.remove_prefix(1);
        }
        line.message = rest;
        return true;
    }
    return false;
}

static bool has_word(std::string_view text, std::string_view word)
{
    size_t at = text.find(word);
    while (at != std::string_view::npos)
    {
        size_t after = at + word.size();
        bool is_start = at == 0 || text[at - 1] == ' ' || text[at - 1] == ':';
        bool is_end =
            after == text.size() || text[after] == ' ' || text[after] == ':' || text[after] == '[';
        if (is_start && is_end)
        {
            return true;
        }
        at = text.find(word, after);
    }
    return false;
}

static std::string_view trim(std::string_view text)
{
    size_t start = std::min(text.find_first_not_of(" \t"), text.size());
    size_t end = text.find_last_not_of(" \t");
    return end == std::string_view::npos ? std::string_view()
                                         : text.substr(start, end + 1 - start);
}
