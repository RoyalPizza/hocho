#include "build_output.hpp"
#include "document.hpp"
#include "files.hpp"
#include "lexer.hpp"
#include "log.hpp"
#include "markdown.hpp"
#include "parser.hpp"
#include "project.hpp"
#include "resolver.hpp"
#include "search.hpp"
#include "symbol_index.hpp"
#include "text_buffer.hpp"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <string>
#include <vector>

static int check_count = 0;
static int failure_count = 0;

static void check(bool is_ok, const char* what, const std::string& detail = "");
static void test_text_buffer();
static void test_text_buffer_random();
static void test_document_random();
static void test_index_random();
static void test_lexer();
static void test_parser();
static void test_resolver();
static void test_search();
static void test_build_output();
static void test_project();
static void test_files();
static void test_markdown();

int main()
{
    test_text_buffer();
    test_text_buffer_random();
    test_document_random();
    test_index_random();
    test_lexer();
    test_parser();
    test_resolver();
    test_search();
    test_build_output();
    test_project();
    test_files();
    test_markdown();
    log_output("%d checks, %d failed", check_count, failure_count);
    return failure_count == 0 ? 0 : 1;
}

static void check(bool is_ok, const char* what, const std::string& detail)
{
    check_count++;
    if (!is_ok)
    {
        failure_count++;
        log_output("FAILED: %s  %s", what, detail.c_str());
    }
}

// -------------------------------------------------------------------------

static void test_text_buffer()
{
    TextBuffer buffer;
    text_buffer_load(buffer, "\xEF\xBB\xBFone\r\ntwo\r\n");
    check(text_buffer_text(buffer) == "one\ntwo\n", "crlf is taken out");
    check(text_buffer_line_count(buffer) == 3, "line count");
    check(text_buffer_file(buffer) == "\xEF\xBB\xBFone\r\ntwo\r\n", "crlf and bom are put back");
    text_buffer_load(buffer, "one\r\ntwo\nthree\r");
    check(text_buffer_file(buffer) == "one\r\ntwo\nthree\r", "mixed line ends are kept");

    // Typing a word is undone at once, and the space after it starts a new step
    text_buffer_load(buffer, "");
    int position = 0;
    for (char c : std::string("int x"))
    {
        text_buffer_replace(buffer, position, position, std::string_view(&c, 1), true);
        position++;
    }
    check(text_buffer_is_modified(buffer), "modified after typing");
    text_buffer_undo(buffer, position);
    check(text_buffer_text(buffer) == "int ", "undo takes back a word", text_buffer_text(buffer));
    text_buffer_undo(buffer, position);
    check(text_buffer_text(buffer).empty(), "undo takes back the rest");
    check(!text_buffer_is_modified(buffer), "undone to the saved state");
    check(!text_buffer_undo(buffer, position), "nothing left to undo");
    text_buffer_redo(buffer, position);
    text_buffer_redo(buffer, position);
    check(text_buffer_text(buffer) == "int x" && position == 5, "redo");

    // Backspace over typed text, then past it
    text_buffer_load(buffer, "ab");
    text_buffer_replace(buffer, 2, 2, "c", true);
    text_buffer_replace(buffer, 2, 3, "", true);
    text_buffer_replace(buffer, 1, 2, "", true);
    check(text_buffer_text(buffer) == "a", "backspace");
    while (text_buffer_undo(buffer, position))
    {
    }
    check(text_buffer_text(buffer) == "ab", "undo backspace", text_buffer_text(buffer));

    // Saving splits typing, so undo can get back to the saved state
    text_buffer_load(buffer, "");
    text_buffer_replace(buffer, 0, 0, "a", true);
    text_buffer_mark_saved(buffer);
    text_buffer_replace(buffer, 1, 1, "b", true);
    text_buffer_undo(buffer, position);
    check(!text_buffer_is_modified(buffer) && text_buffer_text(buffer) == "a", "saved state");
    text_buffer_undo(buffer, position);
    text_buffer_replace(buffer, 0, 0, "z");
    check(text_buffer_is_modified(buffer), "the saved state is gone after a new edit");

    text_buffer_load(buffer, "1\n2\n3");
    text_buffer_begin_group(buffer);
    text_buffer_replace(buffer, 4, 4, "\t");
    text_buffer_replace(buffer, 2, 2, "\t");
    text_buffer_end_group(buffer);
    text_buffer_undo(buffer, position);
    check(text_buffer_text(buffer) == "1\n2\n3", "a group is undone at once");
}

