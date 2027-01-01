#include "app.hpp"

#include "build_process.hpp"
#include "dialogs.hpp"
#include "images.hpp"
#include "log.hpp"
#include "resolver.hpp"
#include "system_headers.hpp"
#include "widgets.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cstring>
#include <unordered_map>

constexpr double MAX_MERGE_MS = 4.0; // of taking in results per frame, to keep typing smooth
constexpr int RESULTS_AT_ONCE = 16;
constexpr int LARGE_FILE_SIZE = 1000 * 1000;
constexpr double PARSE_PAUSE_MS = 250.0;
constexpr int FILES_PER_SEARCH_JOB = 48;
constexpr int MAX_SEARCH_HITS = 20000;
constexpr size_t MAX_OUTPUT_LINES = 100000;
constexpr size_t MAX_HISTORY = 200;
constexpr size_t MAX_PANES = 4;
constexpr size_t MAX_SYSTEM_HEADERS = 3000;
constexpr size_t MAX_OPEN_ROOTS = 4; // folders

static double now_ms();
static void open_project(AppState& state, const std::string& path);
static void remember_project(AppState& state);
static void rescan_project(AppState& state);
static void apply_file_list(AppState& state, std::vector<FileEntry>& entries);
static void build_tree(AppState& state);
static void add_child(AppState& state, int parent, int child);
static void list_tree_rows(AppState& state);
static void add_tree_rows(AppState& state, const std::vector<int>& nodes, int depth);
static void apply_parse(AppState& state, JobResult& result);
static void apply_search(AppState& state, JobResult& result);
static void follow_includes(AppState& state, const FileSymbols& symbols);
static void request_parses(AppState& state);
static void update_build(AppState& state);
static std::string resolve_output_path(const AppState& state, const std::string& path);
static void attach_diagnostics(const AppState& state, Document& document, size_t first_line);
static Document* find_document(AppState& state, const std::string& path);
static bool open_file(AppState& state, const std::string& path);
static void go_to(AppState& state, const Request& request);
static void push_history(AppState& state);
static void go_back(AppState& state);
static bool save(AppState& state, Document& document);
static bool save_all(AppState& state);
static void close_view(AppState& state, const Request& request);
static void drop_unused_documents(AppState& state);
static void split(AppState& state);
static void start_build(AppState& state, int command);
static void start_search(AppState& state);
static void go_to_definition(AppState& state, int offset);
static void open_include(AppState& state, const std::string& include);
static void open_preview(AppState& state);
static void open_link(AppState& state, const std::string& link);
static void create_file(AppState& state, bool is_project);
static void quit(AppState& state, const Request& request);
static std::string start_directory(AppState& state);
static bool is_path_before(const FileEntry& a, const FileEntry& b);

void app_init(AppState& state, const std::string& path)
{
    state.panes.push_back({});
    if (!path.empty())
    {
        Request request;
        request.kind = RequestKind::OPEN;
        request.path = files_absolute("", path);
        state.requests.push_back(request);
    }
    else if (!state.settings.projects.empty() &&
             files_write_time(state.settings.projects[0].path) != 0)
    {
        open_project(state, state.settings.projects[0].path);
    }
}

void app_shutdown(AppState& state)
{
    remember_project(state);
    if (!settings_save(state.settings, state.data_directory))
    {
        log_error("can't write the settings in %s", state.data_directory.c_str());
    }
    for (Document* document : state.documents)
    {
        document_destroy(document);
    }
    state.documents.clear();
}

void app_update(AppState& state)
{
    double start = now_ms();
    std::vector<JobResult> results;
    jobs_take_results(results, RESULTS_AT_ONCE);
    while (!results.empty())
    {
        for (JobResult& result : results)
        {
            switch (result.kind)
            {
                case JobKind::LIST_FILES:
                    if (result.generation == state.project_generation)
                    {
                        apply_file_list(state, result.entries);
                    }
                    break;
                case JobKind::PARSE:
                    apply_parse(state, result);
                    break;
                case JobKind::SEARCH:
                    apply_search(state, result);
                    break;
            }
        }
        if (now_ms() - start > MAX_MERGE_MS)
        {
            SetEvent((HANDLE)jobs_wake_event()); // the rest in the next frame
            break;
        }
        jobs_take_results(results, RESULTS_AT_ONCE);
    }
    for (Document* document : state.documents)
    {
        document_update(*document);
    }
    for (Pane& pane : state.panes)
    {
        for (CodeView& view : pane.views)
        {
            code_view_follow(view, *app_document(state, view.document_id));
        }
    }
    request_parses(state);
    if (state.project_start > 0.0 && !state.files.empty() && jobs_pending() == 0)
    {
        size_t system_count = 0;
        size_t system_bytes = 0;
        for (const IndexFile& file : state.index.files)
        {
            system_count += file.is_system ? file.symbols.symbols.size() : 0;
            system_bytes += file.is_system ? file.symbols.symbols.capacity() * sizeof(Symbol) +
                                                 file.symbols.pool.capacity() +
                                                 file.names.capacity() * sizeof(int) +
                                                 file.symbols.bodies.capacity() * sizeof(Body)
                                           : 0;
        }
        log_info("read %d files, %d symbols, and %d from Windows (%d KB), %d names, in %.0f ms",
                 (int)state.files.size(), state.index.symbol_count, (int)system_count,
                 (int)(system_bytes / 1024), (int)state.index.names.size(),
                 now_ms() - state.project_start);
        state.project_start = 0.0;
    }
    update_build(state);
}

