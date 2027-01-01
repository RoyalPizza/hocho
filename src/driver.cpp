#ifdef HOCHO_TOOLS

#include "driver.hpp"

#include "build_process.hpp"

#include "imgui.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

constexpr int FRAMES_AFTER_INPUT = 3;
constexpr int SETTLE_FRAMES = 6; // in a row without work
constexpr int MAX_SETTLE_FRAMES = 20000;

struct Driver
{
    std::vector<std::string> lines;
    size_t next = 0;
    int wait = 0;
    int settle = 0;
    int settle_total = 0;
    std::vector<ImGuiKey> keys_down;
    bool is_mouse_down = false;
    std::string typing; // letters still to type, one per frame
    std::string shot;
    std::string report;
    int failures = 0;
    bool is_finished = false;

    std::string measured;             // the name of what is being timed, or empty
    std::vector<double> input_frames; // ms, of frames that got input
    double longest_frame = 0.0;       // of all of them
    double busy_time = 0.0;
    bool has_input = false; // in this frame

    int monkey_steps = 0; // random keys and clicks still to come
};

static Driver driver;

static void run_line(AppState& state, const std::string& line);
static void press(const std::string& chord);
static ImGuiKey key_from_name(const std::string& name);
static void click(const std::string& arguments, bool is_ctrl);
static void report_measured();
static void play_monkey(AppState& state);
static void check_state(AppState& state);
static void fail(const std::string& what);
static void expect(AppState& state, const std::string& arguments);
static std::string fact(AppState& state, const std::string& what, const std::string& value);
static void split_word(const std::string& text, std::string& word, std::string& rest);

bool driver_start(const std::string& script, const std::string& report)
{
    std::string text;
    if (!files_read(script, text))
    {
        return false;
    }
    driver = Driver{};
    driver.wait = SETTLE_FRAMES;
    std::string line;
    for (char c : text + "\n")
    {
        if (c == '\n')
        {
            driver.lines.push_back(line);
            line.clear();
        }
        else if (c != '\r')
        {
            line += c;
        }
    }
    driver.report = report;
    return true;
}

void driver_update(AppState& state)
{
    ImGuiIO& io = ImGui::GetIO();
    driver.has_input = false;
    if (!driver.keys_down.empty())
    {
        for (ImGuiKey key : driver.keys_down)
        {
            io.AddKeyEvent(key, false);
        }
        driver.keys_down.clear();
    }
    if (driver.is_mouse_down)
    {
        io.AddMouseButtonEvent(0, false);
        driver.is_mouse_down = false;
    }
    if (!driver.typing.empty())
    {
        size_t len = 1;
        while (len < driver.typing.size() && ((unsigned char)driver.typing[len] & 0xC0) == 0x80)
        {
            len++;
        }
        io.AddInputCharactersUTF8(driver.typing.substr(0, len).c_str());
        driver.has_input = true;
        driver.typing.erase(0, len);
        driver.wait = driver.typing.empty() ? FRAMES_AFTER_INPUT : 0;
        return;
    }
    if (driver.monkey_steps > 0)
    {
        driver.monkey_steps--;
        check_state(state);
        play_monkey(state);
        return;
    }
    if (driver.wait > 0)
    {
        driver.wait--;
        return;
    }
    if (driver.settle > 0)
    {
        bool is_busy = jobs_pending() > 0 || state.build.is_running || state.search.pending > 0;
        driver.settle = is_busy ? SETTLE_FRAMES : driver.settle - 1;
        driver.settle_total++;
        if (driver.settle_total > MAX_SETTLE_FRAMES)
        {
            driver.report += "FAILED: never settled\n";
            driver.failures++;
            driver.settle = 0;
        }
        return;
    }
    if (driver.next >= driver.lines.size())
    {
        if (!driver.is_finished)
        {
            driver.is_finished = true;
            std::string path = driver.report.substr(0, driver.report.find('\n'));
            std::string text =
                driver.report.substr(std::min(path.size() + 1, driver.report.size()));
            text += driver.failures == 0 ? "ok\n" : std::to_string(driver.failures) + " failed\n";
            files_write(path, text);
        }
        return;
    }
    if (driver.next == 0)
    {
        driver.report += "\n";
    }
    run_line(state, driver.lines[driver.next++]);
}