// Thousands of random edits, compared with the same edits on a plain string.
static void test_text_buffer_random()
{
    srand(1);
    TextBuffer buffer;
    std::string model = "first\nsecond\n\nfourth";
    text_buffer_load(buffer, model);
    std::vector<std::string> history = { model };
    bool is_same = true;
    for (int round = 0; round < 4000 && is_same; round++)
    {
        int size = (int)model.size();
        int start = rand() % (size + 1);
        int end = std::min(size, start + (rand() % 4 == 0 ? rand() % 60 : 0));
        std::string text;
        for (int i = rand() % 30; i > 0; i--)
        {
            text += "ab \nx"[rand() % 5];
        }
        if (start == end && text.empty())
        {
            continue;
        }
        text_buffer_replace(buffer, start, end, text);
        model.replace((size_t)start, (size_t)(end - start), text);
        history.push_back(model);

        std::string scratch;
        std::string joined;
        for (int line = 0; line < text_buffer_line_count(buffer); line++)
        {
            joined += line > 0 ? "\n" : "";
            joined += text_buffer_line(buffer, line, scratch);
            is_same =
                is_same && text_buffer_line_of(buffer, text_buffer_line_end(buffer, line)) == line;
        }
        is_same = is_same && text_buffer_text(buffer) == model && joined == model;
    }
    check(is_same, "random edits");
    int position = 0;
    for (size_t i = history.size() - 1; i-- > 0 && is_same;)
    {
        text_buffer_undo(buffer, position);
        is_same = text_buffer_text(buffer) == history[i];
    }
    check(is_same, "random undo");
    for (size_t i = 1; i < history.size() && is_same; i++)
    {
        text_buffer_redo(buffer, position);
        is_same = text_buffer_text(buffer) == history[i];
    }
    check(is_same, "random redo");
}

// -------------------------------------------------------------------------

static std::string random_code()
{
    constexpr const char* PARTS[] = { "{",        "}",        "\n",       "\n",   "int a;",
                                      "/*",       "*/",       "//",       "\"",   "x",
                                      " ",        "void f()", "struct B", ";",    "(",
                                      ")",        "R\"(",     ")\"",      "\\\n", "#if A\n",
                                      "#endif\n", "a.b",      "'" };
    std::string text;
    for (int i = rand() % 12; i > 0; i--)
    {
        text += PARTS[(size_t)rand() % std::size(PARTS)];
    }
    return text;
}

// Edit a document at random, now and then parsing it late, and check what is kept per line.
static void test_document_random()
{
    srand(2);
    std::string path = files_absolute("", "obj\\test\\document.cpp");
    std::string start;
    for (int i = 0; i < 40; i++)
    {
        start += "void f" + std::to_string(i) + "()\n{\n    int a;\n}\n";
    }
    files_write(path, start);
    Document document;
    std::string error;
    check(document_load(document, path, error), "load", error);

    bool are_states_right = true;
    bool is_map_right = true;
    for (int round = 0; round < 3000; round++)
    {
        int size = text_buffer_size(document.buffer);
        int edit_count = 1 + rand() % 3;
        std::string parsed = text_buffer_text(document.buffer);
        size_t change_count = document.buffer.changes.size();
        bool is_parse = rand() % 4 == 0;
        for (int i = 0; i < edit_count; i++)
        {
            size = text_buffer_size(document.buffer);
            int from = rand() % (size + 1);
            int to = std::min(size, from + (rand() % 3 == 0 ? rand() % 40 : 0));
            text_buffer_replace(document.buffer, from, to, random_code());
        }
        document_update(document);
        if (is_parse)
        {
            FileSymbols symbols;
            std::vector<LexState> states;
            std::vector<Fold> folds;
            parser_parse(parsed, symbols, &states);
            document_find_folds(symbols, folds);
            document_set_parsed(document, std::move(folds), std::move(states), 0, change_count);

            // Text before and after all the edits is where the map says
            const EditedRange& edited = document.edited;
            std::string now = text_buffer_text(document.buffer);
            is_map_right =
                is_map_right &&
                now.substr(0, (size_t)edited.start) == parsed.substr(0, (size_t)edited.start) &&
                now.substr((size_t)edited.new_end) == parsed.substr((size_t)edited.old_end);
        }

        int line_count = text_buffer_line_count(document.buffer);
        document_line_state(document, line_count - 1);
        LexState state;
        std::vector<Token> tokens;
        std::string scratch;
        for (int line = 0; line < line_count && are_states_right; line++)
        {
            are_states_right = document.line_states[(size_t)line].value == state.value;
            tokens.clear();
            state = lexer_line(text_buffer_line(document.buffer, line, scratch), state, tokens);
        }
    }
    check(are_states_right, "line states after random edits");
    check(is_map_right, "places after random edits");
}