void app_handle_requests(AppState& state)
{
    std::vector<Request> requests;
    requests.swap(state.requests);
    for (const Request& request : requests)
    {
        switch (request.kind)
        {
            case RequestKind::OPEN_DIALOG:
            {
                Request open;
                open.kind = RequestKind::OPEN;
                if (dialogs_open_file(start_directory(state), open.path))
                {
                    go_to(state, open);
                }
                break;
            }
            case RequestKind::OPEN:
                go_to(state, request);
                break;
            case RequestKind::NEW_FILE:
                create_file(state, false);
                break;
            case RequestKind::NEW_PROJECT:
                create_file(state, true);
                break;
            case RequestKind::SAVE:
                if (app_active_document(state) != nullptr)
                {
                    save(state, *app_active_document(state));
                }
                break;
            case RequestKind::SAVE_ALL:
                save_all(state);
                break;
            case RequestKind::CLOSE_VIEW:
                close_view(state, request);
                break;
            case RequestKind::SPLIT:
                split(state);
                break;
            case RequestKind::BUILD:
                start_build(state, request.view);
                break;
            case RequestKind::STOP_BUILD:
                state.build.is_stopped = state.build.is_running;
                build_process_stop();
                break;
            case RequestKind::SEARCH_PROJECT:
                start_search(state);
                break;
            case RequestKind::GO_TO_DEFINITION:
                // Unless something else was opened since the click
                if (app_active_document(state) != nullptr &&
                    app_active_document(state)->id == request.view)
                {
                    go_to_definition(state, request.offset);
                }
                break;
            case RequestKind::OPEN_INCLUDE:
                if (app_active_document(state) != nullptr)
                {
                    open_include(state, request.path);
                }
                break;
            case RequestKind::GO_BACK:
                go_back(state);
                break;
            case RequestKind::PREVIEW:
                open_preview(state);
                break;
            case RequestKind::OPEN_LINK:
                open_link(state, request.path);
                break;
            case RequestKind::RELOAD_THEIRS:
            case RequestKind::KEEP_MINE:
            {
                Document* document = app_document(state, request.view);
                if (document == nullptr)
                {
                    break;
                }
                document->is_changed_on_disk = false;
                document->write_time = files_write_time(document->path);
                if (request.kind == RequestKind::RELOAD_THEIRS && !document_reload(*document))
                {
                    app_set_status(state, "Can't read " + document->path, true);
                }
                break;
            }
            case RequestKind::QUIT:
                quit(state, request);
                break;
        }
    }
}

void app_on_activate(AppState& state)
{
    for (Document* document : state.documents)
    {
        uint64_t write_time = files_write_time(document->path);
        if (write_time == 0 || write_time == document->write_time)
        {
            continue;
        }
        if (text_buffer_is_modified(document->buffer))
        {
            document->is_changed_on_disk = true; // the interface asks what to do
        }
        else if (document_reload(*document))
        {
            app_set_status(state, document->name + " was changed by another program; reloaded");
        }
    }
    if (!state.project.path.empty())
    {
        rescan_project(state);
    }
}

Document* app_document(AppState& state, int id)
{
    for (Document* document : state.documents)
    {
        if (document->id == id)
        {
            return document;
        }
    }
    return nullptr;
}

Document* app_active_document(AppState& state)
{
    CodeView* view = app_active_view(state);
    return view == nullptr ? nullptr : app_document(state, view->document_id);
}

CodeView* app_active_view(AppState& state)
{
    Pane& pane = state.panes[(size_t)state.active_pane];
    bool has_view = pane.active >= 0 && pane.active < (int)pane.views.size();
    return has_view ? &pane.views[(size_t)pane.active] : nullptr;
}

int app_next_modified(const AppState& state, int start)
{
    for (int i = start; i < (int)state.documents.size(); i++)
    {
        if (text_buffer_is_modified(state.documents[(size_t)i]->buffer))
        {
            return i;
        }
    }
    return -1;
}

std::string app_short_path(const AppState& state, const std::string& path)
{
    const std::string& directory = state.project.directory;
    bool is_inside =
        !directory.empty() && path.size() > directory.size() + 1 &&
        files_key(path.substr(0, directory.size() + 1)) == files_key(directory + "\\");
    return is_inside ? path.substr(directory.size() + 1) : path;
}

void app_toggle_folder(AppState& state, int node)
{
    state.tree[(size_t)node].is_open = !state.tree[(size_t)node].is_open;
    list_tree_rows(state);
}

