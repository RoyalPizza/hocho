#include "lexer.hpp"

#include <algorithm>
#include <array>

constexpr int KIND_BITS = 3;
constexpr uint32_t KIND_MASK = (1u << KIND_BITS) - 1;
constexpr uint32_t HASH_START = 2166136261u; // FNV-1a
constexpr uint32_t HASH_FACTOR = 16777619u;

// Both sorted, for binary search
constexpr std::array KEYWORDS = {
    std::string_view("alignas"),     std::string_view("alignof"),
    std::string_view("asm"),         std::string_view("break"),
    std::string_view("case"),        std::string_view("catch"),
    std::string_view("class"),       std::string_view("co_await"),
    std::string_view("co_return"),   std::string_view("co_yield"),
    std::string_view("concept"),     std::string_view("const"),
    std::string_view("const_cast"),  std::string_view("consteval"),
    std::string_view("constexpr"),   std::string_view("constinit"),
    std::string_view("continue"),    std::string_view("decltype"),
    std::string_view("default"),     std::string_view("delete"),
    std::string_view("do"),          std::string_view("dynamic_cast"),
    std::string_view("else"),        std::string_view("enum"),
    std::string_view("explicit"),    std::string_view("export"),
    std::string_view("extern"),      std::string_view("false"),
    std::string_view("for"),         std::string_view("friend"),
    std::string_view("goto"),        std::string_view("if"),
    std::string_view("inline"),      std::string_view("mutable"),
    std::string_view("namespace"),   std::string_view("new"),
    std::string_view("noexcept"),    std::string_view("nullptr"),
    std::string_view("operator"),    std::string_view("private"),
    std::string_view("protected"),   std::string_view("public"),
    std::string_view("register"),    std::string_view("reinterpret_cast"),
    std::string_view("requires"),    std::string_view("restrict"),
    std::string_view("return"),      std::string_view("sizeof"),
    std::string_view("static"),      std::string_view("static_assert"),
    std::string_view("static_cast"), std::string_view("struct"),
    std::string_view("switch"),      std::string_view("template"),
    std::string_view("this"),        std::string_view("thread_local"),
    std::string_view("throw"),       std::string_view("true"),
    std::string_view("try"),         std::string_view("typedef"),
    std::string_view("typeid"),      std::string_view("typename"),
    std::string_view("union"),       std::string_view("using"),
    std::string_view("virtual"),     std::string_view("volatile"),
    std::string_view("while")
};
constexpr std::array TYPE_KEYWORDS = {
    std::string_view("auto"),     std::string_view("bool"),     std::string_view("char"),
    std::string_view("char16_t"), std::string_view("char32_t"), std::string_view("char8_t"),
    std::string_view("double"),   std::string_view("float"),    std::string_view("int"),
    std::string_view("long"),     std::string_view("short"),    std::string_view("signed"),
    std::string_view("unsigned"), std::string_view("void"),     std::string_view("wchar_t")
};

static LexState make_state(LexStateKind kind, uint32_t hash = 0);
static uint32_t hash_delimiter(std::string_view delimiter);
static bool is_digit(char c);
static bool is_space(char c);
static TokenKind word_kind(std::string_view word);
static int find_string_end(std::string_view line, int start, char quote);
static int find_raw_string_end(std::string_view line, int start, uint32_t hash);
static int find_number_end(std::string_view line, int start);
static bool is_string_prefix(std::string_view word, bool& is_raw);