// Replace files in the index at random: it must end up like one filled fresh.
static void test_index_random()
{
    srand(3);
    SymbolIndex index;
    std::vector<std::string> texts(6);
    bool is_right = true;
    for (int round = 0; round < 500 && is_right; round++)
    {
        size_t file = (size_t)rand() % texts.size();
        std::string& text = texts[file];
        text.clear();
        for (int i = rand() % 12; i > 0; i--)
        {
            text += "int name_" + std::to_string(rand() % 30) + ";\n";
        }
        FileSymbols symbols;
        parser_parse(text, symbols);
        symbol_index_set_file(index, "file" + std::to_string(file), 1, std::move(symbols));

        int total = 0;
        for (int name = 0; name < 30; name++)
        {
            std::string wanted = "name_" + std::to_string(name);
            const std::vector<SymbolRef>* refs = symbol_index_find(index, wanted);
            int count = 0;
            for (const std::string& each : texts)
            {
                size_t at = each.find(wanted + ";");
                while (at != std::string::npos)
                {
                    count++;
                    at = each.find(wanted + ";", at + 1);
                }
            }
            is_right = is_right && (refs == nullptr ? 0 : (int)refs->size()) == count;
            for (size_t i = 0; refs != nullptr && i < refs->size(); i++)
            {
                const Symbol& symbol = symbol_index_symbol(index, (*refs)[i]);
                is_right = is_right && symbol_index_text(index, (*refs)[i], symbol.name) == wanted;
            }
            total += count;
        }
        is_right = is_right && index.symbol_count == total;
    }
    check(is_right, "index after random changes");
}

// The tokens of a text as "kind:text|", with kinds as one letter.
static std::string token_list(const std::string& text)
{
    constexpr char LETTERS[] = "iktnsc/#pwhbelcqmx";
    std::string list;
    std::vector<Token> tokens;
    LexState state;
    size_t position = 0;
    while (position <= text.size())
    {
        size_t end = std::min(text.find('\n', position), text.size());
        std::string line = text.substr(position, end - position);
        tokens.clear();
        state = lexer_line(line, state, tokens);
        for (const Token& token : tokens)
        {
            list += LETTERS[(int)token.kind];
            list += ":" + line.substr((size_t)token.start, (size_t)token.len) + "|";
        }
        position = end + 1;
    }
    return list;
}

static void check_tokens(const std::string& text, const std::string& expected)
{
    std::string list = token_list(text);
    check(list == expected, "tokens", list + "  expected  " + expected);
}

static void test_lexer()
{
    check_tokens("const int x = 0x1Fu;", "k:const|t:int|i:x|p:=|n:0x1Fu|p:;|");
    check_tokens("a->b::c", "i:a|p:->|i:b|p:::|i:c|");
    check_tokens("1.5e-3f+.5", "n:1.5e-3f|p:+|n:.5|");
    check_tokens("1'000'000", "n:1'000'000|");
    check_tokens("\"a\\\"b\" 'c' L\"w\"", "s:\"a\\\"b\"|c:'c'|s:L\"w\"|");
    check_tokens("a /* b\nc */ d // e", "i:a|/:/* b|/:c */|i:d|/:// e|");
    check_tokens("// a \\\nb\nc", "/:// a \\|/:b|i:c|");
    check_tokens("R\"x(a\n)\" )x\" b", "s:R\"x(a|s:)\" )x\"|i:b|");
    check_tokens("#include <a/b.h>", "#:#include|s:<a/b.h>|");
    check_tokens("#  define X 1", "#:#  define|i:X|n:1|");
    check_tokens("\"open", "s:\"open|");
    check_tokens("", "");
}

// -------------------------------------------------------------------------

static const Symbol* find_symbol(const FileSymbols& file, const std::string& name, SymbolKind kind)
{
    for (const Symbol& symbol : file.symbols)
    {
        if (symbol.kind == kind && parser_text(file, symbol.name) == name)
        {
            return &symbol;
        }
    }
    return nullptr;
}

static void check_symbol(const std::string& code, const std::string& name, SymbolKind kind,
                         const std::string& container, const std::string& type,
                         bool is_definition = true)
{
    FileSymbols file;
    parser_parse(code, file);
    const Symbol* symbol = find_symbol(file, name, kind);
    check(symbol != nullptr, "symbol is found", name + " in " + code);
    if (symbol != nullptr)
    {
        std::string found(parser_text(file, symbol->container));
        check(found == container, "container", found + " in " + code);
        found = parser_text(file, symbol->type);
        check(found == type, "type", found + " in " + code);
        check(symbol->is_definition == is_definition, "is a definition", code);
    }
}