void app_set_status(AppState& state, const std::string& status, bool is_error)
{
    state.status = status;
    state.is_status_error = is_error;
    if (is_error)
    {
        log_error("%s", status.c_str());
    }
}

static double now_ms()
{
    LARGE_INTEGER frequency;
    LARGE_INTEGER counter;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return (double)counter.QuadPart * 1000.0 / (double)frequency.QuadPart;
}

// -------------------------------------------------------------------------
// Project
// -------------------------------------------------------------------------

static void open_project(AppState& state, const std::string& path)
{
    Project project;
    std::string error;
    if (!project_load(path, project, error))
    {
        app_set_status(state, error, true);
        return;
    }

    bool is_same = files_key(path) == files_key(state.project.path);
    std::string command = is_same && state.current_command < (int)state.project.commands.size()
                              ? state.project.commands[(size_t)state.current_command].name
                              : "";
    if (!is_same)
    {
        remember_project(state);
        symbol_index_clear(state.index);
        state.files.clear();
        state.short_paths.clear();
        state.system_headers.clear();
        state.project_number++;
        state.tree.clear();
        state.tree_roots.clear();
        state.tree_rows.clear();
        for (Document* document : state.documents)
        {
            document->parsed_version = -1; // put them in the new index
        }
    }
    state.project = project;
    state.current_command = 0;
    std::vector<std::string> files;
    for (const RecentProject& recent : state.settings.projects)
    {
        if (files_key(recent.path) == files_key(path))
        {
            command = is_same ? command : recent.command;
            files = recent.files;
        }
    }
    for (size_t i = 0; i < project.commands.size(); i++)
    {
        if (project.commands[i].name == command)
        {
            state.current_command = (int)i;
        }
    }
    for (const std::string& file : files)
    {
        if (!is_same && files_write_time(file) != 0)
        {
            open_file(state, file);
        }
    }
    remember_project(state);
    state.project_start = now_ms();
    rescan_project(state);
    app_set_status(state, "");
}

// Put the open project first in the settings, with what is open now.
static void remember_project(AppState& state)
{
    if (state.project.path.empty())
    {
        return;
    }
    RecentProject recent;
    recent.path = state.project.path;
    if (state.current_command < (int)state.project.commands.size())
    {
        recent.command = state.project.commands[(size_t)state.current_command].name;
    }
    for (const Document* document : state.documents)
    {
        recent.files.push_back(document->path);
    }
    std::vector<RecentProject>& projects = state.settings.projects;
    for (size_t i = projects.size(); i-- > 0;)
    {
        if (files_key(projects[i].path) == files_key(recent.path))
        {
            projects.erase(projects.begin() + (long long)i);
        }
    }
    projects.insert(projects.begin(), recent);
}

static void rescan_project(AppState& state)
{
    state.project_generation++;
    jobs_set_generation(JobKind::LIST_FILES, state.project_generation);
    jobs_set_generation(JobKind::PARSE, state.project_generation);
    Job job;
    job.kind = JobKind::LIST_FILES;
    job.generation = state.project_generation;
    job.paths = state.project.folders;
    job.extensions = state.project.extensions;
    jobs_push_first(std::move(job));
}

// The project's files as they are now: parse the new and changed ones.
static void apply_file_list(AppState& state, std::vector<FileEntry>& entries)
{
    std::sort(entries.begin(), entries.end(), is_path_before);

    // Nearly always nothing has changed: this runs whenever the window comes to the front
    bool is_same = entries.size() == state.files.size() && state.project_start == 0.0;
    for (size_t i = 0; i < entries.size() && is_same; i++)
    {
        is_same = entries[i].write_time == state.files[i].write_time &&
                  entries[i].path == state.files[i].path;
    }
    if (is_same)
    {
        return;
    }

    size_t kept = 0;
    for (size_t i = 0; i < entries.size(); i++)
    {
        // Folders of a project may overlap
        bool is_double =
            kept > 0 && files_key(entries[kept - 1].path) == files_key(entries[i].path);
        if (!is_double)
        {
            if (kept != i)
            {
                entries[kept] = std::move(entries[i]);
            }
            kept++;
        }
    }
    entries.resize(kept);

    std::unordered_map<std::string, bool> present;
    bool is_changed = entries.size() != state.files.size();
    for (size_t i = 0; i < entries.size(); i++)
    {
        const FileEntry& entry = entries[i];
        present[files_key(entry.path)] = true;
        is_changed = is_changed || entry.path != state.files[i].path;
        int file = symbol_index_file(state.index, entry.path);
        bool is_known =
            file >= 0 && state.index.files[(size_t)file].write_time == entry.write_time;
        if (!is_known && document_is_code(entry.path) &&
            find_document(state, entry.path) == nullptr)
        {
            Job job;
            job.kind = JobKind::PARSE;
            job.generation = state.project_generation;
            job.paths.push_back(entry.path);
            jobs_push(std::move(job));
        }
    }
    for (const IndexFile& file : state.index.files)
    {
        bool is_gone = !file.is_system && !file.symbols.symbols.empty() &&
                       !present[files_key(file.path)] &&
                       find_document(state, file.path) == nullptr;
        if (is_gone)
        {
            symbol_index_remove_file(state.index, std::string(file.path));
        }
    }
    state.files = std::move(entries);
    if (is_changed)
    {
        build_tree(state);
    }
}