void driver_add_frame(double milliseconds)
{
    if (driver.measured.empty())
    {
        return;
    }
    if (driver.has_input)
    {
        driver.input_frames.push_back(milliseconds);
    }
    driver.longest_frame = std::max(driver.longest_frame, milliseconds);
    driver.busy_time += milliseconds;
}

std::string driver_take_shot()
{
    std::string shot;
    shot.swap(driver.shot);
    return shot;
}

bool driver_is_finished()
{
    return driver.is_finished;
}

int driver_failure_count()
{
    return driver.failures;
}

static void run_line(AppState& state, const std::string& line)
{
    std::string command;
    std::string rest;
    split_word(line, command, rest);
    if (command.empty() || command[0] == '#')
    {
        return;
    }
    driver.wait = FRAMES_AFTER_INPUT;
    if (command == "open")
    {
        Request request;
        request.kind = RequestKind::OPEN;
        request.path = files_absolute("", rest);
        state.requests.push_back(request);
    }
    else if (command == "key")
    {
        press(rest);
    }
    else if (command == "type")
    {
        driver.typing = rest;
    }
    else if (command == "paste")
    {
        ImGui::SetClipboardText(rest.c_str());
        press("ctrl+v");
    }
    else if (command == "click" || command == "ctrlclick")
    {
        click(rest, command == "ctrlclick");
    }
    else if (command == "move")
    {
        std::string x;
        std::string y;
        split_word(rest, x, y);
        ImGui::GetIO().AddMousePosEvent((float)atof(x.c_str()), (float)atof(y.c_str()));
    }
    else if (command == "wait")
    {
        driver.wait = atoi(rest.c_str());
    }
    else if (command == "settle")
    {
        driver.settle = SETTLE_FRAMES;
        driver.settle_total = 0;
    }
    else if (command == "shot")
    {
        driver.shot = rest;
    }
    else if (command == "external")
    {
        std::string path;
        std::string text;
        split_word(rest, path, text);
        files_write(files_absolute("", path), text + "\n");
        app_on_activate(state);
    }
    else if (command == "line")
    {
        const Document* document = app_active_document(state);
        Request request;
        request.kind = RequestKind::OPEN;
        request.path = document != nullptr ? document->path : "";
        request.line = atoi(rest.c_str()) - 1;
        state.requests.push_back(request);
    }
    else if (command == "close" || command == "split")
    {
        Request request;
        request.kind = command == "close" ? RequestKind::CLOSE_VIEW : RequestKind::SPLIT;
        request.pane = state.active_pane;
        request.view = state.panes[(size_t)state.active_pane].active;
        request.is_confirmed = true;
        state.requests.push_back(request);
    }
    else if (command == "repeat")
    {
        std::string count;
        std::string repeated;
        split_word(rest, count, repeated);
        driver.lines.insert(driver.lines.begin() + (long long)driver.next,
                            (size_t)atoi(count.c_str()), repeated);
        driver.wait = 0;
    }
    else if (command == "monkey")
    {
        std::string count;
        std::string seed;
        split_word(rest, count, seed);
        driver.monkey_steps = atoi(count.c_str());
        srand((unsigned)atoi(seed.c_str()));
    }
    else if (command == "measure")
    {
        driver.measured = rest;
        driver.input_frames.clear();
        driver.longest_frame = 0.0;
        driver.busy_time = 0.0;
    }
    else if (command == "done")
    {
        report_measured();
    }
    else if (command == "memory")
    {
        PROCESS_MEMORY_COUNTERS_EX memory = {};
        GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&memory,
                             sizeof(memory));
        DWORD handles = 0;
        GetProcessHandleCount(GetCurrentProcess(), &handles);
        char line_text[200];
        snprintf(line_text, sizeof(line_text), "memory|%s|%.1f|%lu\n", rest.c_str(),
                 (double)memory.PrivateUsage / 1e6, handles);
        driver.report += line_text;
    }
    else if (command == "remove")
    {
        files_remove(files_absolute("", rest));
        app_on_activate(state);
    }
    else if (command == "expect")
    {
        expect(state, rest);
    }
    else
    {
        driver.report += "FAILED: unknown command: " + line + "\n";
        driver.failures++;
    }
}

