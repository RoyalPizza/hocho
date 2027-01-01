#include "files.hpp"
#include "lexer.hpp"
#include "log.hpp"
#include "parser.hpp"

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

constexpr int FUZZ_ROUNDS = 12; // per file
constexpr const char* KIND_NAMES[] = { "namespace", "struct",   "enum",   "enum member", "typedef",
                                       "function",  "variable", "member", "macro" };
constexpr int KIND_COUNT = 9;

static double now_ms();
static void list_symbols(const std::string& path, const FileSymbols& file);
static void fuzz(const std::string& text, FileSymbols& file);

int main(int argc, char** argv)
{
    bool is_list = false;
    bool is_fuzz = false;
    std::vector<FileEntry> entries;
    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "--list") == 0)
        {
            is_list = true;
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