static void test_parser()
{
    SymbolKind function = SymbolKind::FUNCTION;
    SymbolKind variable = SymbolKind::VARIABLE;
    SymbolKind member = SymbolKind::MEMBER;
    check_symbol("void run();", "run", function, "", "void", false);
    check_symbol("static bool run(int a)\n{\n}\n", "run", function, "", "bool");
    check_symbol("LRESULT CALLBACK proc(HWND h);", "proc", function, "", "LRESULT", false);
    check_symbol("void Game::run() const { }", "run", function, "Game", "void");
    check_symbol("struct A { int x, *y; };", "y", member, "A", "int");
    check_symbol("struct A { A() : x(1), y{2} { } int x; int y; };", "y", member, "A", "int");
    check_symbol("typedef struct { int x; } P;", "x", member, "P", "int");
    check_symbol("typedef struct P_ { int x; } P;", "P", SymbolKind::TYPEDEF, "", "P_");
    check_symbol("class Game : public Base<int> { };", "Game", SymbolKind::STRUCT, "", "Base");
    check_symbol("struct Game;", "Game", SymbolKind::STRUCT, "", "", false);
    check_symbol("enum class C : int { RED, GREEN = 1 << 2, };", "GREEN", SymbolKind::ENUM_MEMBER,
                 "C", "C");
    check_symbol("namespace a { int b; }", "b", variable, "a", "int");
    check_symbol("extern int shared;", "shared", variable, "", "int", false);
    check_symbol("std::vector<Player*> players;", "players", variable, "", "vector");
    check_symbol("constexpr int SIZES[] = { 1, 2 };", "SIZES", variable, "", "int");
    check_symbol("void (*callback)(int) = nullptr;", "callback", variable, "", "void");
    check_symbol("template <typename T> T get(T a);", "get", function, "", "T", false);
    check_symbol("#define MAX 3\nint a;", "MAX", SymbolKind::MACRO, "", "");
    check_symbol("#if A\nvoid f() {\n#else\nvoid f(int) {\n#endif\n}\nint after;", "after",
                 variable, "", "int");
    check_symbol("#if 0\n}}}}\n#endif\nint after;", "after", variable, "", "int");
    check_symbol("SOME_MACRO\nstruct Vec\n{\n    float x;\n};", "x", member, "Vec", "float");
    check_symbol("DLL_EXPORT struct Vec { float x; };", "x", member, "Vec", "float");
    check_symbol("MIDL_INTERFACE(\"1\")\nIThing : public IUnknown\n{\npublic:\n"
                 "    virtual HRESULT STDMETHODCALLTYPE Go(_In_ int a) = 0;\n};",
                 "Go", function, "IThing", "HRESULT", false);
    check_symbol("typedef struct tagR { int x; } R, NEAR *NPR, FAR *LPR;", "LPR",
                 SymbolKind::TYPEDEF, "", "tagR");
    check_symbol("#ifdef __cplusplus\nint a;\n#else\nint b;\n#endif\nint c;", "c", variable, "",
                 "int");
    check_symbol("TEST(a, b) { int c; }\nint after;", "after", variable, "", "int");
    check_symbol("void broken()\n{\n    if (x) {\n\nvoid next()\n{\n}\n", "next", function, "",
                 "void");
    check_symbol("int a = f(1, 2), b;", "b", variable, "", "int");

    // Locals at the end of the text
    std::vector<Local> locals;
    parser_locals("void f(const Player& p, int n = 3) { { int gone; } for (int i = 0; i < n; i++) "
                  "{ Foo* foo = make(); auto x = foo->bar; a = b * c; std::vector<Item> items; ",
                  locals);
    std::string names;
    for (const Local& local : locals)
    {
        names += local.name + ":" + local.type + " ";
    }
    check(names == "p:Player n:int i:int foo:Foo x:auto items:vector ", "locals", names);

    std::string deep(200000, '{');
    FileSymbols file;
    parser_parse(deep, file);
    for (int i = 0; i < 20000; i++)
    {
        deep += "namespace a { struct b { ";
    }
    parser_parse(deep.substr(200000), file);
    check(true, "deep nesting doesn't overflow the stack");
}

// -------------------------------------------------------------------------

constexpr const char* GAME_HEADER = R"(
struct Vec { float x; float y; };
struct Base { int id; };
struct Player : Base { Vec position; int health; Player* next; void hurt(int amount); };
enum class Color { RED, GREEN };
typedef std::vector<Player> Players;
struct Game { Players players; Player hero; std::unordered_map<int, Vec> places; };
Player* game_find(Game& game, int id);
namespace audio { void play(int sound); }
#define GAME_LIMIT 4
)";

// Complete at the '|' in code. Returns the first names, separated by spaces.
static std::string complete(const std::string& code)
{
    size_t cursor = code.find('|');
    std::string text = code.substr(0, cursor) + code.substr(cursor + 1);
    SymbolIndex index;
    FileSymbols header;
    parser_parse(GAME_HEADER, header);
    symbol_index_set_file(index, "C:\\game.hpp", 1, std::move(header));
    FileSymbols file;
    parser_parse(text, file);
    symbol_index_set_file(index, "C:\\main.cpp", 1, std::move(file));
    TextBuffer buffer;
    text_buffer_load(buffer, text);
    CodeContext context = { &index, &buffer, {}, (int)cursor, "C:\\main.cpp" };
    std::vector<Suggestion> suggestions;
    int start = 0;
    resolver_complete(context, suggestions, start);
    std::string names;
    for (size_t i = 0; i < suggestions.size() && i < 6; i++)
    {
        names += (i > 0 ? " " : "") + suggestions[i].text;
    }
    return names;
}