static void press(const std::string& chord)
{
    ImGuiIO& io = ImGui::GetIO();
    size_t start = 0;
    while (start <= chord.size())
    {
        size_t plus = std::min(chord.find('+', start), chord.size());
        std::string name = chord.substr(start, plus - start);
        ImGuiKey key = key_from_name(name);
        if (key == ImGuiKey_None)
        {
            driver.report += "FAILED: unknown key " + name + "\n";
            driver.failures++;
            return;
        }
        io.AddKeyEvent(key, true);
        driver.has_input = true;
        driver.keys_down.push_back(key);
        start = plus + 1;
    }
}

static ImGuiKey key_from_name(const std::string& name)
{
    struct NamedKey
    {
        const char* name;
        ImGuiKey key;
    };
    constexpr NamedKey KEYS[] = { { "ctrl", ImGuiMod_Ctrl },
                                  { "shift", ImGuiMod_Shift },
                                  { "alt", ImGuiMod_Alt },
                                  { "enter", ImGuiKey_Enter },
                                  { "tab", ImGuiKey_Tab },
                                  { "escape", ImGuiKey_Escape },
                                  { "backspace", ImGuiKey_Backspace },
                                  { "delete", ImGuiKey_Delete },
                                  { "left", ImGuiKey_LeftArrow },
                                  { "right", ImGuiKey_RightArrow },
                                  { "up", ImGuiKey_UpArrow },
                                  { "down", ImGuiKey_DownArrow },
                                  { "home", ImGuiKey_Home },
                                  { "end", ImGuiKey_End },
                                  { "pageup", ImGuiKey_PageUp },
                                  { "pagedown", ImGuiKey_PageDown },
                                  { "space", ImGuiKey_Space },
                                  { "f12", ImGuiKey_F12 } };
    for (const NamedKey& named : KEYS)
    {
        if (name == named.name)
        {
            return named.key;
        }
    }
    bool is_letter = name.size() == 1 && name[0] >= 'a' && name[0] <= 'z';
    return is_letter ? (ImGuiKey)(ImGuiKey_A + (name[0] - 'a')) : ImGuiKey_None;
}

static void click(const std::string& arguments, bool is_ctrl)
{
    ImGuiIO& io = ImGui::GetIO();
    std::string x;
    std::string y;
    split_word(arguments, x, y);
    io.AddMousePosEvent((float)atof(x.c_str()), (float)atof(y.c_str()));
    if (is_ctrl)
    {
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        driver.keys_down.push_back(ImGuiMod_Ctrl);
    }
    io.AddMouseButtonEvent(0, true);
    driver.has_input = true;
    driver.is_mouse_down = true;
}