LexState lexer_line(std::string_view line, LexState state, std::vector<Token>& tokens)
{
    while (!line.empty() && line.back() == '\r')
    {
        line.remove_suffix(1);
    }
    int len = (int)line.size();
    bool is_continued = len > 0 && line[len - 1] == '\\';
    int i = 0;
    bool is_in_directive = false;

    // What the line before left open
    switch ((LexStateKind)(state.value & KIND_MASK))
    {
        case LexStateKind::NORMAL:
            break;

        case LexStateKind::BLOCK_COMMENT:
        {
            size_t end = line.find("*/");
            if (end == std::string_view::npos)
            {
                tokens.push_back({ 0, len, TokenKind::COMMENT, false });
                return state;
            }
            i = (int)end + 2;
            tokens.push_back({ 0, i, TokenKind::COMMENT, false });
            break;
        }

        case LexStateKind::LINE_COMMENT:
            tokens.push_back({ 0, len, TokenKind::COMMENT, false });
            return is_continued ? state : LexState{};

        case LexStateKind::STRING:
            i = find_string_end(line, 0, '"');
            tokens.push_back({ 0, i, TokenKind::STRING, false });
            if (i == len && is_continued)
            {
                return state;
            }
            break;

        case LexStateKind::RAW_STRING:
            i = find_raw_string_end(line, 0, state.value >> KIND_BITS);
            if (i < 0)
            {
                tokens.push_back({ 0, len, TokenKind::STRING, false });
                return state;
            }
            tokens.push_back({ 0, i, TokenKind::STRING, false });
            break;

        case LexStateKind::DIRECTIVE:
            is_in_directive = true;
            break;
    }

    bool is_first = i == 0 && !is_in_directive;
    bool is_include = false;
    while (i < len)
    {
        char c = line[i];
        int start = i;
        if (is_space(c))
        {
            i++;
            continue;
        }

        if (c == '#' && is_first)
        {
            i++;
            while (i < len && is_space(line[i]))
            {
                i++;
            }
            int word = i;
            while (i < len && lexer_is_name(line[i]))
            {
                i++;
            }
            is_include = line.substr(word, (size_t)(i - word)) == "include";
            is_in_directive = true;
            is_first = false;
            tokens.push_back({ start, i - start, TokenKind::DIRECTIVE, true });
            continue;
        }
        is_first = false;

        if (c == '/' && i + 1 < len && line[i + 1] == '/')
        {
            tokens.push_back({ start, len - start, TokenKind::COMMENT, is_in_directive });
            return is_continued ? make_state(LexStateKind::LINE_COMMENT) : LexState{};
        }
        if (c == '/' && i + 1 < len && line[i + 1] == '*')
        {
            size_t end = line.find("*/", (size_t)i + 2);
            if (end == std::string_view::npos)
            {
                tokens.push_back({ start, len - start, TokenKind::COMMENT, is_in_directive });
                return make_state(LexStateKind::BLOCK_COMMENT);
            }
            i = (int)end + 2;
            tokens.push_back({ start, i - start, TokenKind::COMMENT, is_in_directive });
            continue;
        }
        if (is_include && c == '<')
        {
            size_t end = line.find('>', (size_t)i);
            i = end == std::string_view::npos ? len : (int)end + 1;
            tokens.push_back({ start, i - start, TokenKind::STRING, true });
            continue;
        }
        if (is_digit(c) || (c == '.' && i + 1 < len && is_digit(line[i + 1])))
        {
            i = find_number_end(line, i);
            tokens.push_back({ start, i - start, TokenKind::NUMBER, is_in_directive });
            continue;
        }

        bool is_raw = false;
        if (lexer_is_name(c))
        {
            while (i < len && lexer_is_name(line[i]))
            {
                i++;
            }
            std::string_view word = line.substr(start, (size_t)(i - start));
            bool is_quote = i < len && (line[i] == '"' || line[i] == '\'');
            if (!is_quote || !is_string_prefix(word, is_raw))
            {
                tokens.push_back({ start, i - start, word_kind(word), is_in_directive });
                continue;
            }
            c = line[i]; // u8"..." and the like: the prefix belongs to the string
        }
        if (c == '"' && is_raw)
        {
            size_t open = line.find('(', (size_t)i);
            if (open == std::string_view::npos)
            {
                open = (size_t)len;
            }
            uint32_t hash = hash_delimiter(line.substr(i + 1, open - (size_t)i - 1));
            i = open < (size_t)len ? find_raw_string_end(line, (int)open + 1, hash) : -1;
            if (i < 0)
            {
                tokens.push_back({ start, len - start, TokenKind::STRING, is_in_directive });
                return make_state(LexStateKind::RAW_STRING, hash);
            }
            tokens.push_back({ start, i - start, TokenKind::STRING, is_in_directive });
            continue;
        }
        if (c == '"' || c == '\'')
        {
            i = find_string_end(line, i + 1, c);
            TokenKind kind = c == '"' ? TokenKind::STRING : TokenKind::CHARACTER;
            tokens.push_back({ start, i - start, kind, is_in_directive });
            bool is_closed = i - start >= 2 && line[i - 1] == c;
            if (c == '"' && i == len && is_continued && !is_closed)
            {
                return make_state(LexStateKind::STRING);
            }
            continue;
        }

        bool is_pair =
            i + 1 < len && ((c == ':' && line[i + 1] == ':') || (c == '-' && line[i + 1] == '>'));
        i += is_pair ? 2 : 1;
        tokens.push_back({ start, i - start, TokenKind::PUNCTUATION, is_in_directive });
    }
    return is_in_directive && is_continued ? make_state(LexStateKind::DIRECTIVE) : LexState{};
}

