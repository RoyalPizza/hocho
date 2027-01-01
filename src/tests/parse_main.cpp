#include "files.hpp"
#include "lexer.hpp"
#include "log.hpp"
#include "parser.hpp"
#include "resolver.hpp"
#include "symbol_index.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// hocho_parse [--list] <folder or file>...   what the parser finds, and how fast
// hocho_parse --fuzz <folder>...             feeds it cut and damaged files; must not crash
// hocho_parse --members <folder>...          how many a.b and a->b autocomplete would have known

constexpr int MEMBER_STEP = 3;  // check every third
constexpr int FUZZ_ROUNDS = 12; // per file
constexpr const char* KIND_NAMES[] = { "namespace", "struct",   "enum",   "enum member", "typedef",
                                       "function",  "variable", "member", "macro" };
constexpr int KIND_COUNT = 9;

static double now_ms();
static void check_members(const std::vector<FileEntry>& entries);
static void list_symbols(const std::string& path, const FileSymbols& file);
static void fuzz(const std::string& text, FileSymbols& file);

int main(int argc, char** argv)
{
    bool is_list = false;
    bool is_fuzz = false;
    bool is_members = false;
    std::vector<FileEntry> entries;
    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "--list") == 0)
        {
            is_list = true;
        }
        else if (strcmp(argv[i], "--members") == 0)
        {
            is_members = true;
        }
        else if (strcmp(argv[i], "--fuzz") == 0)
        {
            is_fuzz = true;
        }
        else if (!files_list(argv[i], { "c", "cpp", "cc", "h", "hpp", "inl" }, entries))
        {
            entries.push_back({ argv[i], 0 });
        }
    }

    if (is_members)
    {
        check_members(entries);
        return 0;
    }

    long long bytes = 0;
    long long lines = 0;
    double time = 0;
    double slowest = 0;
    std::string slowest_path;
    int counts[KIND_COUNT] = {};
    for (const FileEntry& entry : entries)
    {
        std::string text;
        if (!files_read(entry.path, text))
        {
            log_error("can't read %s", entry.path.c_str());
            continue;
        }
        FileSymbols file;
        if (is_fuzz)
        {
            fuzz(text, file);
            continue;
        }
        double start = now_ms();
        parser_parse(text, file);
        double taken = now_ms() - start;
        time += taken;
        if (taken > slowest)
        {
            slowest = taken;
            slowest_path = entry.path;
        }
        bytes += (long long)text.size();
        lines += std::count(text.begin(), text.end(), '\n');
        for (const Symbol& symbol : file.symbols)
        {
            counts[(int)symbol.kind]++;
        }
        if (is_list)
        {
            list_symbols(entry.path, file);
        }
    }

    log_output("%d files, %lld lines, %.1f MB, %.1f ms on one thread", (int)entries.size(), lines,
               (double)bytes / 1e6, time);
    if (time > 0)
    {
        log_output("%.1f million lines per second; slowest file %.2f ms: %s",
                   (double)lines / time / 1e3, slowest, slowest_path.c_str());
    }
    for (int i = 0; i < KIND_COUNT; i++)
    {
        log_output("%8d %s", counts[i], KIND_NAMES[i]);
    }
    return 0;
}

