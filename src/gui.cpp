#include "gui.hpp"

#include "search.hpp"
#include "theme.hpp"
#include "version.hpp"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

constexpr float UI_FONT_SIZE = 17.0f;
constexpr float SPLITTER_WIDTH = 6.0f; // at 100%
constexpr float MIN_TREE_WIDTH = 120.0f;
constexpr float MIN_PANEL_HEIGHT = 80.0f;
constexpr float MIN_CODE_SIZE = 160.0f;
constexpr float PICKER_WIDTH = 680.0f;
constexpr int PICKER_ROWS = 14;
constexpr int MAX_PICKER_ITEMS = 200;
constexpr int MAX_MATCHES = 100000;
constexpr float TREE_ROW_SPACE = 6.0f; // above and below a file name together
constexpr float TREE_INDENT = 14.0f;
constexpr float BADGE_WIDTH = 27.0f;
constexpr float BADGE_HEIGHT = 15.0f;
constexpr float BADGE_FONT_SIZE = 12.0f;
constexpr ImU32 BADGE_FILL_ALPHA = 42;

static float scaled(float size);
static Request& push_request(AppState& state, RequestKind kind);
static void handle_shortcuts(AppState& state);
static void draw_menu_bar(AppState& state);
static void draw_body(AppState& state, ImVec2 size);
static void draw_splitter(const char* id, ImVec2 size, bool is_vertical, float& value,
                          float direction);
static void draw_tree(AppState& state);
static void draw_arrow(ImDrawList* draw, ImVec2 center, bool is_open);
static void draw_folder(ImDrawList* draw, ImVec2 left, bool is_open);
static void draw_badge(ImDrawList* draw, ImVec2 left, const std::string& badge);
static void draw_panes(AppState& state, ImVec2 size);
static void draw_pane(AppState& state, int index);
static void draw_welcome(AppState& state);
static void draw_find_bar(AppState& state, CodeView& view, Document& document);
static void update_matches(FindBar& find, Document& document);
static void go_to_match(FindBar& find, CodeView& view, Document& document, int direction,
                        bool is_focus_kept);
static void replace_match(FindBar& find, CodeView& view, Document& document);
static void replace_all(AppState& state, CodeView& view, Document& document);
static void draw_panel(AppState& state);
static void draw_output(AppState& state);
static void draw_search(AppState& state);
static void draw_status_bar(AppState& state);
static void draw_picker(AppState& state);
static void update_picker(AppState& state);
static void accept_pick(AppState& state, int item);
static void draw_closing_question(AppState& state);
static void draw_changed_question(AppState& state);
static void draw_about(AppState& state);
static bool draw_toggle(const char* label, bool& value, const char* tooltip);
static void open_find(AppState& state);
static void open_search(AppState& state);
static void open_files(AppState& state);
static void copy_word(AppState& state, std::array<char, TEXT_FIELD_SIZE>& field);

void gui_draw(AppState& state)
{
    bool is_modal = state.closing.is_open || state.is_about_open;
    if (!is_modal)
    {
        handle_shortcuts(state);
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("##main", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar(2);
    draw_menu_bar(state);
    float status_height = ImGui::GetFrameHeight();
    ImVec2 region = ImGui::GetContentRegionAvail();
    draw_body(state, ImVec2(region.x, region.y - status_height));
    draw_status_bar(state);
    ImGui::PopStyleVar();

    draw_picker(state);
    draw_closing_question(state);
    draw_changed_question(state);
    draw_about(state);
    ImGui::End();
}

static float scaled(float size)
{
    return size * ImGui::GetStyle().FontScaleDpi;
}

static Request& push_request(AppState& state, RequestKind kind)
{
    Request request;
    request.kind = kind;
    state.requests.push_back(request);
    return state.requests.back();
}

static void handle_shortcuts(AppState& state)
{
    ImGuiIO& io = ImGui::GetIO();
    bool is_ctrl = io.KeyCtrl && !io.KeyAlt;

    // The second key of Ctrl+M, O and Ctrl+M, A, with Ctrl still down or not
    if (state.is_fold_chord)
    {
        bool is_fold = ImGui::IsKeyPressed(ImGuiKey_O, false);
        bool is_unfold = ImGui::IsKeyPressed(ImGuiKey_A, false);
        Document* document = app_active_document(state);
        if (document != nullptr && (is_fold || is_unfold))
        {
            document_fold_all(*document, is_fold);
            if (is_fold)
            {
                // The cursor can't stay on a hidden line: put it at the start of its fold
                CodeView& view = *app_active_view(state);
                int line = text_buffer_line_of(document->buffer, view.cursor);
                for (const Fold& fold : document->folds)
                {
                    if (line > fold.first_line && line <= fold.last_line)
                    {
                        line = fold.first_line;
                        view.cursor = text_buffer_line_start(document->buffer, line);
                        view.anchor = view.cursor;
                        break;
                    }
                }
                view.is_reveal_wanted = true;
            }
        }
        if (io.InputQueueCharacters.Size > 0 || is_fold || is_unfold ||
            ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            io.InputQueueCharacters.resize(0);
            state.status.clear();
            state.is_fold_chord = false;
        }
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_F12, false))
    {
        push_request(state, RequestKind::BUILD);
    }
    if (io.KeyAlt && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false))
    {
        push_request(state, RequestKind::GO_BACK);
    }
    if (!is_ctrl)
    {
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_M, false))
    {
        state.is_fold_chord = true;
        app_set_status(state, "Ctrl+M: press O to fold all, A to unfold all");
    }
    else if (ImGui::IsKeyPressed(ImGuiKey_O, false))
    {
        push_request(state, RequestKind::OPEN_DIALOG);
    }
    else if (ImGui::IsKeyPressed(ImGuiKey_S, false))
    {
        push_request(state, RequestKind::SAVE);
    }
    else if (ImGui::IsKeyPressed(ImGuiKey_P, false))
    {
        open_files(state);
    }
    else if (ImGui::IsKeyPressed(ImGuiKey_F, false))
    {
        io.KeyShift ? open_search(state) : open_find(state);
    }
}

static void open_files(AppState& state)
{
    state.picker = Picker{};
    state.picker.is_open = true;
    state.picker.is_new = true;
    state.picker.kind = PickerKind::FILES;
}

static void open_find(AppState& state)
{
    if (app_active_document(state) == nullptr)
    {
        return;
    }
    copy_word(state, state.find.needle);
    state.find.is_open = true;
    state.find.is_focus_wanted = true;
}

static void open_search(AppState& state)
{
    copy_word(state, state.search.needle);
    state.is_panel_shown = true;
    state.panel_tab = PanelTab::SEARCH;
    state.is_panel_select_wanted = true;
    state.search.is_focus_wanted = true;
    push_request(state, RequestKind::SEARCH_PROJECT);
}