bool lexer_is_name(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || (unsigned char)c >= 0x80;
}

static LexState make_state(LexStateKind kind, uint32_t hash)
{
    return { (uint32_t)kind | (hash << KIND_BITS) };
}

// Only as many bits as fit in a LexState beside the kind.
static uint32_t hash_delimiter(std::string_view delimiter)
{
    uint32_t hash = HASH_START;
    for (char c : delimiter)
    {
        hash = (hash ^ (unsigned char)c) * HASH_FACTOR;
    }
    return (hash << KIND_BITS) >> KIND_BITS;
}

static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v';
}

static TokenKind word_kind(std::string_view word)
{
    if (word[0] < 'a' || word[0] > 'z')
    {
        return TokenKind::IDENTIFIER;
    }
    if (std::binary_search(KEYWORDS.begin(), KEYWORDS.end(), word))
    {
        return TokenKind::KEYWORD;
    }
    if (std::binary_search(TYPE_KEYWORDS.begin(), TYPE_KEYWORDS.end(), word))
    {
        return TokenKind::TYPE_KEYWORD;
    }
    return TokenKind::IDENTIFIER;
}

// Just past the closing quote, or the end of the line.
static int find_string_end(std::string_view line, int start, char quote)
{
    int len = (int)line.size();
    for (int i = start; i < len; i++)
    {
        if (line[i] == '\\')
        {
            i++;
        }
        else if (line[i] == quote)
        {
            return i + 1;
        }
    }
    return len;
}

// Just past )delimiter", or -1 if it isn't on this line.
static int find_raw_string_end(std::string_view line, int start, uint32_t hash)
{
    size_t close = line.find(')', (size_t)start);
    while (close != std::string_view::npos)
    {
        size_t quote = line.find('"', close);
        if (quote == std::string_view::npos)
        {
            return -1;
        }
        if (hash_delimiter(line.substr(close + 1, quote - close - 1)) == hash)
        {
            return (int)quote + 1;
        }
        close = line.find(')', close + 1);
    }
    return -1;
}

static int find_number_end(std::string_view line, int start)
{
    int len = (int)line.size();
    int i = start + 1;
    while (i < len)
    {
        char c = line[i];
        char before = line[i - 1];
        bool is_exponent_sign =
            (c == '+' || c == '-') &&
            (before == 'e' || before == 'E' || before == 'p' || before == 'P') &&
            !(before == 'e' && line.substr(start, 2) == "0x");
        bool is_separator = c == '\'' && i + 1 < len && lexer_is_name(line[i + 1]);
        if (!lexer_is_name(c) && c != '.' && !is_exponent_sign && !is_separator)
        {
            break;
        }
        i++;
    }
    return i;
}

static bool is_string_prefix(std::string_view word, bool& is_raw)
{
    is_raw = word.back() == 'R';
    if (is_raw)
    {
        word.remove_suffix(1);
    }
    return word.empty() || word == "L" || word == "u" || word == "U" || word == "u8";
}