// state.files is sorted, so the list is too. Folders that were open stay open.
static void build_tree(AppState& state)
{
    std::unordered_map<std::string, bool> open_folders;
    bool is_first = state.tree.empty();
    for (const TreeNode& node : state.tree)
    {
        if (node.path.empty())
        {
            open_folders[node.folder] = node.is_open;
        }
    }

    state.tree.clear();
    state.tree_roots.clear();
    std::unordered_map<std::string, int> folders;
    state.short_paths.clear();
    state.file_names.clear();
    for (const FileEntry& entry : state.files)
    {
        std::string path = app_short_path(state, entry.path);
        state.short_paths.push_back(path);
        state.file_names[files_key(files_name(path))] = true;
        int parent = -1;
        size_t start = 0;
        size_t slash = path.find('\\');
        while (slash != std::string::npos)
        {
            std::string folder = path.substr(0, slash);
            auto found = folders.find(folder);
            int child = found != folders.end() ? found->second : -1;
            if (child < 0)
            {
                child = (int)state.tree.size();
                folders[folder] = child;
                TreeNode node;
                node.name = path.substr(start, slash - start);
                node.folder = folder;
                node.is_open = open_folders[folder];
                state.tree.push_back(node);
                add_child(state, parent, child);
            }
            parent = child;
            start = slash + 1;
            slash = path.find('\\', start);
        }
        TreeNode leaf;
        leaf.path = entry.path;
        leaf.name = path.substr(start);
        leaf.badge = file_badge(files_extension(leaf.name));
        state.tree.push_back(leaf);
        add_child(state, parent, (int)state.tree.size() - 1);
    }

    // A new project starts with its top folders open, if there are only a few
    if (is_first && state.tree_roots.size() <= MAX_OPEN_ROOTS)
    {
        for (int root : state.tree_roots)
        {
            state.tree[(size_t)root].is_open = true;
        }
    }
    list_tree_rows(state);
}

static void add_child(AppState& state, int parent, int child)
{
    (parent < 0 ? state.tree_roots : state.tree[(size_t)parent].children).push_back(child);
}

static void list_tree_rows(AppState& state)
{
    state.tree_rows.clear();
    add_tree_rows(state, state.tree_roots, 0);
}

// Folders before files.
static void add_tree_rows(AppState& state, const std::vector<int>& nodes, int depth)
{
    for (int i : nodes)
    {
        const TreeNode& node = state.tree[(size_t)i];
        if (node.path.empty())
        {
            state.tree_rows.push_back({ i, depth });
            if (node.is_open)
            {
                add_tree_rows(state, node.children, depth + 1);
            }
        }
    }
    for (int i : nodes)
    {
        if (!state.tree[(size_t)i].path.empty())
        {
            state.tree_rows.push_back({ i, depth });
        }
    }
}

static void apply_parse(AppState& state, JobResult& result)
{
    if (result.is_system)
    {
        if (result.generation == state.project_number && !result.symbols.symbols.empty())
        {
            follow_includes(state, result.symbols);
            symbol_index_set_file(state.index, result.path, result.write_time,
                                  std::move(result.symbols), true);
        }
        return;
    }
    if (result.has_text)
    {
        Document* document = app_document(state, result.document_id);
        if (document == nullptr)
        {
            return;
        }
        document->is_parsing = false;
        document_set_parsed(*document, std::move(result.folds), std::move(result.line_states),
                            result.version, result.change_count);
    }
    else if (find_document(state, result.path) != nullptr ||
             result.generation != state.project_generation)
    {
        return; // the open one is newer than the file
    }
    follow_includes(state, result.symbols);
    symbol_index_set_file(state.index, result.path, result.write_time, std::move(result.symbols));
}

// Have the headers of Windows that a file includes read too, and those that they include.
static void follow_includes(AppState& state, const FileSymbols& symbols)
{
    for (PoolText include : symbols.includes)
    {
        std::string name = files_key(std::string(parser_text(symbols, include)));
        bool is_known = state.file_names.count(files_name(name)) > 0 ||
                        state.system_headers.count(name) > 0 ||
                        state.system_headers.size() >= MAX_SYSTEM_HEADERS;
        if (is_known)
        {
            continue;
        }
        state.system_headers[name] = true;
        Job job;
        job.kind = JobKind::PARSE;
        job.is_system = true;
        job.generation = state.project_number;
        job.paths = system_headers_candidates(name);
        if (!job.paths.empty())
        {
            jobs_push(std::move(job));
        }
    }
}