// One random thing a person could do.
static void play_monkey(AppState& state)
{
    constexpr const char* CHORDS[] = { "enter",
                                       "enter",
                                       "tab",
                                       "shift+tab",
                                       "backspace",
                                       "backspace",
                                       "delete",
                                       "ctrl+backspace",
                                       "ctrl+delete",
                                       "left",
                                       "right",
                                       "up",
                                       "down",
                                       "shift+left",
                                       "shift+right",
                                       "shift+up",
                                       "shift+down",
                                       "ctrl+left",
                                       "ctrl+right",
                                       "ctrl+shift+left",
                                       "ctrl+shift+right",
                                       "home",
                                       "end",
                                       "ctrl+home",
                                       "ctrl+end",
                                       "ctrl+shift+home",
                                       "ctrl+shift+end",
                                       "pageup",
                                       "pagedown",
                                       "shift+pageup",
                                       "shift+pagedown",
                                       "ctrl+a",
                                       "ctrl+z",
                                       "ctrl+z",
                                       "ctrl+z",
                                       "ctrl+y",
                                       "ctrl+x",
                                       "ctrl+c",
                                       "ctrl+v",
                                       "ctrl+f",
                                       "ctrl+shift+f",
                                       "ctrl+p",
                                       "ctrl+m",
                                       "ctrl+s",
                                       "ctrl+space",
                                       "escape",
                                       "escape",
                                       "alt+left",
                                       "f12",
                                       "o",
                                       "a" };
    constexpr const char* TEXTS[] = { "{",
                                      "}",
                                      "(",
                                      ")",
                                      "player.",
                                      "Player& p",
                                      "/*",
                                      "*/",
                                      "//",
                                      "\"",
                                      "'",
                                      "R\"(",
                                      ")\"",
                                      "#if 0",
                                      "#define X",
                                      "#endif",
                                      "struct A { int b; };",
                                      "void f() {",
                                      "Team::",
                                      "->",
                                      "game_",
                                      "\xE5\x90\x8D",
                                      "\xF0\x9F\x8D\x95",
                                      "x",
                                      ";",
                                      ",",
                                      " ",
                                      "<",
                                      ">",
                                      "\\",
                                      "a\tb" };
    // Random input soon deletes everything: put something back to work on
    constexpr const char* SAMPLE =
        "struct Player\n{\n    int health;\n    Player* next;\n};\n\n"
        "// \xE5\x90\x8D\nvoid hurt(Player& player, int amount)\n{\n"
        "\tif (amount > 0)\n    {\n        player.health -= amount; /* x */\n"
        "    }\n}\n";
    Document* document = app_active_document(state);
    if (document != nullptr && text_buffer_line_count(document->buffer) < 8)
    {
        ImGui::SetClipboardText(SAMPLE);
        press("ctrl+v");
        return;
    }
    int dice = rand() % 100;
    if (dice < 45)
    {
        press(CHORDS[(size_t)rand() % IM_ARRAYSIZE(CHORDS)]);
    }
    else if (dice < 75)
    {
        driver.typing = TEXTS[(size_t)rand() % IM_ARRAYSIZE(TEXTS)];
    }
    else if (dice < 93)
    {
        ImVec2 size = ImGui::GetIO().DisplaySize;
        std::string place =
            std::to_string(rand() % (int)size.x) + " " + std::to_string(rand() % (int)size.y);
        click(place, dice >= 90);
    }
    else if (dice < 96)
    {
        ImGui::GetIO().AddMouseWheelEvent(0.0f, (float)(rand() % 9 - 4));
    }
    else if (!state.files.empty())
    {
        Request request;
        request.kind = dice == 99 ? RequestKind::SPLIT : RequestKind::OPEN;
        request.path = state.files[(size_t)rand() % state.files.size()].path;
        request.line = rand() % 40;
        state.requests.push_back(request);
    }
}

// What must always be true, whatever was done.
static void check_state(AppState& state)
{
    for (const Pane& pane : state.panes)
    {
        for (const CodeView& view : pane.views)
        {
            const Document* document = app_document(state, view.document_id);
            if (document == nullptr)
            {
                fail("a view without a document");
                continue;
            }
            int size = text_buffer_size(document->buffer);
            if (view.cursor < 0 || view.cursor > size || view.anchor < 0 || view.anchor > size)
            {
                fail("a cursor outside the text");
            }
        }
    }
    for (Document* document : state.documents)
    {
        int line_count = text_buffer_line_count(document->buffer);
        if ((int)document->line_states.size() != line_count ||
            document->valid_states > line_count || document->valid_states < 1)
        {
            fail("line states don't fit the lines");
            continue;
        }
        std::vector<Token> tokens;
        std::string scratch;
        LexState lex_state;
        for (int line = 0; line < document->valid_states; line++)
        {
            if (document->line_states[(size_t)line].value != lex_state.value)
            {
                fail("line " + std::to_string(line + 1) + " starts in the wrong state");
                break;
            }
            tokens.clear();
            lex_state = document_lex(*document, text_buffer_line(document->buffer, line, scratch),
                                     lex_state, tokens);
        }
        for (const HiddenLines& hidden : document_hidden(*document))
        {
            if (hidden.first < 1 || hidden.last >= line_count || hidden.first > hidden.last)
            {
                fail("hidden lines that aren't there");
            }
        }
    }
}

static void fail(const std::string& what)
{
    driver.failures++;
    if (driver.failures <= 3)
    {
        driver.report += "FAILED: line " + std::to_string(driver.next) + ": " + what + " (" +
                         std::to_string(driver.monkey_steps) + " steps left)\n";
    }
}

