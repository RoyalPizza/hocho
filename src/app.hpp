#pragma once

#include "build_output.hpp"
#include "code_view.hpp"
#include "document.hpp"
#include "files.hpp"
#include "jobs.hpp"
#include "project.hpp"
#include "settings.hpp"
#include "symbol_index.hpp"

#include "imgui.h"

#include <array>
#include <string>
#include <unordered_map>
#include <vector>

// Everything the app knows, and what it can do. The interface (gui.cpp) reads the state and
// asks for actions through requests, which are done after the frame is drawn: opening or
// closing a file in the middle of one would pull it away from under the drawing code.

constexpr int TEXT_FIELD_SIZE = 512;

enum class RequestKind
{
    OPEN_DIALOG,
    OPEN, // path: a file or project; with line >= 0 go there
    NEW_FILE,
    NEW_PROJECT,
    SAVE,
    SAVE_ALL,
    CLOSE_VIEW, // pane, view
    SPLIT,      // show the active file a second time, beside it
    BUILD,      // run the current command, or command number view
    STOP_BUILD,
    SEARCH_PROJECT,
    GO_TO_DEFINITION, // offset, in the document with the id in view
    OPEN_INCLUDE,     // path as written
    GO_BACK,
    PREVIEW,       // show the active markdown file as a page
    OPEN_LINK,     // path: what a page links to
    RELOAD_THEIRS, // view: document id
    KEEP_MINE,
    QUIT,
};

struct Request
{
    RequestKind kind = RequestKind::SAVE;
    std::string path;
    int line = -1;
    int column = 0;
    int len = 0; // to select
    int pane = 0;
    int view = -1;
    int offset = 0;
    bool is_confirmed = false; // the question about unsaved changes was answered
};

// A column of tabs.
struct Pane
{
    std::vector<CodeView> views;
    int active = -1;
    bool is_select_wanted = false; // scroll the tabs to the active one
    float tab_scroll = 0.0f;
};

struct Location
{
    std::string path;
    int offset = 0;
};

struct FindBar
{
    bool is_open = false;
    bool is_focus_wanted = false;
    std::array<char, TEXT_FIELD_SIZE> needle = {};
    std::array<char, TEXT_FIELD_SIZE> replacement = {};
    SearchOptions options;
    std::vector<int> matches;
    int document_id = 0; // what matches belongs to
    int version = -1;
    std::string searched;
    SearchOptions searched_options;
};

// A line in the list of results.
struct SearchRow
{
    int file = 0;
    int hit = 0;
};

struct ProjectSearch
{
    bool is_focus_wanted = false;
    std::array<char, TEXT_FIELD_SIZE> needle = {};
    SearchOptions options;
    int generation = 0;
    std::vector<SearchFile> files;
    std::vector<SearchRow> rows;
    int hit_count = 0;
    int pending = 0;         // jobs still out
    double start_time = 0.0; // ms
};

enum class PanelTab
{
    OUTPUT,
    SEARCH,
};

struct BuildState
{
    std::string command; // the name of the one that ran last
    std::vector<OutputLine> lines;
    std::unordered_map<std::string, std::string> paths; // full ones, by what was printed
    std::unordered_map<std::string, bool> seen;         // errors, by place and message
    int error_count = 0;
    int warning_count = 0;
    bool is_running = false;
    bool has_run = false;
    bool is_stopped = false;
    int exit_code = 0;
    double start_time = 0.0; // ms
    double duration = 0.0;
};

// A folder or file in the list of project files.
struct TreeNode
{
    std::string name;
    std::string path;   // empty for a folder
    std::string badge;  // "C++", "H" and the like, or empty
    std::string folder; // of a folder: its path in the project, to know it by
    std::vector<int> children;
    bool is_open = false;
};

// A visible line of that list.
struct TreeRow
{
    int node = 0;
    int depth = 0;
};

enum class PickerKind
{
    FILES,  // Ctrl+P
    PLACES, // a name with several definitions
};

struct Picker
{
    bool is_open = false;
    bool is_new = false; // opened this frame
    PickerKind kind = PickerKind::FILES;
    std::array<char, TEXT_FIELD_SIZE> typed = {};
    std::string matched;    // what typed was when items was made
    std::vector<int> items; // numbers into files or places
    std::vector<Place> places;
    int selected = 0;
};

// A question about unsaved changes, before closing a file or the app.
struct ClosingQuestion
{
    bool is_open = false;
    bool is_quitting = false;
    Request request;
};

// Where things are in the title row, for Windows to ask: the window has no title bar of its own.
struct TitleBar
{
    float height = 32.0f;
    float menus_end = 0.0f;
    float controls_start = 0.0f; // the build command and its button
    float controls_end = 0.0f;
    float buttons_start = 0.0f; // minimize, maximize, close
    float button_width = 46.0f;
    int hovered_button = -1;
    bool is_maximized = false;
};

struct AppState
{
    TitleBar title_bar;
    std::string data_directory;
    Settings settings;
    Project project;
    int project_generation = 0;
    double project_start = 0.0; // ms, of reading it; 0 once that is done
    int current_command = 0;
    std::vector<FileEntry> files;         // of the project, by path
    std::vector<std::string> short_paths; // of the same files, from the project's folder
    double wake_delay = -1.0;             // ms until there is work to do without any input, or -1
    std::vector<TreeNode> tree;
    std::vector<int> tree_roots;
    std::vector<TreeRow> tree_rows; // what is visible with the folders open as they are
    SymbolIndex index;
    std::unordered_map<std::string, bool> file_names;     // of the project, lower case, no folder
    std::unordered_map<std::string, bool> system_headers; // asked for, by name in #include
    int project_number = 0;                               // goes up with every other project

    std::vector<Document*> documents; // from document_create
    int next_document_id = 1;
    std::vector<Pane> panes;
    int active_pane = 0;
    std::vector<Location> history;

    std::vector<Request> requests;
    FindBar find;
    ProjectSearch search;
    BuildState build;
    Picker picker;
    ClosingQuestion closing;
    bool is_panel_shown = false;
    PanelTab panel_tab = PanelTab::OUTPUT;
    bool is_about_open = false;
    std::string licenses;       // of what Hocho is built with, for the About window
    bool is_fold_chord = false; // Ctrl+M was pressed; the next key decides
    bool is_theme_changed = false;
    bool is_quit = false;
    std::string status;
    bool is_status_error = false;
    ImFont* code_font = nullptr;
};

// Start with the settings read: open the last project, or the file or project in path.
void app_init(AppState& state, const std::string& path);

// Save the settings.
void app_shutdown(AppState& state);

// Once per frame, before drawing: take in what the threads have finished, and have edited
// files parsed.
void app_update(AppState& state);

// Once per frame, after drawing: do what the interface asked for.
void app_handle_requests(AppState& state);

// The app came to the front: look for files other programs changed.
void app_on_activate(AppState& state);

// The document with this id, or the one in the active view, or nullptr.
Document* app_document(AppState& state, int id);
Document* app_active_document(AppState& state);
CodeView* app_active_view(AppState& state);

// The position of a document with unsaved changes after start, or -1.
int app_next_modified(const AppState& state, int start);

// A path relative to the project, if it's inside.
std::string app_short_path(const AppState& state, const std::string& path);

// Open or close a folder in the list of project files.
void app_toggle_folder(AppState& state, int node);

// Show a message in the status bar.
void app_set_status(AppState& state, const std::string& status, bool is_error = false);