static void check_complete(const std::string& code, const std::string& expected)
{
    std::string names = complete(code);
    check(names == expected, "complete", code + "  gave  " + names);
}

static void check_definition(const std::string& code, const std::string& path, int line)
{
    size_t cursor = code.find('|');
    std::string text = code.substr(0, cursor) + code.substr(cursor + 1);
    SymbolIndex index;
    FileSymbols header;
    parser_parse(GAME_HEADER, header);
    symbol_index_set_file(index, "C:\\game.hpp", 1, std::move(header));
    FileSymbols file;
    parser_parse(text, file);
    symbol_index_set_file(index, "C:\\main.cpp", 1, std::move(file));
    TextBuffer buffer;
    text_buffer_load(buffer, text);
    CodeContext context = { &index, &buffer, {}, (int)cursor, "C:\\main.cpp" };
    std::vector<Place> places;
    int own_line = (int)std::count(text.begin(), text.begin() + (long long)cursor, '\n');
    resolver_definitions(context, own_line, places);
    std::string found = "nothing";
    bool is_right = !places.empty();
    if (is_right)
    {
        int at = places[0].offset < 0
                     ? places[0].line
                     : (int)std::count(text.begin(), text.begin() + places[0].offset, '\n');
        found = places[0].path + ":" + std::to_string(at);
        is_right = places[0].path == path && at == line;
    }
    check(is_right, "definition", code + "  gave  " + found);
}

static void test_resolver()
{
    check_complete("void f(Player& p) { p.| }", "id hurt next health position");
    check_complete("void f(Player& p) { p.he| }", "health");
    check_complete("void f(Player& p) {\n    p.he|", "health");
    check_complete("void f(Player& p)\n{\n    p.he|\n\nvoid g()\n{\n}\n", "health");
    check_complete("void f(Player& p) { p.position.| }", "x y");
    check_complete("void f(Player* p) { p->next->next->pos| }", "position");
    check_complete("void f(Game& g) { g.players[0].h| }", "hurt health");
    check_complete("void f(Game& g) { for (auto& p : g.players) { p.h| } }", "hurt health");
    check_complete("void f(Game& g) { auto* p = game_find(g, 1); p->h| }", "hurt health");
    check_complete("void f(Game& g) { game_find(g, 1)->position.| }", "x y");
    check_complete("void f(Game& g) { g.players.push| }", "push_back");
    check_complete("void f(Game& g) { g.players.back().he| }", "health");
    check_complete("void f(Game& g) { g.places[3].| }", "x y");
    check_complete("void f(void* v) { ((Player*)v)->he| }", "health");
    check_complete("void f(void* v) { static_cast<Player*>(v)->he| }", "health");
    check_complete("void f() { Color::| }", "RED GREEN");
    check_complete("template <typename T> struct List { T* items; T& last(); };\n"
                   "void f(List<Player>& list) { list.last().he| }",
                   "health");
    check_complete("void f() { std::vector<Player> teams[2]; teams[0].pus| }", "push_back");
    check_complete("void f() { std::vector<Player> teams[2]; teams[0][1].he| }", "health");
    check_complete("void f(void* v) { ((const Player*)v)->he| }", "health");
    check_complete("void f(Player& p) { table[(p.he| }", "health");
    check_complete("void f() { run([](Player* p) { p->he| }); }", "health");
    check_complete("void f() { run([](Player* p, int n) { int a; }); int healed; heal| }",
                   "healed");
    check_complete("Vec& operator+=(Vec& a, const Vec& b) { b.| }", "x y");
    check_complete("void f(Game& g) { auto it = g.places.find(3); it->second.| }", "x y");
    check_complete("void f(Game& g) { for (auto& place : g.places) { place.second.| } }", "x y");
    check_complete("void f(Game& g) { for (auto& [id, place] : g.places) { place.| } }", "x y");
    check_complete("void f(std::string& s) { s.substr(1, 2).c_s| }", "c_str");
    check_complete("void f(Player* p) { if (check(*p)) { p->he| } }", "health");
    check_complete("void f() { audio::| }", "play");
    check_complete("void Player::hurt(int a) { heal| }", "health");
    check_complete("void Player::hurt(int a) { this->heal| }", "health");
    check_complete("void f() { int counter = 0; coun| }", "counter");
    check_complete("void f() { GAME| }", "GAME_LIMIT Game game_find");
    check_complete("void f() { // game|\n }", "");
    check_complete("void f() { \"game|\" }", "");
    check_complete("void f() { Player ga| }", "");
    check_complete("void f() { retu| }", "return");
    check_complete("void f(Player& p) { int x = 1 + p.he| }", "health");

    std::string main = "C:\\main.cpp";
    std::string header = "C:\\game.hpp";
    check_definition("void f(Player& p) { p.health| = 1; }", header, 3);
    check_definition("void f(Player& p)\n{ p|.health = 1; }", "", 0);
    check_definition("void f()\n{\n    Player| x;\n}", header, 3);
    check_definition("Player* game_find(Game& game, int id)\n{ }\nvoid f()\n{ game_find|(); }",
                     main, 0);
    check_definition("Player* game_find|(Game& game, int id)\n{ }", header, 7);
    check_definition("int a;\nvoid Player::hurt(int n) { }\nvoid f(Player& p) { p.hurt|(1); }",
                     main, 1);

    SymbolIndex index;
    FileSymbols file;
    parser_parse("int draw(int x, float y);\nvoid f() { draw(1, max(2, 3), }", file);
    std::string text = "int draw(int x, float y);\nvoid f() { draw(1, max(2, 3), ";
    symbol_index_set_file(index, main, 1, std::move(file));
    TextBuffer buffer;
    text_buffer_load(buffer, text);
    CodeContext context = { &index, &buffer, {}, (int)text.size(), "C:\\main.cpp" };
    std::vector<std::string> signatures;
    int argument = 0;
    check(resolver_call(context, signatures, argument) && argument == 2 &&
              signatures[0] == "int draw(int x, float y)",
          "call");

    // Parsing a file again replaces its names
    FileSymbols other;
    parser_parse("int other;", other);
    symbol_index_set_file(index, "c:/MAIN.cpp", 2, std::move(other));
    check(symbol_index_find(index, "draw") == nullptr, "old names are gone");
    check(symbol_index_find(index, "other") != nullptr && index.symbol_count == 1, "new names");
}