// Write "time|name|presses|typical|95%|longest press|longest frame|all work", in ms.
static void report_measured()
{
    std::vector<double>& frames = driver.input_frames;
    std::sort(frames.begin(), frames.end());
    size_t count = frames.size();
    char text[300];
    snprintf(text, sizeof(text), "time|%s|%d|%.3f|%.3f|%.3f|%.3f|%.1f\n", driver.measured.c_str(),
             (int)count, count > 0 ? frames[count / 2] : 0.0,
             count > 0 ? frames[count * 95 / 100] : 0.0, count > 0 ? frames.back() : 0.0,
             driver.longest_frame, driver.busy_time);
    driver.report += text;
    driver.measured.clear();
}

static void expect(AppState& state, const std::string& arguments)
{
    std::string what;
    std::string value;
    split_word(arguments, what, value);
    std::string found = fact(state, what, value);
    if (found != value)
    {
        driver.report += "FAILED: line " + std::to_string(driver.next) + ": " + what + " is '" +
                         found + "', not '" + value + "'\n";
        driver.failures++;
    }
}

static std::string fact(AppState& state, const std::string& what, const std::string& value)
{
    const Document* document = app_active_document(state);
    const CodeView* view = app_active_view(state);
    if (what == "tabs")
    {
        return std::to_string(state.panes[(size_t)state.active_pane].views.size());
    }
    if (what == "panes")
    {
        return std::to_string(state.panes.size());
    }
    if (what == "errors")
    {
        return std::to_string(state.build.error_count);
    }
    if (what == "warnings")
    {
        return std::to_string(state.build.warning_count);
    }
    if (what == "exit")
    {
        return std::to_string(state.build.exit_code);
    }
    if (what == "status")
    {
        return state.status;
    }
    if (what == "hits")
    {
        return std::to_string(state.search.hit_count);
    }
    if (what == "picked")
    {
        const Picker& picker = state.picker;
        bool has_item = picker.is_open && !picker.items.empty();
        if (!has_item)
        {
            return "";
        }
        int item = picker.items[(size_t)picker.selected];
        return picker.kind == PickerKind::FILES ? files_name(state.files[(size_t)item].path)
                                                : picker.places[(size_t)item].signature;
    }
    if (what == "preview")
    {
        return view != nullptr && view->is_preview
                   ? std::to_string(view->preview.page.pieces.size() > 0 ? 1 : 0) + " " +
                         std::to_string(view->preview.page.links.size()) + " links"
                   : "no";
    }
    if (what == "rows")
    {
        return std::to_string(state.tree_rows.size());
    }
    if (document == nullptr)
    {
        return "no file";
    }

    int line = text_buffer_line_of(document->buffer, view->cursor);
    if (what == "file")
    {
        return document->name;
    }
    if (what == "line")
    {
        return std::to_string(line + 1);
    }
    if (what == "column")
    {
        return std::to_string(code_view_column(*document, view->cursor) + 1);
    }
    if (what == "text")
    {
        std::string scratch;
        return std::string(text_buffer_line(document->buffer, line, scratch));
    }
    if (what == "lines")
    {
        return std::to_string(text_buffer_line_count(document->buffer));
    }
    if (what == "modified")
    {
        return text_buffer_is_modified(document->buffer) ? "yes" : "no";
    }
    if (what == "selection")
    {
        return code_view_selection(*view, *document);
    }
    if (what == "underlined")
    {
        std::string lines;
        for (const Diagnostic& diagnostic : document->diagnostics)
        {
            lines += (lines.empty() ? "" : " ") + std::to_string(diagnostic.line + 1);
        }
        return lines;
    }
    if (what == "completion")
    {
        return view->completion.is_open
                   ? view->completion.items[(size_t)view->completion.selected].text
                   : "";
    }
    if (what == "hint")
    {
        return view->hint.is_open ? view->hint.signatures[0] : "";
    }
    if (what == "folded")
    {
        int count = 0;
        for (const Fold& fold : document->folds)
        {
            count += fold.is_folded ? 1 : 0;
        }
        return std::to_string(count);
    }
    if (what == "disk")
    {
        std::string content;
        files_read(document->path, content);
        return content.find(value) != std::string::npos ? value : "not in the file";
    }
    return "unknown: " + what;
}

static void split_word(const std::string& text, std::string& word, std::string& rest)
{
    size_t space = std::min(text.find(' '), text.size());
    word = text.substr(0, space);
    rest = space < text.size() ? text.substr(space + 1) : "";
}

#endif