// For members in the code, ask for suggestions as if typing had just reached them.
static void check_members(const std::vector<FileEntry>& entries)
{
    SymbolIndex index;
    for (const FileEntry& entry : entries)
    {
        std::string text;
        FileSymbols file;
        files_read(entry.path, text);
        text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
        parser_parse(text, file);
        symbol_index_set_file(index, entry.path, 1, std::move(file));
    }

    int known = 0;
    int unknown = 0;
    double time = 0.0;
    double longest = 0.0;
    std::string scratch;
    std::vector<Token> tokens;
    for (const FileEntry& entry : entries)
    {
        std::string content;
        files_read(entry.path, content);
        content.erase(std::remove(content.begin(), content.end(), '\r'), content.end());
        TextBuffer buffer;
        text_buffer_load(buffer, content);
        LexState state;
        int seen = 0;
        for (int line = 0; line < text_buffer_line_count(buffer); line++)
        {
            tokens.clear();
            std::string text(text_buffer_line(buffer, line, scratch));
            state = lexer_line(text, state, tokens);
            for (size_t i = 2; i < tokens.size(); i++)
            {
                std::string_view before = std::string_view(text).substr(
                    (size_t)tokens[i - 1].start, (size_t)tokens[i - 1].len);
                bool is_member = tokens[i].kind == TokenKind::IDENTIFIER &&
                                 !tokens[i].is_in_directive && (before == "." || before == "->") &&
                                 tokens[i - 2].start + tokens[i - 2].len == tokens[i - 1].start;
                if (!is_member || seen++ % MEMBER_STEP != 0)
                {
                    continue;
                }
                CodeContext context;
                context.index = &index;
                context.buffer = &buffer;
                // With one letter typed, as the list stops at a few hundred names
                context.cursor = text_buffer_line_start(buffer, line) + tokens[i].start + 1;
                context.path = entry.path;
                std::vector<Suggestion> suggestions;
                int start = 0;
                double began = now_ms();
                resolver_complete(context, suggestions, start);
                double taken = now_ms() - began;
                time += taken;
                longest = std::max(longest, taken);
                std::string name = text.substr((size_t)tokens[i].start, (size_t)tokens[i].len);
                bool is_known = false;
                for (const Suggestion& suggestion : suggestions)
                {
                    is_known = is_known || suggestion.text == name;
                }
                known += is_known ? 1 : 0;
                unknown += is_known ? 0 : 1;
                if (!is_known)
                {
                    log_output("%s:%d: %s%s: %s", entry.path.c_str(), line + 1,
                               suggestions.empty() ? "no idea of " : "wrong type for ",
                               name.c_str(), text.c_str());
                }
            }
        }
    }
    int count = std::max(known + unknown, 1);
    log_output("%d of %d members known: %.1f%%; %.2f ms each, %.2f ms at most", known, count,
               100.0 * known / count, time / count, longest);
}

static double now_ms()
{
    LARGE_INTEGER frequency;
    LARGE_INTEGER counter;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return (double)counter.QuadPart * 1000.0 / (double)frequency.QuadPart;
}

static void list_symbols(const std::string& path, const FileSymbols& file)
{
    for (const Symbol& symbol : file.symbols)
    {
        std::string name(parser_text(file, symbol.name));
        std::string container(parser_text(file, symbol.container));
        std::string signature(parser_text(file, symbol.signature));
        std::string type(parser_text(file, symbol.type));
        log_output("%s:%d: %s%s %s%s%s [%s] %s", path.c_str(), symbol.line + 1,
                   KIND_NAMES[(int)symbol.kind], symbol.is_definition ? "" : " (declared)",
                   container.c_str(), container.empty() ? "" : "::", name.c_str(), type.c_str(),
                   signature.c_str());
    }
}

// Cut the file short, or scatter brackets and quotes through it, and parse what is left.
static void fuzz(const std::string& text, FileSymbols& file)
{
    constexpr char JUNK[] = "{}()[]<>;:,\"'#\\\n*&=~/";
    std::vector<Local> locals;
    for (int round = 0; round < FUZZ_ROUNDS && !text.empty(); round++)
    {
        std::string broken = text;
        size_t place = ((size_t)rand() * RAND_MAX + (size_t)rand()) % broken.size();
        if (round % 2 == 0)
        {
            broken.resize(place);
        }
        for (int i = 0; i < round * 4 && !broken.empty(); i++)
        {
            size_t at = ((size_t)rand() * RAND_MAX + (size_t)rand()) % broken.size();
            broken[at] = JUNK[(size_t)rand() % (sizeof(JUNK) - 1)];
        }
        parser_parse(broken, file);
        for (const Symbol& symbol : file.symbols)
        {
            if (symbol.start < 0 || symbol.body_end < symbol.body_start ||
                symbol.body_end > (int)broken.size() || symbol.parent >= (int)file.symbols.size())
            {
                log_error("bad symbol %s", std::string(parser_text(file, symbol.name)).c_str());
                exit(1);
            }
        }
        size_t from = place / 2;
        parser_locals(std::string_view(broken).substr(std::min(from, broken.size())), locals);
    }
}