// -------------------------------------------------------------------------

static void test_search()
{
    std::vector<int> places;
    search_find("Foo foo food", "foo", {}, 100, places);
    check(places == std::vector<int>({ 0, 4, 8 }), "find in any case");
    search_find("Foo foo food", "foo", { .is_case_sensitive = true }, 100, places);
    check(places == std::vector<int>({ 4, 8 }), "find in this case");
    search_find("Foo foo food", "foo", { .is_whole_word = true }, 100, places);
    check(places == std::vector<int>({ 0, 4 }), "find whole words");
    search_find("aaaa", "aa", {}, 100, places);
    check(places == std::vector<int>({ 0, 2 }), "no overlaps");
    search_find("aaaa", "a", {}, 2, places);
    check(places.size() == 2, "stops at the limit");

    std::vector<SearchHit> hits;
    std::string text = "one\n\n    two three\n";
    search_find(text, "three", {}, 100, places);
    search_hits(text, places, 5, hits);
    check(hits.size() == 1 && hits[0].line == 2 && hits[0].column == 8 &&
              hits[0].text == "two three" && hits[0].text_column == 4,
          "hits");

    check(search_score_path("src\\parser.cpp", "parser") >
              search_score_path("src\\tests\\parse_main.cpp", "parser"),
          "the whole name wins");
    check(search_score_path("src\\text_buffer.cpp", "tb") > 0, "letters in order");
    check(search_score_path("src\\gui.cpp", "src/gui") > 0, "a path with slashes");
    check(search_score_path("src\\gui.cpp", "xyz") < 0, "no fit");
    check(search_score_path("src\\gui.hpp", "gui") > search_score_path("src\\big_ui.hpp", "gui"),
          "letters together win");
}

static void check_output(const char* text, OutputKind kind, const char* path, int line, int column)
{
    OutputLine output = build_output_parse(text);
    check(output.kind == kind && output.path == path && output.line == line &&
              output.column == column,
          "build output",
          std::string(text) + "  gave  " + output.path + ":" + std::to_string(output.line) + ":" +
              std::to_string(output.column) + " kind " + std::to_string((int)output.kind));
}