// Have open files parsed again after edits, one job per file at a time.
static void request_parses(AppState& state)
{
    state.wake_delay = -1.0;
    double now = now_ms();
    for (Document* document : state.documents)
    {
        int version = document->buffer.version;
        if (!document->is_code || document->is_parsing || document->parsed_version == version)
        {
            continue;
        }

        // A large file takes a moment to copy: do that in a pause, not between two letters
        if (document->seen_version != version)
        {
            document->seen_version = version;
            document->last_edit_time = now;
        }
        double left = document->last_edit_time + PARSE_PAUSE_MS - now;
        bool is_large = text_buffer_size(document->buffer) > LARGE_FILE_SIZE;
        if (is_large && left > 0.0 && document->parsed_version >= 0)
        {
            state.wake_delay = state.wake_delay < 0.0 ? left : std::min(state.wake_delay, left);
            continue;
        }
        Job job;
        job.kind = JobKind::PARSE;
        job.generation = state.project_generation;
        job.paths.push_back(document->path);
        job.has_text = true;
        job.text = text_buffer_text(document->buffer);
        job.version = version;
        job.change_count = document->buffer.changes.size();
        job.document_id = document->id;
        document->is_parsing = true;
        jobs_push_first(std::move(job));
    }
}

// -------------------------------------------------------------------------
// Files and views
// -------------------------------------------------------------------------

static Document* find_document(AppState& state, const std::string& path)
{
    std::string key = files_key(path);
    for (Document* document : state.documents)
    {
        if (files_key(document->path) == key)
        {
            return document;
        }
    }
    return nullptr;
}

// Show a file in the active pane, opening it if needed. Returns false if it can't be opened.
static bool open_file(AppState& state, const std::string& path)
{
    Document* document = find_document(state, path);
    if (document == nullptr)
    {
        document = document_create(state.next_document_id++);
        std::string error;
        if (!document_load(*document, path, error))
        {
            app_set_status(state, error, true);
            document_destroy(document);
            return false;
        }
        attach_diagnostics(state, *document, 0);
        state.documents.push_back(document);
    }

    Pane& pane = state.panes[(size_t)state.active_pane];
    pane.is_select_wanted = true;
    for (size_t i = 0; i < pane.views.size(); i++)
    {
        if (pane.views[i].document_id == document->id && !pane.views[i].is_preview)
        {
            pane.active = (int)i;
            pane.views[i].is_focus_wanted = true;
            return true;
        }
    }
    CodeView view;
    view.document_id = document->id;
    view.changes_seen = document->buffer.changes.size();
    view.is_focus_wanted = true;
    pane.views.push_back(view);
    pane.active = (int)pane.views.size() - 1;
    return true;
}

static void go_to(AppState& state, const Request& request)
{
    if (files_extension(request.path) == "hocho" && request.line < 0)
    {
        open_project(state, request.path);
        return;
    }
    push_history(state);
    if (!open_file(state, request.path) || request.line < 0)
    {
        return;
    }
    CodeView* view = app_active_view(state);
    Document* document = app_active_document(state);
    code_view_go_to_line(*view, *document, request.line, request.column);
    if (request.len > 0)
    {
        code_view_select(*view, *document, view->cursor, view->cursor + request.len);
    }
}

// Remember where the cursor is, for Alt+Left.
static void push_history(AppState& state)
{
    const CodeView* view = app_active_view(state);
    const Document* document = app_active_document(state);
    if (document == nullptr)
    {
        return;
    }
    bool is_same = !state.history.empty() && state.history.back().path == document->path &&
                   state.history.back().offset == view->cursor;
    if (!is_same)
    {
        state.history.push_back({ document->path, view->cursor });
    }
    if (state.history.size() > MAX_HISTORY)
    {
        state.history.erase(state.history.begin());
    }
}

static void go_back(AppState& state)
{
    if (state.history.empty())
    {
        return;
    }
    Location location = state.history.back();
    state.history.pop_back();
    if (open_file(state, location.path))
    {
        code_view_go_to(*app_active_view(state), *app_active_document(state), location.offset);
    }
}

static bool save(AppState& state, Document& document)
{
    if (!document_save(document))
    {
        app_set_status(state, "Can't write " + document.path, true);
        return false;
    }
    app_set_status(state, "Saved " + document.name);
    if (files_key(document.path) == files_key(state.project.path))
    {
        open_project(state, document.path); // its folders or commands may have changed
    }
    return true;
}

static bool save_all(AppState& state)
{
    bool is_saved = true;
    for (size_t i = 0; i < state.documents.size(); i++)
    {
        if (text_buffer_is_modified(state.documents[i]->buffer))
        {
            is_saved = save(state, *state.documents[i]) && is_saved;
        }
    }
    return is_saved;
}