// Start a search with what is selected, if that is part of one line.
static void copy_word(AppState& state, std::array<char, TEXT_FIELD_SIZE>& field)
{
    const CodeView* view = app_active_view(state);
    const Document* document = app_active_document(state);
    if (document == nullptr)
    {
        return;
    }
    std::string selection = code_view_selection(*view, *document);
    if (!selection.empty() && selection.find('\n') == std::string::npos &&
        selection.size() < field.size())
    {
        memcpy(field.data(), selection.c_str(), selection.size() + 1);
    }
}

// -------------------------------------------------------------------------
// Menus
// -------------------------------------------------------------------------

static void draw_menu_bar(AppState& state)
{
    Document* document = app_active_document(state);
    CodeView* view = app_active_view(state);
    bool has_file = document != nullptr;
    bool has_project = !state.project.path.empty();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(scaled(8.0f), scaled(6.0f)));
    if (!ImGui::BeginMenuBar())
    {
        ImGui::PopStyleVar();
        return;
    }

    if (ImGui::BeginMenu("File"))
    {
        if (ImGui::MenuItem("Open...", "Ctrl+O"))
        {
            push_request(state, RequestKind::OPEN_DIALOG);
        }
        if (ImGui::MenuItem("Go to file...", "Ctrl+P", false, has_project))
        {
            open_files(state);
        }
        if (ImGui::MenuItem("New file..."))
        {
            push_request(state, RequestKind::NEW_FILE);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Save", "Ctrl+S", false, has_file))
        {
            push_request(state, RequestKind::SAVE);
        }
        if (ImGui::MenuItem("Save all", nullptr, false, app_next_modified(state, 0) >= 0))
        {
            push_request(state, RequestKind::SAVE_ALL);
        }
        if (ImGui::MenuItem("Close file", nullptr, false, has_file))
        {
            Request& request = push_request(state, RequestKind::CLOSE_VIEW);
            request.pane = state.active_pane;
            request.view = state.panes[(size_t)state.active_pane].active;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("New project..."))
        {
            push_request(state, RequestKind::NEW_PROJECT);
        }
        if (ImGui::MenuItem("Edit project file", nullptr, false, has_project))
        {
            Request& request = push_request(state, RequestKind::OPEN);
            request.path = state.project.path;
            request.line = 0;
        }
        if (ImGui::BeginMenu("Recent projects", !state.settings.projects.empty()))
        {
            for (const RecentProject& recent : state.settings.projects)
            {
                if (ImGui::MenuItem(recent.path.c_str()))
                {
                    push_request(state, RequestKind::OPEN).path = recent.path;
                }
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Exit"))
        {
            push_request(state, RequestKind::QUIT);
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Edit"))
    {
        if (ImGui::MenuItem("Undo", "Ctrl+Z", false, has_file))
        {
            code_view_undo(*view, *document);
        }
        if (ImGui::MenuItem("Redo", "Ctrl+Y", false, has_file))
        {
            code_view_redo(*view, *document);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Cut", "Ctrl+X", false, has_file))
        {
            code_view_cut(*view, *document);
        }
        if (ImGui::MenuItem("Copy", "Ctrl+C", false, has_file))
        {
            code_view_copy(*view, *document);
        }
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, has_file))
        {
            code_view_paste(*view, *document);
        }
        if (ImGui::MenuItem("Select all", "Ctrl+A", false, has_file))
        {
            code_view_select_all(*view, *document);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Find in file", "Ctrl+F", false, has_file))
        {
            open_find(state);
        }
        if (ImGui::MenuItem("Find in project", "Ctrl+Shift+F", false, has_project))
        {
            open_search(state);
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Build"))
    {
        bool is_running = state.build.is_running;
        if (ImGui::MenuItem("Run current", "F12", false, has_project && !is_running))
        {
            push_request(state, RequestKind::BUILD);
        }
        if (ImGui::MenuItem("Stop", nullptr, false, is_running))
        {
            push_request(state, RequestKind::STOP_BUILD);
        }
        ImGui::Separator();
        for (int i = 0; i < (int)state.project.commands.size(); i++)
        {
            const BuildCommand& command = state.project.commands[(size_t)i];
            ImGui::PushID(i);
            if (ImGui::MenuItem(command.name.c_str(), command.run.c_str(),
                                i == state.current_command))
            {
                state.current_command = i;
            }
            ImGui::PopID();
        }
        if (state.project.commands.empty())
        {
            ImGui::TextDisabled("No commands. Add [[command]] to the project file.");
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("View"))
    {
        ImGui::MenuItem("Project files", nullptr, &state.settings.is_tree_shown);
        ImGui::MenuItem("Output and search", nullptr, &state.is_panel_shown);
        ImGui::Separator();
        if (ImGui::MenuItem("Split", nullptr, false, has_file))
        {
            push_request(state, RequestKind::SPLIT);
        }
        if (ImGui::MenuItem("Fold all", "Ctrl+M, O", false, has_file))
        {
            document_fold_all(*document, true);
        }
        if (ImGui::MenuItem("Unfold all", "Ctrl+M, A", false, has_file))
        {
            document_fold_all(*document, false);
        }
        if (ImGui::MenuItem("Go back", "Alt+Left", false, !state.history.empty()))
        {
            push_request(state, RequestKind::GO_BACK);
        }
        ImGui::Separator();
        if (ImGui::BeginMenu("Theme"))
        {
            for (int i = 0; i < THEME_COUNT; i++)
            {
                if (ImGui::MenuItem(theme_name((Theme)i), nullptr,
                                    state.settings.theme == (Theme)i))
                {
                    state.settings.theme = (Theme)i;
                    state.is_theme_changed = true;
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Code size"))
        {
            constexpr int SIZES[] = { 12, 13, 14, 15, 16, 17, 18, 20, 22, 24 };
            for (int size : SIZES)
            {
                char label[16];
                snprintf(label, sizeof(label), "%d", size);
                if (ImGui::MenuItem(label, nullptr, (int)state.settings.font_size == size))
                {
                    state.settings.font_size = (float)size;
                }
            }
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Help"))
    {
        if (ImGui::MenuItem("About Hocho"))
        {
            state.is_about_open = true;
        }
        ImGui::EndMenu();
    }
    ImGui::EndMenuBar();
    ImGui::PopStyleVar();
}

// -------------------------------------------------------------------------
// Layout
// -------------------------------------------------------------------------

static void draw_body(AppState& state, ImVec2 size)
{
    Settings& settings = state.settings;
    float splitter = scaled(SPLITTER_WIDTH);
    bool is_tree_shown = settings.is_tree_shown && !state.project.path.empty();
    float tree_width = 0.0f;
    ImGui::BeginChild("##body", size, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (is_tree_shown)
    {
        float max_width = std::max(size.x - scaled(MIN_CODE_SIZE), scaled(MIN_TREE_WIDTH));
        tree_width = std::clamp(scaled(settings.tree_width), scaled(MIN_TREE_WIDTH), max_width);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, scaled(4.0f)));
        ImGui::BeginChild("##tree", ImVec2(tree_width, size.y),
                          ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::PopStyleVar();
        draw_tree(state);
        ImGui::EndChild();
        ImGui::SameLine();
        draw_splitter("##tree splitter", ImVec2(splitter, size.y), true, settings.tree_width,
                      1.0f);
        ImGui::SameLine();
        tree_width += splitter;
    }

    ImGui::BeginChild("##right", ImVec2(size.x - tree_width, size.y), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    float panel_height = 0.0f;
    if (state.is_panel_shown)
    {
        float max_height = std::max(size.y - scaled(MIN_CODE_SIZE), scaled(MIN_PANEL_HEIGHT));
        panel_height =
            std::clamp(scaled(settings.panel_height), scaled(MIN_PANEL_HEIGHT), max_height);
    }
    float code_height = size.y - panel_height - (state.is_panel_shown ? splitter : 0.0f);
    draw_panes(state, ImVec2(size.x - tree_width, code_height));
    if (state.is_panel_shown)
    {
        draw_splitter("##panel splitter", ImVec2(size.x - tree_width, splitter), false,
                      settings.panel_height, -1.0f);
        ImGui::BeginChild("##panel", ImVec2(size.x - tree_width, panel_height));
        draw_panel(state);
        ImGui::EndChild();
    }
    ImGui::EndChild();
    ImGui::EndChild();
}

// A bar to drag. Changes value, a size at 100%, by how far it moves.
static void draw_splitter(const char* id, ImVec2 size, bool is_vertical, float& value,
                          float direction)
{
    ImGui::InvisibleButton(id, size);
    bool is_active = ImGui::IsItemActive();
    if (is_active || ImGui::IsItemHovered())
    {
        ImGui::SetMouseCursor(is_vertical ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
        ImGui::GetWindowDrawList()->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                  theme_colors().border);
    }
    if (is_active)
    {
        ImVec2 delta = ImGui::GetIO().MouseDelta;
        value += (is_vertical ? delta.x : delta.y) * direction / scaled(1.0f);
        value = std::max(value, is_vertical ? MIN_TREE_WIDTH : MIN_PANEL_HEIGHT);
    }
}

// Our own rows, not Dear ImGui's: only the visible ones are drawn, however many files there are.
static void draw_tree(AppState& state)
{
    const ThemeColors& colors = theme_colors();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float row_height = floorf(ImGui::GetTextLineHeight() + scaled(TREE_ROW_SPACE));
    float indent = scaled(TREE_INDENT);
    float padding = scaled(8.0f);
    const Document* active = app_active_document(state);
    int toggled = -1;

    ImVec2 title = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(width, row_height + scaled(4.0f)));
    draw->AddText(ImVec2(title.x + padding, title.y + scaled(TREE_ROW_SPACE) / 2.0f),
                  colors.text_dim, state.project.name.c_str());

    ImGui::BeginChild("##rows");
    draw = ImGui::GetWindowDrawList();
    width = ImGui::GetContentRegionAvail().x;
    if (state.files.empty() && jobs_pending() == 0)
    {
        ImGui::SetCursorPosX(padding);
        ImGui::PushTextWrapPos(width - padding);
        ImGui::TextDisabled("No files found. Check folders and extensions in the project file.");
        ImGui::PopTextWrapPos();
    }
    ImGuiListClipper clipper;
    clipper.Begin((int)state.tree_rows.size(), row_height);
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
        {
            const TreeRow& row = state.tree_rows[(size_t)i];
            const TreeNode& node = state.tree[(size_t)row.node];
            bool is_folder = node.path.empty();
            ImVec2 min = ImGui::GetCursorScreenPos();
            ImVec2 max(min.x + width, min.y + row_height);
            ImGui::PushID(i);
            bool is_clicked = ImGui::InvisibleButton("##row", ImVec2(width, row_height));
            bool is_hovered = ImGui::IsItemHovered();
            bool is_active = active != nullptr && active->path == node.path;
            ImVec2 box(min.x + scaled(4.0f), min.y + scaled(1.0f));
            ImVec2 box_end(max.x - scaled(4.0f), max.y - scaled(1.0f));
            if (is_active || is_hovered)
            {
                draw->AddRectFilled(box, box_end, colors.row_hover, scaled(4.0f));
            }
            if (is_active)
            {
                draw->AddRectFilled(box, ImVec2(box.x + scaled(3.0f), box_end.y), colors.accent,
                                    scaled(1.5f));
            }

            // A faint line down from each open folder this is in
            for (int level = 0; level < row.depth; level++)
            {
                float line_x = floorf(min.x + padding + ((float)level + 0.5f) * indent) + 0.5f;
                draw->AddLine(ImVec2(line_x, min.y), ImVec2(line_x, max.y), colors.border);
            }

            float x = min.x + padding + (float)row.depth * indent;
            float middle = (min.y + max.y) / 2.0f;
            draw->PushClipRect(min, box_end, true);
            if (is_folder)
            {
                draw_arrow(draw, ImVec2(x + indent / 2.0f, middle), node.is_open);
                draw_folder(draw, ImVec2(x + indent + scaled(2.0f), middle), node.is_open);
            }
            else
            {
                draw_badge(draw, ImVec2(x, middle), node.badge);
            }
            float text_x = x + (is_folder ? indent + scaled(25.0f) : scaled(BADGE_WIDTH + 7.0f));
            draw->AddText(
                ImVec2(floorf(text_x), floorf(middle - ImGui::GetTextLineHeight() / 2.0f)),
                colors.text, node.name.c_str());
            draw->PopClipRect();
            if (is_hovered && !is_folder)
            {
                ImGui::SetItemTooltip("%s", app_short_path(state, node.path).c_str());
            }
            ImGui::PopID();
            if (is_clicked && is_folder)
            {
                toggled = row.node;
            }
            else if (is_clicked)
            {
                push_request(state, RequestKind::OPEN).path = node.path;
            }
        }
    }
    ImGui::EndChild();
    if (toggled >= 0)
    {
        app_toggle_folder(state, toggled);
    }
}

static void draw_arrow(ImDrawList* draw, ImVec2 center, bool is_open)
{
    float size = scaled(3.5f);
    ImU32 color = theme_colors().text_dim;
    ImVec2 points[3] = { ImVec2(center.x - size / 2.0f, center.y - size),
                         ImVec2(center.x + size / 2.0f, center.y),
                         ImVec2(center.x - size / 2.0f, center.y + size) };
    if (is_open)
    {
        points[0] = ImVec2(center.x - size, center.y - size / 2.0f);
        points[1] = ImVec2(center.x, center.y + size / 2.0f);
        points[2] = ImVec2(center.x + size, center.y - size / 2.0f);
    }
    draw->AddPolyline(points, 3, color, 0, scaled(1.5f));
}

// A folder with its tab; an open one shows its front tipped forward.
static void draw_folder(ImDrawList* draw, ImVec2 left, bool is_open)
{
    const ThemeColors& colors = theme_colors();
    float unit = scaled(1.0f);
    ImVec2 top(floorf(left.x), floorf(left.y - 6.0f * unit));
    ImU32 back = is_open ? colors.folder_dark : colors.folder;
    draw->AddRectFilled(top, ImVec2(top.x + 7.0f * unit, top.y + 4.0f * unit), back, 1.5f * unit);
    draw->AddRectFilled(ImVec2(top.x, top.y + 2.0f * unit),
                        ImVec2(top.x + 15.0f * unit, top.y + 12.0f * unit), back, 1.5f * unit);
    if (is_open)
    {
        draw->AddQuadFilled(ImVec2(top.x + 3.0f * unit, top.y + 5.0f * unit),
                            ImVec2(top.x + 18.0f * unit, top.y + 5.0f * unit),
                            ImVec2(top.x + 15.0f * unit, top.y + 12.0f * unit),
                            ImVec2(top.x, top.y + 12.0f * unit), colors.folder);
    }
}

// The kind of file, as a small label: C and C++ in one colour each, headers in others. Other
// files get a sheet of paper.
static void draw_badge(ImDrawList* draw, ImVec2 left, const std::string& badge)
{
    const ThemeColors& colors = theme_colors();
    ImVec2 min(floorf(left.x), floorf(left.y - scaled(BADGE_HEIGHT) / 2.0f));
    ImVec2 max(min.x + floorf(scaled(BADGE_WIDTH)), min.y + floorf(scaled(BADGE_HEIGHT)));
    if (badge.empty())
    {
        float middle = (min.x + max.x) / 2.0f;
        draw->AddRect(ImVec2(middle - scaled(5.0f), min.y), ImVec2(middle + scaled(5.0f), max.y),
                      colors.text_dim, scaled(1.5f), 0, scaled(1.0f));
        return;
    }
    ImU32 color = badge == "C"     ? colors.type
                  : badge == "C++" ? colors.keyword
                  : badge == "H"   ? colors.number
                                   : colors.macro;
    ImU32 fill = (color & 0x00FFFFFF) | (BADGE_FILL_ALPHA << IM_COL32_A_SHIFT);
    draw->AddRectFilled(min, max, fill, scaled(3.0f));
    ImFont* font = ImGui::GetFont();
    float size = scaled(BADGE_FONT_SIZE);
    ImVec2 text = font->CalcTextSizeA(size, FLT_MAX, 0.0f, badge.c_str());
    draw->AddText(
        font, size,
        ImVec2(floorf((min.x + max.x - text.x) / 2.0f), floorf((min.y + max.y - text.y) / 2.0f)),
        color, badge.c_str());
}

static void draw_panes(AppState& state, ImVec2 size)
{
    int count = (int)state.panes.size();
    float gap = scaled(2.0f);
    float width = floorf((size.x - gap * (float)(count - 1)) / (float)count);
    for (int i = 0; i < count; i++)
    {
        if (i > 0)
        {
            ImGui::SameLine(0.0f, gap);
        }
        ImGui::PushID(i);
        ImGui::BeginChild("##pane", ImVec2(width, size.y), ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        draw_pane(state, i);
        ImGui::EndChild();
        ImGui::PopID();
    }
}

static void draw_pane(AppState& state, int index)
{
    Pane& pane = state.panes[(size_t)index];
    if (pane.views.empty())
    {
        draw_welcome(state);
        return;
    }

    ImGuiTabBarFlags bar_flags = ImGuiTabBarFlags_Reorderable |
                                 ImGuiTabBarFlags_FittingPolicyScroll |
                                 ImGuiTabBarFlags_NoTabListScrollingButtons;
    if (ImGui::BeginTabBar("##tabs", bar_flags))
    {
        bool is_select_wanted = pane.is_select_wanted;
        pane.is_select_wanted = false;
        int wanted = pane.active;
        for (int i = 0; i < (int)pane.views.size(); i++)
        {
            const Document* document = app_document(state, pane.views[(size_t)i].document_id);
            std::string label = document->name + "###" + std::to_string(document->id);
            ImGuiTabItemFlags flags = ImGuiTabItemFlags_None;
            flags |=
                text_buffer_is_modified(document->buffer) ? ImGuiTabItemFlags_UnsavedDocument : 0;
            flags |= is_select_wanted && i == wanted ? ImGuiTabItemFlags_SetSelected : 0;
            bool is_kept = true;
            if (ImGui::BeginTabItem(label.c_str(), &is_kept, flags))
            {
                if (!is_select_wanted && pane.active != i)
                {
                    pane.active = i;
                    pane.views[(size_t)i].is_focus_wanted = true;
                }
                ImGui::EndTabItem();
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            {
                ImGui::SetTooltip("%s", app_short_path(state, document->path).c_str());
            }
            if (!is_kept)
            {
                Request& request = push_request(state, RequestKind::CLOSE_VIEW);
                request.pane = index;
                request.view = i;
            }
        }
        ImGui::EndTabBar();
    }

    pane.active = std::clamp(pane.active, 0, (int)pane.views.size() - 1);
    CodeView& view = pane.views[(size_t)pane.active];
    Document& document = *app_document(state, view.document_id);
    code_view_follow(view, document);
    bool is_finding = state.find.is_open && index == state.active_pane;
    if (is_finding)
    {
        draw_find_bar(state, view, document);
    }

    CodeViewInput input;
    input.index = &state.index;
    input.font = state.code_font;
    input.font_size = state.settings.font_size;
    input.is_keyboard_blocked = state.is_fold_chord || state.picker.is_open;
    if (is_finding && !state.find.matches.empty())
    {
        input.matches = &state.find.matches;
        input.match_len = (int)strlen(state.find.needle.data());
    }
    ImGui::PushID(document.id);
    CodeViewResult result = code_view_draw(view, document, input);
    ImGui::PopID();
    if (result.is_focused)
    {
        state.active_pane = index;
    }
    if (result.is_definition_wanted)
    {
        Request& request = push_request(state, RequestKind::GO_TO_DEFINITION);
        request.offset = result.definition_offset;
        request.view = document.id;
    }
    if (result.is_include_wanted)
    {
        push_request(state, RequestKind::OPEN_INCLUDE).path = result.include;
    }
}

static void draw_welcome(AppState& state)
{
    const char* lines[] = { "Ctrl+O   open a file or project", "Ctrl+P   go to a file by name",
                            "Ctrl+Shift+F   find in the project", "F12   build" };
    ImVec2 region = ImGui::GetContentRegionAvail();
    ImVec2 start = ImGui::GetCursorPos();
    float line_height = ImGui::GetTextLineHeight() * 1.6f;
    float y = start.y + region.y / 2.0f - line_height * 3.0f;
    bool has_project = !state.project.path.empty();
    const char* title = has_project ? state.project.name.c_str() : "Hocho";
    ImGui::PushFont(nullptr, UI_FONT_SIZE * 1.6f);
    ImGui::SetCursorPos(ImVec2(start.x + (region.x - ImGui::CalcTextSize(title).x) / 2.0f, y));
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    y += line_height * 2.0f;
    for (const char* line : lines)
    {
        ImGui::SetCursorPos(ImVec2(start.x + (region.x - ImGui::CalcTextSize(line).x) / 2.0f, y));
        ImGui::TextDisabled("%s", line);
        y += line_height;
    }
    if (!has_project)
    {
        const char* label = "New project...";
        float width = ImGui::CalcTextSize(label).x + scaled(24.0f);
        ImGui::SetCursorPos(ImVec2(start.x + (region.x - width) / 2.0f, y + line_height / 2.0f));
        if (ImGui::Button(label, ImVec2(width, 0.0f)))
        {
            push_request(state, RequestKind::NEW_PROJECT);
        }
    }
}

// -------------------------------------------------------------------------
// Find in this file
// -------------------------------------------------------------------------

static void draw_find_bar(AppState& state, CodeView& view, Document& document)
{
    FindBar& find = state.find;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(scaled(8.0f), scaled(6.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(scaled(6.0f), scaled(6.0f)));
    ImGui::BeginChild("##find", ImVec2(0.0f, 0.0f),
                      ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);
    // In a narrow split the fields give way, not the buttons
    float field = std::clamp(ImGui::GetContentRegionAvail().x - scaled(250.0f), scaled(70.0f),
                             scaled(280.0f));

    if (find.is_focus_wanted)
    {
        ImGui::SetKeyboardFocusHere();
        find.is_focus_wanted = false;
    }
    ImGui::SetNextItemWidth(field);
    bool is_typed =
        ImGui::InputTextWithHint("##needle", "Find", find.needle.data(), find.needle.size(),
                                 ImGuiInputTextFlags_AutoSelectAll);
    bool is_focused = ImGui::IsItemFocused();
    bool is_entered = ImGui::IsItemDeactivated() && (ImGui::IsKeyPressed(ImGuiKey_Enter) ||
                                                     ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
    ImGui::SameLine();
    is_typed |= draw_toggle("Aa", find.options.is_case_sensitive, "Match upper and lower case");
    ImGui::SameLine();
    is_typed |= draw_toggle("W", find.options.is_whole_word, "Whole words only");
    update_matches(find, document);
    if (is_typed)
    {
        // Show the first one from where the selection starts, and let typing go on
        int start = std::min(view.cursor, view.anchor);
        view.cursor = start;
        view.anchor = start;
        go_to_match(find, view, document, 1, true);
    }
    if (is_entered)
    {
        go_to_match(find, view, document, ImGui::GetIO().KeyShift ? -1 : 1, true);
        find.is_focus_wanted = true;
    }
    ImGui::SameLine();
    if (ImGui::ArrowButton("##previous", ImGuiDir_Up))
    {
        go_to_match(find, view, document, -1, false);
    }
    ImGui::SameLine();
    if (ImGui::ArrowButton("##next", ImGuiDir_Down))
    {
        go_to_match(find, view, document, 1, false);
    }
    ImGui::SameLine();
    auto current = std::lower_bound(find.matches.begin(), find.matches.end(),
                                    std::min(view.cursor, view.anchor));
    bool is_at_match = current != find.matches.end() &&
                       *current == std::min(view.cursor, view.anchor) &&
                       view.cursor != view.anchor;
    if (is_at_match)
    {
        ImGui::TextDisabled("%d of %d", (int)(current - find.matches.begin()) + 1,
                            (int)find.matches.size());
    }
    else if (find.needle[0] != '\0')
    {
        ImGui::TextDisabled("%d found", (int)find.matches.size());
    }

    ImGui::SetNextItemWidth(field);
    ImGui::InputTextWithHint("##replacement", "Replace with", find.replacement.data(),
                             find.replacement.size());
    is_focused = is_focused || ImGui::IsItemFocused();
    ImGui::SameLine();
    ImGui::BeginDisabled(find.matches.empty());
    if (ImGui::Button("Replace"))
    {
        replace_match(find, view, document);
    }
    ImGui::SameLine();
    if (ImGui::Button("Replace all"))
    {
        replace_all(state, view, document);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    bool is_closed = ImGui::Button("Close");
    bool is_in_bar = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) || is_focused;
    ImGui::EndChild();
    ImGui::PopStyleVar(2);

    if (is_closed || (is_in_bar && ImGui::IsKeyPressed(ImGuiKey_Escape, false)))
    {
        find.is_open = false;
        view.is_focus_wanted = true;
    }
}

static void update_matches(FindBar& find, Document& document)
{
    bool is_same = find.document_id == document.id && find.version == document.buffer.version &&
                   find.searched == find.needle.data() &&
                   find.searched_options.is_case_sensitive == find.options.is_case_sensitive &&
                   find.searched_options.is_whole_word == find.options.is_whole_word;
    if (is_same)
    {
        return;
    }
    find.document_id = document.id;
    find.version = document.buffer.version;
    find.searched = find.needle.data();
    find.searched_options = find.options;
    search_find(text_buffer_view(document.buffer), find.searched, find.options, MAX_MATCHES,
                find.matches);
}

// Select the next match after the cursor, or the one before it, going round at the ends.
static void go_to_match(FindBar& find, CodeView& view, Document& document, int direction,
                        bool is_focus_kept)
{
    update_matches(find, document);
    if (find.matches.empty())
    {
        return;
    }
    const std::vector<int>& matches = find.matches;
    size_t index = 0;
    if (direction > 0)
    {
        int from = std::max(view.cursor, view.anchor);
        index = (size_t)(std::lower_bound(matches.begin(), matches.end(), from) - matches.begin());
        index = index == matches.size() ? 0 : index;
    }
    else
    {
        int from = std::min(view.cursor, view.anchor);
        index = (size_t)(std::lower_bound(matches.begin(), matches.end(), from) - matches.begin());
        index = index == 0 ? matches.size() - 1 : index - 1;
    }
    code_view_select(view, document, matches[index], matches[index] + (int)find.searched.size());
    view.is_focus_wanted = !is_focus_kept;
}

// Replace the selected match and go to the next; without one selected, only go there.
static void replace_match(FindBar& find, CodeView& view, Document& document)
{
    int start = std::min(view.cursor, view.anchor);
    int end = std::max(view.cursor, view.anchor);
    bool is_match = end - start == (int)find.searched.size() &&
                    std::binary_search(find.matches.begin(), find.matches.end(), start);
    if (is_match)
    {
        code_view_replace(view, document, start, end, find.replacement.data());
    }
    go_to_match(find, view, document, 1, true);
}

static void replace_all(AppState& state, CodeView& view, Document& document)
{
    FindBar& find = state.find;
    if (find.matches.empty())
    {
        return;
    }

    // One edit from the first match to the last: quick, and undone at once
    int len = (int)find.searched.size();
    int start = find.matches.front();
    int end = find.matches.back() + len;
    std::string old = text_buffer_range(document.buffer, start, end);
    std::string text;
    int copied = 0;
    for (int match : find.matches)
    {
        text.append(old, (size_t)copied, (size_t)(match - start - copied));
        text += find.replacement.data();
        copied = match - start + len;
    }
    int count = (int)find.matches.size();
    code_view_replace(view, document, start, end, text);
    app_set_status(state, "Replaced " + std::to_string(count));
}

// -------------------------------------------------------------------------
// Output and search results
// -------------------------------------------------------------------------

static void draw_panel(AppState& state)
{
    bool is_select_wanted = state.is_panel_select_wanted;
    state.is_panel_select_wanted = false;
    if (!ImGui::BeginTabBar("##panel tabs"))
    {
        return;
    }
    ImGuiTabItemFlags output_flags = is_select_wanted && state.panel_tab == PanelTab::OUTPUT
                                         ? ImGuiTabItemFlags_SetSelected
                                         : 0;
    ImGuiTabItemFlags search_flags = is_select_wanted && state.panel_tab == PanelTab::SEARCH
                                         ? ImGuiTabItemFlags_SetSelected
                                         : 0;
    if (ImGui::BeginTabItem("Output", nullptr, output_flags))
    {
        draw_output(state);
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Search", nullptr, search_flags))
    {
        draw_search(state);
        ImGui::EndTabItem();
    }
    if (ImGui::TabItemButton("Hide", ImGuiTabItemFlags_Trailing))
    {
        state.is_panel_shown = false;
    }
    ImGui::EndTabBar();
}

static void draw_output(AppState& state)
{
    const ThemeColors& colors = theme_colors();
    BuildState& build = state.build;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(scaled(10.0f), scaled(6.0f)));
    ImGui::BeginChild("##output", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PopStyleVar();
    bool is_at_bottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f;
    ImGui::PushFont(state.code_font, state.settings.font_size - 1.0f);
    ImGuiListClipper clipper;
    clipper.Begin((int)build.lines.size());
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
        {
            const OutputLine& line = build.lines[(size_t)i];
            ImU32 color = line.kind == OutputKind::FAILURE   ? colors.error
                          : line.kind == OutputKind::WARNING ? colors.warning
                                                             : colors.text;
            ImGui::PushID(i);
            ImGui::PushStyleColor(ImGuiCol_Text, color);
            bool has_place = !line.path.empty();
            ImGuiSelectableFlags flags = has_place ? 0 : ImGuiSelectableFlags_Disabled;
            if (!has_place)
            {
                ImGui::PushStyleColor(ImGuiCol_TextDisabled, color);
            }
            // The text goes after ## so that a ## in it isn't cut
            if (ImGui::Selectable("##line", false, flags) && has_place)
            {
                Request& request = push_request(state, RequestKind::OPEN);
                request.path = line.path;
                request.line = line.line;
                request.column = line.column;
            }
            ImGui::GetWindowDrawList()->AddText(ImGui::GetItemRectMin(), color, line.text.c_str());
            if (!has_place)
            {
                ImGui::PopStyleColor();
            }
            ImGui::PopStyleColor();
            ImGui::PopID();
        }
    }
    ImGui::PopFont();
    if (ImGui::BeginPopupContextWindow("##output menu"))
    {
        if (ImGui::MenuItem("Copy all"))
        {
            std::string text;
            for (const OutputLine& line : build.lines)
            {
                text += line.text + "\n";
            }
            ImGui::SetClipboardText(text.c_str());
        }
        ImGui::EndPopup();
    }
    if (is_at_bottom && build.is_running)
    {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
}

static void draw_search(AppState& state)
{
    const ThemeColors& colors = theme_colors();
    ProjectSearch& search = state.search;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(scaled(10.0f), scaled(8.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(scaled(6.0f), scaled(4.0f)));
    ImGui::BeginChild("##search", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding);
    if (search.is_focus_wanted)
    {
        ImGui::SetKeyboardFocusHere();
        search.is_focus_wanted = false;
    }
    ImGui::SetNextItemWidth(scaled(320.0f));
    bool is_changed =
        ImGui::InputTextWithHint("##needle", "Find in project", search.needle.data(),
                                 search.needle.size(), ImGuiInputTextFlags_AutoSelectAll);
    bool is_left = ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    ImGui::SameLine();
    is_changed |=
        draw_toggle("Aa", search.options.is_case_sensitive, "Match upper and lower case");
    ImGui::SameLine();
    is_changed |= draw_toggle("W", search.options.is_whole_word, "Whole words only");
    if (is_changed)
    {
        push_request(state, RequestKind::SEARCH_PROJECT);
    }
    ImGui::SameLine();
    if (search.needle[0] != '\0')
    {
        ImGui::TextDisabled("%d in %d files%s", search.hit_count, (int)search.files.size(),
                            search.pending > 0 ? "..." : "");
    }
    if (is_left && app_active_view(state) != nullptr)
    {
        app_active_view(state)->is_focus_wanted = true;
    }

    ImGui::BeginChild("##results");
    ImGui::PushFont(state.code_font, state.settings.font_size - 1.0f);
    float letter = ImGui::CalcTextSize("0").x;
    ImGuiListClipper clipper;
    clipper.Begin((int)search.rows.size());
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
        {
            const SearchRow& row = search.rows[(size_t)i];
            const SearchFile& file = search.files[(size_t)row.file];
            ImGui::PushID(i);
            bool is_clicked = ImGui::Selectable("##row");
            ImVec2 position = ImGui::GetItemRectMin();
            position.x += scaled(6.0f);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            Request request;
            request.kind = RequestKind::OPEN;
            request.path = file.path;
            if (row.hit < 0)
            {
                std::string title = app_short_path(state, file.path) + "  (" +
                                    std::to_string(file.hits.size()) + ")";
                draw->AddText(position, colors.type, title.c_str());
            }
            else
            {
                const SearchHit& hit = file.hits[(size_t)row.hit];
                request.line = hit.line;
                request.column = hit.column;
                request.len = hit.len;
                char number[16];
                int digits = snprintf(number, sizeof(number), "%d", hit.line + 1);
                draw->AddText(ImVec2(position.x + (float)(6 - digits) * letter, position.y),
                              colors.line_number, number);
                float x = position.x + 8.0f * letter;
                const char* text = hit.text.c_str();
                size_t from = std::min((size_t)hit.text_column, hit.text.size());
                size_t to = std::min(from + (size_t)hit.len, hit.text.size());
                float before = ImGui::CalcTextSize(text, text + from).x;
                float width = ImGui::CalcTextSize(text + from, text + to).x;
                draw->AddRectFilled(ImVec2(x + before, position.y),
                                    ImVec2(x + before + width, ImGui::GetItemRectMax().y),
                                    colors.match);
                draw->AddText(ImVec2(x, position.y), colors.text, text);
            }
            if (is_clicked)
            {
                state.requests.push_back(request);
            }
            ImGui::PopID();
        }
    }
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
}

static void draw_status_bar(AppState& state)
{
    const ThemeColors& colors = theme_colors();
    ImVec2 min = ImGui::GetCursorScreenPos();
    ImVec2 size = ImGui::GetContentRegionAvail();
    ImVec2 max(min.x + size.x, min.y + size.y);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, max, colors.title_bar);
    float y = min.y + (size.y - ImGui::GetTextLineHeight()) / 2.0f;
    float x = min.x + scaled(12.0f);

    const BuildState& build = state.build;
    std::string text = state.status;
    ImU32 color = state.is_status_error ? colors.error : colors.text_dim;
    if (text.empty() && build.is_running)
    {
        text = build.command + ": running...";
        color = colors.warning;
    }
    else if (text.empty() && build.has_run)
    {
        char duration[32];
        snprintf(duration, sizeof(duration), " in %.1f s", build.duration / 1000.0);
        bool is_ok = build.exit_code == 0;
        text = build.command +
               (build.is_stopped ? " stopped"
                : is_ok          ? " succeeded"
                                 : " failed") +
               duration;
        if (build.error_count > 0)
        {
            text += ", " + std::to_string(build.error_count) +
                    (build.error_count == 1 ? " error" : " errors");
        }
        if (build.warning_count > 0)
        {
            text += ", " + std::to_string(build.warning_count) +
                    (build.warning_count == 1 ? " warning" : " warnings");
        }
        color = is_ok ? colors.success : colors.error;
    }
    draw->AddText(ImVec2(x, y), color, text.c_str());

    std::string right;
    const Document* document = app_active_document(state);
    if (document != nullptr)
    {
        const CodeView* view = app_active_view(state);
        int line = text_buffer_line_of(document->buffer, view->cursor);
        right = "Ln " + std::to_string(line + 1) + ", Col " +
                std::to_string(code_view_column(*document, view->cursor) + 1) +
                (document->buffer.is_crlf ? "    CRLF" : "    LF");
    }
    if (!state.project.path.empty())
    {
        int pending = jobs_pending();
        right += right.empty() ? "" : "    ";
        right += pending > 0 ? "reading " + std::to_string(pending) + " files"
                             : std::to_string(state.index.symbol_count) + " symbols";
    }
    float width = ImGui::CalcTextSize(right.c_str()).x;
    draw->AddText(ImVec2(max.x - width - scaled(12.0f), y), colors.text_dim, right.c_str());
}

// -------------------------------------------------------------------------
// Popups
// -------------------------------------------------------------------------

static void draw_picker(AppState& state)
{
    Picker& picker = state.picker;
    if (!picker.is_open)
    {
        return;
    }
    const ThemeColors& colors = theme_colors();
    bool is_files = picker.kind == PickerKind::FILES;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    float width = std::min(scaled(PICKER_WIDTH), viewport->Size.x - scaled(40.0f));
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + (viewport->Size.x - width) / 2.0f,
                                   viewport->Pos.y + scaled(48.0f)));
    ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(scaled(10.0f), scaled(10.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ImGui::GetStyle().PopupRounding);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, colors.panel);
    if (picker.is_new)
    {
        ImGui::SetNextWindowFocus();
    }
    ImGui::Begin("##picker", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoNav);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);

    if (picker.is_new)
    {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##typed", is_files ? "File name" : "Several definitions",
                             picker.typed.data(), picker.typed.size());
    update_picker(state);

    int count = (int)picker.items.size();
    int previous = picker.selected;
    if (count > 0)
    {
        int step = (ImGui::IsKeyPressed(ImGuiKey_DownArrow) ? 1 : 0) -
                   (ImGui::IsKeyPressed(ImGuiKey_UpArrow) ? 1 : 0);
        picker.selected = (picker.selected + step + count) % count;
    }
    bool is_entered = ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                      ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    int accepted = is_entered && count > 0 && !picker.is_new ? picker.selected : -1;

    float row_height = ImGui::GetTextLineHeight() + scaled(8.0f);
    ImGui::BeginChild("##items",
                      ImVec2(0.0f, row_height * (float)std::min(std::max(count, 1), PICKER_ROWS)));
    if (count == 0)
    {
        ImGui::TextDisabled(state.files.empty() && is_files ? "No project files" : "Nothing fits");
    }
    for (int i = 0; i < count; i++)
    {
        ImGui::PushID(i);
        if (ImGui::Selectable("##item", i == picker.selected, 0,
                              ImVec2(0.0f, row_height - ImGui::GetStyle().ItemSpacing.y)))
        {
            accepted = i;
        }
        if (i == picker.selected && previous != i)
        {
            ImGui::SetScrollHereY(0.5f);
        }
        std::string path = is_files ? state.files[(size_t)picker.items[(size_t)i]].path
                                    : picker.places[(size_t)picker.items[(size_t)i]].path;
        std::string first = files_name(path);
        std::string second = files_directory(app_short_path(state, path));
        if (!is_files)
        {
            const Place& place = picker.places[(size_t)picker.items[(size_t)i]];
            second = app_short_path(state, path) + ":" + std::to_string(place.line + 1);
            first = place.signature;
        }
        ImVec2 position = ImGui::GetItemRectMin();
        position.x += scaled(6.0f);
        position.y += (ImGui::GetItemRectSize().y - ImGui::GetTextLineHeight()) / 2.0f;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddText(position, colors.text, first.c_str());
        float second_width = ImGui::CalcTextSize(second.c_str()).x;
        float right = ImGui::GetItemRectMax().x - scaled(6.0f) - second_width;
        float first_end = position.x + ImGui::CalcTextSize(first.c_str()).x + scaled(16.0f);
        draw->AddText(ImVec2(std::max(right, first_end), position.y), colors.text_dim,
                      second.c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();

    bool is_left =
        ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
        (!picker.is_new && !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows));
    ImGui::End();
    picker.is_new = false;
    if (accepted >= 0)
    {
        accept_pick(state, accepted);
    }
    else if (is_left)
    {
        picker.is_open = false;
        if (app_active_view(state) != nullptr)
        {
            app_active_view(state)->is_focus_wanted = true;
        }
    }
}

// Work out what fits when the typed text has changed.
static void update_picker(AppState& state)
{
    Picker& picker = state.picker;
    std::string typed = picker.typed.data();
    if (!picker.is_new && typed == picker.matched)
    {
        return;
    }
    picker.matched = typed;
    picker.items.clear();
    picker.selected = 0;

    std::vector<std::pair<int, int>> scored; // minus the score, then the item
    bool is_files = picker.kind == PickerKind::FILES;
    int count = is_files ? (int)state.files.size() : (int)picker.places.size();
    for (int i = 0; i < count; i++)
    {
        std::string place;
        if (!is_files)
        {
            place = picker.places[(size_t)i].signature + " " + picker.places[(size_t)i].path;
        }
        const std::string& text = is_files ? state.short_paths[(size_t)i] : place;
        int score = typed.empty() ? 0 : search_score_path(text, typed);
        if (score >= 0 || typed.empty())
        {
            scored.push_back({ -score, i });
        }
    }
    size_t shown = std::min(scored.size(), (size_t)MAX_PICKER_ITEMS);
    std::partial_sort(scored.begin(), scored.begin() + (long long)shown, scored.end());
    for (size_t i = 0; i < scored.size() && i < (size_t)MAX_PICKER_ITEMS; i++)
    {
        picker.items.push_back(scored[i].second);
    }
}

static void accept_pick(AppState& state, int item)
{
    Picker& picker = state.picker;
    Request& request = push_request(state, RequestKind::OPEN);
    int index = picker.items[(size_t)item];
    if (picker.kind == PickerKind::FILES)
    {
        request.path = state.files[(size_t)index].path;
    }
    else
    {
        const Place& place = picker.places[(size_t)index];
        request.path = place.path;
        request.line = place.line;
        request.column = place.column;
    }
    picker.is_open = false;
}

static void draw_closing_question(AppState& state)
{
    ClosingQuestion& closing = state.closing;
    constexpr const char* TITLE = "Unsaved changes";
    if (closing.is_open && !ImGui::IsPopupOpen(TITLE))
    {
        ImGui::OpenPopup(TITLE);
    }
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(scaled(8.0f), scaled(6.0f)));
    if (!ImGui::BeginPopupModal(
            TITLE, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
    {
        ImGui::PopStyleVar();
        return;
    }

    const Pane& pane =
        state.panes[(size_t)std::min(closing.request.pane, (int)state.panes.size() - 1)];
    bool has_view = !closing.is_quitting && closing.request.view >= 0 &&
                    closing.request.view < (int)pane.views.size();
    Document* single =
        has_view ? app_document(state, pane.views[(size_t)closing.request.view].document_id)
                 : nullptr;
    if (single != nullptr)
    {
        ImGui::Text("%s has unsaved changes.", single->name.c_str());
    }
    else
    {
        ImGui::TextUnformatted("These files have unsaved changes:");
        for (int i = app_next_modified(state, 0); i >= 0; i = app_next_modified(state, i + 1))
        {
            ImGui::BulletText("%s",
                              app_short_path(state, state.documents[(size_t)i]->path).c_str());
        }
    }
    ImGui::Dummy(ImVec2(0.0f, scaled(6.0f)));
    bool is_save = ImGui::Button(single != nullptr ? "Save" : "Save all");
    ImGui::SameLine();
    bool is_discard = ImGui::Button("Don't save");
    ImGui::SameLine();
    bool is_cancel = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    if (is_save)
    {
        // Asked again if saving fails: the request then still finds unsaved changes
        bool is_saved = true;
        for (Document* document : state.documents)
        {
            bool is_wanted = single == nullptr || document == single;
            if (is_wanted && text_buffer_is_modified(document->buffer))
            {
                is_saved = document_save(*document) && is_saved;
            }
        }
        if (is_saved)
        {
            state.requests.push_back(closing.request);
        }
        else
        {
            app_set_status(state, "Not everything could be saved", true);
        }
    }
    if (is_discard)
    {
        closing.request.is_confirmed = true;
        state.requests.push_back(closing.request);
    }
    if (is_save || is_discard || is_cancel)
    {
        closing.is_open = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    ImGui::PopStyleVar();
}

static void draw_changed_question(AppState& state)
{
    constexpr const char* TITLE = "Changed by another program";
    Document* changed = nullptr;
    for (Document* document : state.documents)
    {
        changed = changed == nullptr && document->is_changed_on_disk ? document : changed;
    }
    if (changed != nullptr && !state.closing.is_open && !ImGui::IsPopupOpen(TITLE))
    {
        ImGui::OpenPopup(TITLE);
    }
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(scaled(8.0f), scaled(6.0f)));
    if (ImGui::BeginPopupModal(
            TITLE, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
    {
        if (changed == nullptr)
        {
            ImGui::CloseCurrentPopup();
        }
        else
        {
            ImGui::Text("%s was changed on disk, and you have unsaved changes here.",
                        changed->name.c_str());
            ImGui::Dummy(ImVec2(0.0f, scaled(6.0f)));
            bool is_theirs = ImGui::Button("Load the one on disk");
            ImGui::SameLine();
            bool is_mine = ImGui::Button("Keep mine");
            if (is_theirs || is_mine)
            {
                Request& request = push_request(state, is_theirs ? RequestKind::RELOAD_THEIRS
                                                                 : RequestKind::KEEP_MINE);
                request.view = changed->id;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

static void draw_about(AppState& state)
{
    constexpr const char* TITLE = "About Hocho";
    if (state.is_about_open && !ImGui::IsPopupOpen(TITLE))
    {
        ImGui::OpenPopup(TITLE);
    }
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(scaled(8.0f), scaled(6.0f)));
    if (ImGui::BeginPopupModal(
            TITLE, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
    {
        ImGui::TextUnformatted("Hocho " APP_VERSION);
        ImGui::TextUnformatted("A small, fast code editor for C and C++.");
        ImGui::Dummy(ImVec2(0.0f, scaled(6.0f)));
        ImGui::TextDisabled("JetBrains Mono: Copyright 2020 The JetBrains Mono Project Authors,\n"
                            "SIL Open Font License 1.1\n"
                            "Dear ImGui: Copyright (c) 2014-2026 Omar Cornut, MIT License\n"
                            "tomlc17: Copyright (c) 2024-2026 CK Tan, MIT License\n"
                            "The full texts are in the licenses folder.");
        ImGui::Dummy(ImVec2(0.0f, scaled(6.0f)));
        if (ImGui::Button("Close") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            state.is_about_open = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

// A button that stays lit while it's on. Returns true when clicked.
static bool draw_toggle(const char* label, bool& value, const char* tooltip)
{
    if (value)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_Header));
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_CheckMark));
    }
    bool was_on = value;
    bool is_clicked = ImGui::Button(label);
    if (was_on)
    {
        ImGui::PopStyleColor(2);
    }
    if (is_clicked)
    {
        value = !value;
    }
    ImGui::SetItemTooltip("%s", tooltip);
    return is_clicked;
}