static void test_build_output()
{
    OutputKind failure = OutputKind::FAILURE;
    check_output("src\\main.cpp(12): error C2065: 'x': undeclared identifier", failure,
                 "src\\main.cpp", 11, -1);
    check_output("C:\\a b\\main.cpp(12,5): warning C4100: unused", OutputKind::WARNING,
                 "C:\\a b\\main.cpp", 11, 4);
    check_output("main.cpp(3): fatal error C1083: Cannot open include file", failure, "main.cpp",
                 2, -1);
    check_output("src/main.cpp:12:5: error: expected ';'", failure, "src/main.cpp", 11, 4);
    check_output("C:/x/main.cpp:12:5: warning: unused", OutputKind::WARNING, "C:/x/main.cpp", 11,
                 4);
    check_output("\x1b[1msrc/a.c:7:1: \x1b[31merror: \x1b[0mbad", failure, "src/a.c", 6, 0);
    check_output("src/a.c:7: note: here", OutputKind::PLAIN, "src/a.c", 6, -1);
    check_output("main.obj : error LNK2019: unresolved external symbol", failure, "", -1, -1);
    check_output("LINK : fatal error LNK1104: cannot open file", failure, "", -1, -1);
    check_output("error_log.cpp", OutputKind::PLAIN, "", -1, -1);
    check_output("Build finished: 0 errors, 0 warnings", OutputKind::PLAIN, "", -1, -1);
    check_output("started at 12:30:05", OutputKind::PLAIN, "", -1, -1);
    check_output("", OutputKind::PLAIN, "", -1, -1);
}

static void test_project()
{
    Project project;
    std::string error;
    check(project_parse("C:\\game\\game.hocho", project_template(), project, error), "template",
          error);
    check(project.name == "game" && project.commands.size() == 2 &&
              project.commands[1].run == "build.bat release",
          "template commands");
    check(project.folders.size() == 1 && project.folders[0] == "C:\\game", "template folder",
          project.folders[0]);
    check(project_parse("C:\\a\\b.hocho", "folders = [\"../lib\", \"src\"]", project, error) &&
              project.folders[0] == "C:\\lib" && project.folders[1] == "C:\\a\\src",
          "folders");
    check(!project_parse("C:\\a\\b.hocho", "folders = \"src\"", project, error) &&
              error.find("list of strings") != std::string::npos,
          "folders must be a list", error);
    check(!project_parse("C:\\a\\b.hocho", "folders = [", project, error), "broken file");
    check(!project_parse("C:\\a\\b.hocho", "[[command]]\nname = \"x\"", project, error),
          "a command without run");
    check(!project_parse("C:\\a\\b.hocho", "[command]\nname = \"x\"", project, error),
          "one bracket");
}

static void test_files()
{
    std::string path = files_absolute("", "obj\\test\\files t\xC3\xA9st.txt");
    std::string content;
    check(files_write(path, "one") && files_read(path, content) && content == "one", "new file");
    check(files_write(path, "two") && files_read(path, content) && content == "two", "replace");
    check(files_write_time(path) != 0 && files_write_time(path + "x") == 0, "write time");
    check(!files_read(path + "x", content), "missing file");
    std::vector<FileEntry> entries;
    check(files_list(files_directory(path), { "txt" }, entries) && entries.size() == 1,
          "list: no temporary file is left");
    check(files_extension("a\\b.c\\d.HPP") == "hpp" && files_extension("a.b\\c").empty(),
          "extension");
}

// -------------------------------------------------------------------------

// The blocks as text: "h1:Title|p:some *b:bold* text|" and so on.
static std::string block_list(const std::string& text)
{
    std::vector<Block> blocks;
    markdown_parse(text, blocks);
    std::string list;
    for (const Block& block : blocks)
    {
        list += std::string((size_t)block.quote, '>');
        switch (block.kind)
        {
            case BlockKind::PARAGRAPH:
                list += "p" + std::to_string(block.indent) + ":";
                break;
            case BlockKind::HEADING:
                list += "h" + std::to_string(block.level) + ":";
                break;
            case BlockKind::LIST_ITEM:
                list += "li" + std::to_string(block.indent);
                list += block.number >= 0 ? "#" + std::to_string(block.number) : "";
                list += block.task >= 0 ? "t" + std::to_string(block.task) : "";
                list += ":";
                break;
            case BlockKind::CODE:
                list += (block.is_cpp ? "cpp:" : "code:") + block.text;
                break;
            case BlockKind::RULE:
                list += "rule";
                break;
            case BlockKind::TABLE_ROW:
                list += "row:";
                break;
        }
        std::vector<Span> spans = block.spans;
        for (const Cell& cell : block.cells)
        {
            spans.insert(spans.end(), cell.spans.begin(), cell.spans.end());
            spans.push_back({ cell.align == CellAlign::RIGHT ? ">," : ",", "", 0, 0 });
        }
        for (const Span& span : spans)
        {
            std::string style;
            style += span.style & SPAN_BOLD ? "b" : "";
            style += span.style & SPAN_ITALIC ? "i" : "";
            style += span.style & SPAN_CODE ? "c" : "";
            style += span.style & SPAN_STRIKE ? "s" : "";
            style += span.style & SPAN_IMAGE ? "img" : "";
            style += span.url.empty() ? "" : "(" + span.url + ")";
            list += style.empty() ? span.text : "{" + style + " " + span.text + "}";
        }
        list += "|";
    }
    return list;
}