static void close_view(AppState& state, const Request& request)
{
    Pane& pane = state.panes[(size_t)request.pane];
    if (request.view < 0 || request.view >= (int)pane.views.size())
    {
        return;
    }
    Document* document = app_document(state, pane.views[(size_t)request.view].document_id);
    int view_count = 0;
    for (const Pane& other : state.panes)
    {
        for (const CodeView& view : other.views)
        {
            view_count += view.document_id == document->id ? 1 : 0;
        }
    }
    if (view_count == 1 && text_buffer_is_modified(document->buffer) && !request.is_confirmed)
    {
        state.closing.is_open = true;
        state.closing.is_quitting = false;
        state.closing.request = request;
        return;
    }

    pane.views.erase(pane.views.begin() + request.view);
    if (pane.active >= request.view && pane.active > 0)
    {
        pane.active--;
    }
    pane.active = std::min(pane.active, (int)pane.views.size() - 1);
    pane.is_select_wanted = true;
    if (pane.views.empty() && state.panes.size() > 1)
    {
        state.panes.erase(state.panes.begin() + request.pane);
        state.active_pane = std::min(state.active_pane, (int)state.panes.size() - 1);
    }
    if (app_active_view(state) != nullptr)
    {
        app_active_view(state)->is_focus_wanted = true;
    }
    drop_unused_documents(state);
}

static void drop_unused_documents(AppState& state)
{
    bool has_preview = false;
    for (const Pane& pane : state.panes)
    {
        for (const CodeView& view : pane.views)
        {
            has_preview = has_preview || view.is_preview;
        }
    }
    if (!has_preview)
    {
        images_clear();
    }
    for (size_t i = state.documents.size(); i-- > 0;)
    {
        bool is_used = false;
        for (const Pane& pane : state.panes)
        {
            for (const CodeView& view : pane.views)
            {
                is_used = is_used || view.document_id == state.documents[i]->id;
            }
        }
        if (is_used)
        {
            continue;
        }
        // The index may hold edits that were thrown away: read the file again
        if (text_buffer_is_modified(state.documents[i]->buffer))
        {
            Job job;
            job.kind = JobKind::PARSE;
            job.generation = state.project_generation;
            job.paths.push_back(state.documents[i]->path);
            jobs_push(std::move(job));
        }
        document_destroy(state.documents[i]);
        state.documents.erase(state.documents.begin() + (long long)i);
    }
}

static void split(AppState& state)
{
    const CodeView* active = app_active_view(state);
    if (active == nullptr || state.panes.size() >= MAX_PANES)
    {
        return;
    }
    CodeView view;
    view.document_id = active->document_id;
    view.is_preview = active->is_preview;
    view.cursor = active->cursor;
    view.anchor = active->cursor;
    view.scroll_y = active->scroll_y;
    view.changes_seen = active->changes_seen;
    view.is_focus_wanted = true;
    Pane pane;
    pane.views.push_back(view);
    pane.active = 0;
    state.panes.insert(state.panes.begin() + state.active_pane + 1, pane);
    state.active_pane++;
}

// Put a page of the active markdown file in a tab beside it, or show the one there is.
static void open_preview(AppState& state)
{
    const Document* document = app_active_document(state);
    const CodeView* source = app_active_view(state);
    if (document == nullptr || !document->is_markdown || source->is_preview)
    {
        return;
    }
    Pane& pane = state.panes[(size_t)state.active_pane];
    int line = text_buffer_line_of(document->buffer, source->cursor);
    pane.is_select_wanted = true;
    for (size_t i = 0; i < pane.views.size(); i++)
    {
        if (pane.views[i].is_preview && pane.views[i].document_id == document->id)
        {
            pane.active = (int)i;
            pane.views[i].is_focus_wanted = true;
            return;
        }
    }
    CodeView view;
    view.document_id = document->id;
    view.changes_seen = document->buffer.changes.size();
    view.is_preview = true;
    view.is_focus_wanted = true;
    view.preview.wanted_line = line;
    pane.views.insert(pane.views.begin() + pane.active + 1, view);
    pane.active++;
}

// Web addresses go to the browser, files to a tab. Nothing else is opened or run.
static void open_link(AppState& state, const std::string& link)
{
    bool is_web = link.compare(0, 7, "http://") == 0 || link.compare(0, 8, "https://") == 0;
    if (is_web)
    {
        ShellExecuteW(nullptr, L"open", files_to_wide(link).c_str(), nullptr, nullptr,
                      SW_SHOWNORMAL);
        return;
    }
    const Document* document = app_active_document(state);
    std::string path = link.substr(0, link.find('#'));
    Request request;
    request.kind = RequestKind::OPEN;
    request.path = files_absolute(files_directory(document->path), path);
    bool is_network =
        request.path.compare(0, 2, "\\\\") == 0 && document->path.compare(0, 2, "\\\\") != 0;
    if (path.empty() || is_network || files_write_time(request.path) == 0)
    {
        app_set_status(state, "Nothing at " + link);
        return;
    }
    request.line = 0; // a project file is opened as text too
    go_to(state, request);
}