static void check_blocks(const std::string& text, const std::string& expected)
{
    std::string list = block_list(text);
    check(list == expected, "markdown", list + "  expected  " + expected);
}

static void check_markdown_tokens(const std::string& text, const std::string& expected)
{
    constexpr char LETTERS[] = "iktnsc/#pwhbelcqmx";
    std::string list;
    std::vector<Token> tokens;
    LexState state;
    size_t position = 0;
    while (position <= text.size())
    {
        size_t end = std::min(text.find('\n', position), text.size());
        std::string line = text.substr(position, end - position);
        tokens.clear();
        state = markdown_line(line, state, tokens);
        for (const Token& token : tokens)
        {
            list += LETTERS[(int)token.kind];
            list += ":" + line.substr((size_t)token.start, (size_t)token.len) + "|";
        }
        position = end + 1;
    }
    check(list == expected, "markdown tokens", list + "  expected  " + expected);
}

static void test_markdown()
{
    check_blocks("# Title #\n\nOne\ntwo", "h1:Title|p0:One two|");
    check_blocks("Title\n===\nSub\n---", "h1:Title|h2:Sub|");
    check_blocks("a **b** *c* `d` ~~e~~ ***f***", "p0:a {b b} {i c} {c d} {s e} {bi f}|");
    check_blocks("snake_case_name 2 * 3 * 4", "p0:snake_case_name 2 * 3 * 4|");
    check_blocks("[a](b.md) ![c](d.png) https://x.y.", "p0:{(b.md) a} {img(d.png) c} "
                                                       "{(https://x.y) https://x.y}.|");
    check_blocks("[a][1]\n\n[1]: http://x", "p0:{(http://x) a}|");
    check_blocks("- a\n- [x] b\n  - c\n\n  more\n1. d", "li1:a|li1t1:b|li2:c|p1:more|li1#1:d|");
    check_blocks("- a\n  goes on\n\nafter", "li1:a goes on|p0:after|");
    check_blocks("> a\n> b\n\n> > c", ">p0:a b|>>p0:c|");
    check_blocks("```cpp\nint a;\n\n  b\n```\nx", "cpp:int a;\n\n  b\n|p0:x|");
    check_blocks("~~~\n```\n~~~", "code:```\n|");
    check_blocks("text\n\n    code\n\n    more\n\nend", "p0:text|code:code\n\nmore\n|p0:end|");
    check_blocks("---\n***", "rule|rule|");
    check_blocks("| a | b |\n| --- | --: |\n| `x|y` | 2 |\n\nz",
                 "row:{b a},{b b}>,|row:{c x|y},2>,|p0:z|");
    check_blocks("<img src=\"a.png\" alt=\"A\" width=\"96\"> <b>x</b> a &lt; b",
                 "p0:{img(a.png) A} x a < b|");
    check_blocks("<!-- gone\nstill -->\nhere", "p0:here|");
    check_blocks("a  \nb\\\nc", "p0:a\nb\nc|");
    check_blocks("```\nnever closed", "code:never closed\n|");
    check_blocks("", "");

    check_markdown_tokens("## Hi", "h:## Hi|");
    check_markdown_tokens("a **b** `c` [d](e)", "w:a |b:**b**|w: |c:`c`|w: |l:[d](e)|");
    check_markdown_tokens("- x\n> y", "m:- |w:x|q:>|q:y|");
    check_markdown_tokens("```cpp\nint a; /*\n*/ b\n```\nz",
                          "x:```cpp|t:int|i:a|p:;|/:/*|/:*/|i:b|x:```|w:z|");
    check_markdown_tokens("```\n# x\n```", "x:```|c:# x|x:```|");

    // Damaged text must not crash it
    srand(4);
    constexpr char JUNK[] = "*_`~[]()<>#-|>!\\\n\n  &:1.";
    std::vector<Block> blocks;
    std::vector<Token> tokens;
    for (int round = 0; round < 3000; round++)
    {
        std::string text;
        for (int i = rand() % 200; i > 0; i--)
        {
            text += rand() % 3 == 0 ? 'a' : JUNK[(size_t)rand() % (sizeof(JUNK) - 1)];
        }
        markdown_parse(text, blocks);
        LexState state;
        size_t position = 0;
        while (position <= text.size())
        {
            size_t end = std::min(text.find('\n', position), text.size());
            tokens.clear();
            state = markdown_line(std::string_view(text).substr(position, end - position), state,
                                  tokens);
            int last = 0;
            for (const Token& token : tokens)
            {
                check(token.start >= last && token.len > 0 &&
                          token.start + token.len <= (int)(end - position),
                      "tokens in order", text);
                last = token.start + token.len;
            }
            position = end + 1;
        }
    }
}