static void create_file(AppState& state, bool is_project)
{
    std::string path;
    if (!dialogs_new_file(start_directory(state), is_project, path))
    {
        return;
    }
    if (!files_write(path, is_project ? project_template() : std::string()))
    {
        app_set_status(state, "Can't write " + path, true);
        return;
    }
    if (is_project)
    {
        open_project(state, path);
    }
    else if (!state.project.path.empty())
    {
        rescan_project(state);
    }
    open_file(state, path);
}

static std::string start_directory(AppState& state)
{
    const Document* document = app_active_document(state);
    return document != nullptr ? files_directory(document->path) : state.project.directory;
}

static void quit(AppState& state, const Request& request)
{
    if (app_next_modified(state, 0) >= 0 && !request.is_confirmed)
    {
        state.closing.is_open = true;
        state.closing.is_quitting = true;
        state.closing.request = request;
        return;
    }
    state.is_quit = true;
}

// -------------------------------------------------------------------------
// Build
// -------------------------------------------------------------------------

static void start_build(AppState& state, int command)
{
    if (command >= 0)
    {
        state.current_command = command;
    }
    if (state.project.path.empty())
    {
        app_set_status(state, "Open a project first: it says what to build", true);
        return;
    }
    if (state.current_command >= (int)state.project.commands.size())
    {
        app_set_status(state, "The project file has no [[command]] to run", true);
        return;
    }
    if (state.build.is_running || !save_all(state))
    {
        return;
    }

    const BuildCommand& run = state.project.commands[(size_t)state.current_command];
    state.build = BuildState{};
    state.build.command = run.name;
    state.build.has_run = true;
    state.build.start_time = now_ms();
    state.is_panel_shown = true;
    state.panel_tab = PanelTab::OUTPUT;
    for (Document* document : state.documents)
    {
        document->diagnostics.clear();
    }
    state.build.is_running = build_process_start(run.run, state.project.directory);
    if (!state.build.is_running)
    {
        state.build.exit_code = -1;
        app_set_status(state, "Can't run " + run.run, true);
        return;
    }
    app_set_status(state, "");
}

static void update_build(AppState& state)
{
    BuildState& build = state.build;
    if (!build.is_running)
    {
        return;
    }

    // Asked first, so the lines taken after it are all there are
    int exit_code = 0;
    bool is_finished = build_process_take_finished(exit_code);
    std::vector<std::string> lines;
    build_process_take_lines(lines);
    size_t first_new = build.lines.size();
    for (const std::string& text : lines)
    {
        if (build.lines.size() >= MAX_OUTPUT_LINES)
        {
            break;
        }
        OutputLine line = build_output_parse(text);
        if (!line.path.empty())
        {
            auto known = build.paths.find(line.path);
            if (known == build.paths.end())
            {
                known =
                    build.paths.insert({ line.path, resolve_output_path(state, line.path) }).first;
            }
            line.path = known->second;
        }
        build.error_count += line.kind == OutputKind::FAILURE ? 1 : 0;
        build.warning_count += line.kind == OutputKind::WARNING ? 1 : 0;
        if (line.kind != OutputKind::PLAIN && !line.path.empty())
        {
            // An error in a header comes once per file that includes it
            std::string key = line.path + "|" + std::to_string(line.line) + "|" + line.message;
            line.is_repeated = build.seen.count(key) > 0;
            build.seen[key] = true;
        }
        build.lines.push_back(std::move(line));
    }
    for (Document* document : state.documents)
    {
        attach_diagnostics(state, *document, first_new);
    }
    if (is_finished)
    {
        build.is_running = false;
        build.seen.clear();
        build.exit_code = exit_code;
        build.duration = now_ms() - build.start_time;
        app_on_activate(state); // the build may have written files
    }
}

// The full path of a file a compiler named, or empty if there is no such file.
static std::string resolve_output_path(const AppState& state, const std::string& path)
{
    std::string full = files_absolute(state.project.directory, path);
    if (files_write_time(full) != 0)
    {
        return full;
    }

    // Printed relative to some other folder: a project file that ends the same
    std::string key = "\\" + files_key(path);
    while (key.compare(0, 4, "\\..\\") == 0)
    {
        key.erase(0, 3);
    }
    for (const FileEntry& entry : state.files)
    {
        std::string candidate = files_key(entry.path);
        if (candidate.size() > key.size() &&
            candidate.compare(candidate.size() - key.size(), key.size(), key) == 0)
        {
            return entry.path;
        }
    }
    return "";
}

// Underline what the last build said about this file. Lines edited since then are left alone:
// they were cleared, and only a file that hasn't changed since gets them again.
static void attach_diagnostics(const AppState& state, Document& document, size_t first_line)
{
    if (!state.build.is_running && text_buffer_is_modified(document.buffer))
    {
        return;
    }
    std::string key = files_key(document.path);
    for (size_t i = first_line; i < state.build.lines.size(); i++)
    {
        const OutputLine& line = state.build.lines[i];
        bool is_here = line.kind != OutputKind::PLAIN && !line.is_repeated && line.line >= 0 &&
                       line.path.size() == key.size() && files_key(line.path) == key &&
                       line.line < text_buffer_line_count(document.buffer);
        if (is_here)
        {
            document.diagnostics.push_back(
                { line.line, line.column, line.kind == OutputKind::FAILURE, line.message });
        }
    }
}

// -------------------------------------------------------------------------
// Finding things
// -------------------------------------------------------------------------

static void start_search(AppState& state)
{
    ProjectSearch& search = state.search;
    search.generation++;
    search.files.clear();
    search.rows.clear();
    search.hit_count = 0;
    search.pending = 0;
    search.start_time = now_ms();
    jobs_set_generation(JobKind::SEARCH, search.generation);
    std::string needle = search.needle.data();
    if (needle.empty())
    {
        return;
    }

    // Unsaved files are searched here, as they are now; the rest on the threads
    std::vector<int> positions;
    Job job;
    job.kind = JobKind::SEARCH;
    job.generation = search.generation;
    job.needle = needle;
    job.options = search.options;
    std::vector<const Document*> unsaved;
    for (int i = app_next_modified(state, 0); i >= 0; i = app_next_modified(state, i + 1))
    {
        unsaved.push_back(state.documents[(size_t)i]);
    }
    for (const FileEntry& entry : state.files)
    {
        const Document* document = nullptr;
        for (const Document* candidate : unsaved)
        {
            document = candidate->path == entry.path ? candidate : document;
        }
        if (document != nullptr)
        {
            JobResult result;
            result.kind = JobKind::SEARCH;
            result.generation = search.generation;
            std::string text = text_buffer_text(document->buffer);
            search_find(text, needle, search.options, MAX_SEARCH_HITS, positions);
            if (!positions.empty())
            {
                SearchFile file;
                file.path = entry.path;
                search_hits(text, positions, (int)needle.size(), file.hits);
                result.files.push_back(std::move(file));
            }
            search.pending++;
            apply_search(state, result);
            continue;
        }
        job.paths.push_back(entry.path);
        if (job.paths.size() == (size_t)FILES_PER_SEARCH_JOB)
        {
            jobs_push_first(Job(job));
            search.pending++;
            job.paths.clear();
        }
    }
    if (!job.paths.empty())
    {
        jobs_push_first(std::move(job));
        search.pending++;
    }
}

static void apply_search(AppState& state, JobResult& result)
{
    ProjectSearch& search = state.search;
    if (result.generation != search.generation)
    {
        return;
    }
    search.pending--;
    for (SearchFile& file : result.files)
    {
        if (search.hit_count >= MAX_SEARCH_HITS)
        {
            break;
        }
        int index = (int)search.files.size();
        for (int i = 0; i < (int)file.hits.size(); i++)
        {
            search.rows.push_back({ index, i });
        }
        search.hit_count += (int)file.hits.size();
        search.files.push_back(std::move(file));
    }
    if (search.pending == 0)
    {
        log_info("search took %.0f ms, %d found", now_ms() - search.start_time, search.hit_count);
    }
}

static void go_to_definition(AppState& state, int offset)
{
    const Document* document = app_active_document(state);
    if (document == nullptr)
    {
        return;
    }
    CodeContext context = { &state.index, &document->buffer, document->edited, offset,
                            document->path };
    std::vector<Place> places;
    resolver_definitions(context, text_buffer_line_of(document->buffer, offset), places);
    if (places.empty())
    {
        int start = offset;
        while (start > 0 && lexer_is_name(text_buffer_at(document->buffer, start - 1)))
        {
            start--;
        }
        app_set_status(state, "No definition of " +
                                  text_buffer_range(document->buffer, start, offset) +
                                  " in the project");
        return;
    }
    if (places.size() > 1)
    {
        state.picker = Picker{};
        state.picker.is_open = true;
        state.picker.is_new = true;
        state.picker.kind = PickerKind::PLACES;
        state.picker.places = places;
        return;
    }
    if (places[0].path.empty())
    {
        push_history(state);
        code_view_go_to(*app_active_view(state), *app_active_document(state), places[0].offset);
        return;
    }
    Request request;
    request.kind = RequestKind::OPEN;
    request.path = places[0].path;
    request.line = places[0].line;
    request.column = places[0].column;
    go_to(state, request);
}

static void open_include(AppState& state, const std::string& include)
{
    Request request;
    request.kind = RequestKind::OPEN;
    const Document* document = app_active_document(state);
    request.path = files_absolute(files_directory(document->path), include);
    if (files_write_time(request.path) == 0)
    {
        request.path = resolve_output_path(state, include);
    }
    if (request.path.empty())
    {
        app_set_status(state, include + " is not in the project");
        return;
    }
    go_to(state, request);
}

static bool is_path_before(const FileEntry& a, const FileEntry& b)
{
    return _stricmp(a.path.c_str(), b.path.c_str()) < 0;
}
