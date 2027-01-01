#include "gui.hpp"

#include "search.hpp"
#include "theme.hpp"
#include "version.hpp"
#include "widgets.hpp"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstring>

constexpr float TITLE_HEIGHT = 32.0f;
constexpr float WINDOW_BUTTON_WIDTH = 46.0f;
constexpr float POINT_SIZE = 1.76f; // of a font in Dear ImGui's measure, which is its line
constexpr float STATUS_HEIGHT = 24.0f;
constexpr float PREVIEW_FONT = 0.95f;
constexpr float LIST_FONT = 0.9f;      // of the code's size, in output and results
constexpr float SPLITTER_WIDTH = 4.0f; // at 100%
constexpr float MIN_TREE_WIDTH = 120.0f;
constexpr float MIN_PANEL_HEIGHT = 80.0f;
constexpr float MIN_CODE_SIZE = 160.0f;
constexpr float PICKER_WIDTH = 760.0f;
constexpr int PICKER_ROWS = 14;
constexpr int MAX_PICKER_ITEMS = 200;
constexpr int MAX_PATH_LETTERS = 44;
constexpr int MAX_MATCHES = 100000;
constexpr ImU32 CLOSE_HOVER = IM_COL32(0xC4, 0x2B, 0x1C, 255); // Windows' own red
constexpr float TREE_ROW_HEIGHT = 20.0f;
constexpr float TREE_INDENT = 12.0f;

static Request& push_request(AppState& state, RequestKind kind);
static void handle_shortcuts(AppState& state);
static void draw_menu_bar(AppState& state);
static void draw_title_controls(AppState& state);
static void draw_window_buttons(const AppState& state);
static void draw_body(AppState& state, ImVec2 size);
static void draw_splitter(const char* id, ImVec2 size, bool is_vertical, float& value,
                          float direction);
static void draw_tree(AppState& state);
static void draw_panes(AppState& state, ImVec2 size);
static void draw_pane(AppState& state, int index);
static void draw_preview(AppState& state, int index, CodeView& view, const Document& document);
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
    // The menu bar is a title row: its height comes from the frame padding
    float menu_padding = floorf((scaled(TITLE_HEIGHT) - ImGui::GetTextLineHeight()) / 2.0f);
    ImVec2 padding = ImGui::GetStyle().FramePadding;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(padding.x, menu_padding));
    ImGui::Begin("##main", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar(3);
    draw_menu_bar(state);
    float status_height = floorf(scaled(STATUS_HEIGHT));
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
        if (document != nullptr && !app_active_view(state)->is_preview && (is_fold || is_unfold))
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
    else if (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_V, false))
    {
        push_request(state, RequestKind::PREVIEW);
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
    if (app_active_document(state) == nullptr || app_active_view(state)->is_preview)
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
    bool has_text = has_file && !view->is_preview;
    bool has_project = !state.project.path.empty();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(scaled(10.0f), scaled(5.0f)));
    float menu_padding = floorf((scaled(TITLE_HEIGHT) - ImGui::GetTextLineHeight()) / 2.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                        ImVec2(ImGui::GetStyle().FramePadding.x, menu_padding));
    if (!ImGui::BeginMenuBar())
    {
        ImGui::PopStyleVar(2);
        return;
    }
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, theme_colors().menu_highlight);
    ImGui::PushStyleColor(ImGuiCol_Header, theme_colors().menu_highlight);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 0.0f);
    float logo = scaled(16.0f);
    ImVec2 corner = ImGui::GetWindowPos();
    draw_logo(ImGui::GetWindowDrawList(),
              ImVec2(corner.x + scaled(11.0f), corner.y + (scaled(TITLE_HEIGHT) - logo) / 2.0f),
              logo);
    ImGui::SetCursorPosX(scaled(38.0f));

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
        if (ImGui::MenuItem("Undo", "Ctrl+Z", false, has_text))
        {
            code_view_undo(*view, *document);
        }
        if (ImGui::MenuItem("Redo", "Ctrl+Y", false, has_text))
        {
            code_view_redo(*view, *document);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Cut", "Ctrl+X", false, has_text))
        {
            code_view_cut(*view, *document);
        }
        if (ImGui::MenuItem("Copy", "Ctrl+C", false, has_text))
        {
            code_view_copy(*view, *document);
        }
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, has_text))
        {
            code_view_paste(*view, *document);
        }
        if (ImGui::MenuItem("Select all", "Ctrl+A", false, has_text))
        {
            code_view_select_all(*view, *document);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Find in file", "Ctrl+F", false, has_text))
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
        ImGui::MenuItem("Code map", nullptr, &state.settings.is_map_shown);
        ImGui::Separator();
        if (ImGui::MenuItem("Split", nullptr, false, has_file))
        {
            push_request(state, RequestKind::SPLIT);
        }
        if (ImGui::MenuItem("Fold all", "Ctrl+M, O", false, has_text))
        {
            document_fold_all(*document, true);
        }
        if (ImGui::MenuItem("Unfold all", "Ctrl+M, A", false, has_text))
        {
            document_fold_all(*document, false);
        }
        if (ImGui::MenuItem("Go back", "Alt+Left", false, !state.history.empty()))
        {
            push_request(state, RequestKind::GO_BACK);
        }
        if (ImGui::MenuItem("Preview markdown", "Ctrl+Shift+V", false,
                            has_text && document->is_markdown))
        {
            push_request(state, RequestKind::PREVIEW);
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
            constexpr int SIZES[] = { 8, 9, 10, 11, 12, 13, 14, 16, 18, 20 };
            for (int size : SIZES)
            {
                char label[16];
                snprintf(label, sizeof(label), "%d pt", size);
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
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    state.title_bar.height = floorf(scaled(TITLE_HEIGHT));
    state.title_bar.menus_end = ImGui::GetCursorPosX();
    draw_title_controls(state);
    ImGui::EndMenuBar();
    ImGui::PopStyleVar();
}

// The right side of the title row: what F12 runs, a button to run it, and the window's buttons.
static void draw_title_controls(AppState& state)
{
    const ThemeColors& colors = theme_colors();
    TitleBar& title = state.title_bar;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float width = ImGui::GetWindowWidth();
    title.button_width = floorf(scaled(WINDOW_BUTTON_WIDTH));
    title.buttons_start = width - title.button_width * 3.0f;
    title.controls_start = title.buttons_start;
    title.controls_end = title.buttons_start;

    if (!state.project.commands.empty())
    {
        const BuildCommand& current = state.project.commands[(size_t)std::min(
            state.current_command, (int)state.project.commands.size() - 1)];
        float combo = scaled(130.0f);
        float button = ImGui::GetFrameHeight();
        title.controls_start = title.buttons_start - scaled(16.0f) - combo - button;
        title.controls_end = title.buttons_start - scaled(8.0f);
        float y = floorf((title.height - button) / 2.0f);
        ImGui::SetCursorPos(ImVec2(title.controls_start, y));
        ImGui::SetNextItemWidth(combo);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(scaled(6.0f), scaled(6.0f)));
        bool is_picking =
            ImGui::BeginCombo("##command", current.name.c_str(), ImGuiComboFlags_NoArrowButton);
        ImVec2 combo_max = ImGui::GetItemRectMax();
        draw_arrow(draw, ImVec2(combo_max.x - scaled(12.0f), combo_max.y - button / 2.0f), true);
        if (is_picking)
        {
            for (int i = 0; i < (int)state.project.commands.size(); i++)
            {
                ImGui::PushID(i);
                if (ImGui::Selectable(state.project.commands[(size_t)i].name.c_str(),
                                      i == state.current_command))
                {
                    state.current_command = i;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::PopStyleVar();
        ImGui::SetCursorPos(ImVec2(title.controls_start + combo + scaled(4.0f), y));
        bool is_running = state.build.is_running;
        if (icon_button("##run", is_running ? Icon::STOP : Icon::PLAY, false,
                        is_running ? "Stop" : "Run (F12)",
                        is_running ? colors.error : colors.success))
        {
            push_request(state, is_running ? RequestKind::STOP_BUILD : RequestKind::BUILD);
        }
    }

    // What is open, in the middle of the room that is left
    std::string text = state.project.name;
    const Document* document = app_active_document(state);
    if (document != nullptr)
    {
        text = app_short_path(state, document->path) + (text.empty() ? "" : "  -  " + text);
    }
    float room = title.controls_start - title.menus_end;
    float text_width = ImGui::CalcTextSize(text.c_str()).x;
    if (text_width < room)
    {
        float x = std::clamp((width - text_width) / 2.0f, title.menus_end,
                             title.controls_start - text_width);
        ImVec2 corner = ImGui::GetWindowPos();
        draw->AddText(
            ImVec2(floorf(corner.x + x),
                   floorf(corner.y + (title.height - ImGui::GetTextLineHeight()) / 2.0f)),
            colors.text_dim, text.c_str());
    }
    draw_window_buttons(state);
}

// Minimize, maximize and close, in the shapes of Windows 11.
static void draw_window_buttons(const AppState& state)
{
    const ThemeColors& colors = theme_colors();
    const TitleBar& title = state.title_bar;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 corner = ImGui::GetWindowPos();
    draw->PushClipRectFullScreen();
    for (int i = 0; i < 3; i++)
    {
        ImVec2 min(corner.x + title.buttons_start + (float)i * title.button_width, corner.y);
        ImVec2 max(min.x + title.button_width, min.y + title.height);
        bool is_hovered = title.hovered_button == i;
        ImU32 color = colors.text;
        if (is_hovered)
        {
            draw->AddRectFilled(min, max, i == 2 ? CLOSE_HOVER : colors.row_hover);
            color = i == 2 ? IM_COL32_WHITE : colors.text;
        }
        float half = floorf(scaled(5.0f));
        ImVec2 center(floorf((min.x + max.x) / 2.0f) + 0.5f,
                      floorf((min.y + max.y) / 2.0f) + 0.5f);
        float line = std::max(1.0f, floorf(scaled(1.0f)));
        ImVec2 a(center.x - half, center.y - half);
        ImVec2 b(center.x + half, center.y + half);
        if (i == 0)
        {
            draw->AddLine(ImVec2(a.x, center.y), ImVec2(b.x, center.y), color, line);
        }
        else if (i == 1 && state.title_bar.is_maximized)
        {
            float step = floorf(scaled(2.0f));
            draw->AddRect(ImVec2(a.x, a.y + step), ImVec2(b.x - step, b.y), color, 0.0f, 0, line);
            draw->AddLine(ImVec2(a.x + step, a.y), ImVec2(b.x, a.y), color, line);
            draw->AddLine(ImVec2(b.x, a.y), ImVec2(b.x, b.y - step), color, line);
        }
        else if (i == 1)
        {
            draw->AddRect(a, b, color, 0.0f, 0, line);
        }
        else
        {
            draw->AddLine(a, b, color, line);
            draw->AddLine(ImVec2(a.x, b.y), ImVec2(b.x, a.y), color, line);
        }
    }
    draw->PopClipRect();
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
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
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
    float row_height = floorf(scaled(TREE_ROW_HEIGHT));
    float indent = scaled(TREE_INDENT);
    float padding = scaled(8.0f);
    const Document* active = app_active_document(state);
    int toggled = -1;

    ImVec2 title = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x;
    float title_height = tab_strip_height();
    ImGui::Dummy(ImVec2(width, title_height));
    draw->AddRectFilled(title, ImVec2(title.x + width, title.y + title_height), colors.tree_title);
    draw->AddText(ImVec2(title.x + scaled(12.0f),
                         floorf(title.y + (title_height - ImGui::GetTextLineHeight()) / 2.0f)),
                  colors.text, state.project.name.c_str());
    ImGui::Dummy(ImVec2(0.0f, scaled(4.0f)));

    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, scaled(8.0f));
    ImGui::BeginChild("##rows");
    ImGui::PopStyleVar();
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
            if (is_active || is_hovered)
            {
                draw->AddRectFilled(min, max, is_active ? colors.tree_selected : colors.row_hover);
            }

            float x = min.x + padding + (float)row.depth * indent;
            float middle = (min.y + max.y) / 2.0f;
            draw->PushClipRect(min, max, true);
            if (is_folder)
            {
                draw_tree_arrow(draw, ImVec2(x + indent / 2.0f, middle), node.is_open);
                draw_folder(draw, ImVec2(x + indent, middle));
            }
            else
            {
                draw_badge(draw, ImVec2(x + indent, middle), node.badge);
            }
            float text_x = x + indent + badge_width() + scaled(5.0f);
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

    std::vector<TabItem> items;
    for (const CodeView& view : pane.views)
    {
        const Document* document = app_document(state, view.document_id);
        items.push_back({ view.is_preview ? -document->id : document->id,
                          view.is_preview ? "Preview " + document->name : document->name,
                          app_short_path(state, document->path),
                          !view.is_preview && text_buffer_is_modified(document->buffer) });
    }
    const CodeView& shown =
        pane.views[(size_t)std::clamp(pane.active, 0, (int)pane.views.size() - 1)];
    bool can_preview = !shown.is_preview && app_document(state, shown.document_id)->is_markdown;
    float button_width = can_preview ? ImGui::GetFrameHeight() + scaled(6.0f) : 0.0f;
    ImVec2 corner = ImGui::GetCursorScreenPos();
    float strip_width = ImGui::GetContentRegionAvail().x;
    TabStripResult tabs = tab_strip("##tabs", items, pane.active, index == state.active_pane, true,
                                    pane.is_select_wanted, pane.tab_scroll, button_width);
    if (can_preview)
    {
        ImVec2 below = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos(ImVec2(corner.x + strip_width - button_width, corner.y));
        if (icon_button("##preview", Icon::PREVIEW, false, "Preview (Ctrl+Shift+V)"))
        {
            state.active_pane = index;
            push_request(state, RequestKind::PREVIEW);
        }
        ImGui::SetCursorScreenPos(below);
    }
    pane.is_select_wanted = false;
    if (tabs.clicked >= 0)
    {
        pane.active = tabs.clicked;
        pane.is_select_wanted = true;
        pane.views[(size_t)tabs.clicked].is_focus_wanted = true;
    }
    else if (tabs.moved_from >= 0)
    {
        std::swap(pane.views[(size_t)tabs.moved_from], pane.views[(size_t)tabs.moved_to]);
        pane.active = tabs.moved_to;
    }
    else if (tabs.closed >= 0)
    {
        Request& request = push_request(state, RequestKind::CLOSE_VIEW);
        request.pane = index;
        request.view = tabs.closed;
    }

    pane.active = std::clamp(pane.active, 0, (int)pane.views.size() - 1);
    CodeView& view = pane.views[(size_t)pane.active];
    Document& document = *app_document(state, view.document_id);
    code_view_follow(view, document);
    if (view.is_preview)
    {
        draw_preview(state, index, view, document);
        return;
    }
    bool is_finding = state.find.is_open && index == state.active_pane;
    if (is_finding)
    {
        draw_find_bar(state, view, document);
    }

    CodeViewInput input;
    input.index = &state.index;
    input.font = state.code_font;
    input.font_size = state.settings.font_size * POINT_SIZE;
    input.is_map_shown = state.settings.is_map_shown;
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

static void draw_preview(AppState& state, int index, CodeView& view, const Document& document)
{
    if (view.is_focus_wanted)
    {
        ImGui::SetWindowFocus();
        view.is_focus_wanted = false;
    }
    MarkdownInput input;
    input.buffer = &document.buffer;
    input.index = &state.index;
    input.directory = files_directory(document.path);
    input.code_font = state.code_font;
    input.text_size = state.settings.font_size * POINT_SIZE * PREVIEW_FONT;
    input.is_keyboard_blocked = state.is_fold_chord || state.picker.is_open;
    ImGui::PushID(-document.id);
    std::string link;
    if (markdown_view_draw(view.preview, input, link))
    {
        push_request(state, RequestKind::OPEN_LINK).path = link;
    }
    ImGui::PopID();
    if (ImGui::IsWindowFocused())
    {
        state.active_pane = index;
    }
}

static void draw_welcome(AppState& state)
{
    struct Hint
    {
        const char* keys;
        const char* text;
    };
    constexpr Hint HINTS[] = { { "Ctrl+O", "Open a file or project" },
                               { "Ctrl+P", "Go to a file by name" },
                               { "Ctrl+Shift+F", "Find in the project" },
                               { "Ctrl+click", "Go to a definition" },
                               { "F12", "Build" } };
    constexpr size_t MAX_RECENT = 5;
    const ThemeColors& colors = theme_colors();
    bool has_project = !state.project.path.empty();
    size_t recent_count = has_project ? 0 : std::min(state.settings.projects.size(), MAX_RECENT);

    ImVec2 min = ImGui::GetCursorScreenPos();
    ImVec2 region = ImGui::GetContentRegionAvail();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, ImVec2(min.x + region.x, min.y + region.y), colors.code_background);
    float line = floorf(ImGui::GetTextLineHeight() * 1.7f);
    float width = scaled(380.0f);
    float rows =
        (float)std::size(HINTS) + (recent_count > 0 ? (float)recent_count + 1.5f : 0.0f) + 4.0f;
    float x = floorf(min.x + std::max((region.x - width) / 2.0f, scaled(20.0f)));
    float y = floorf(min.y + std::max((region.y - rows * line) / 2.0f, scaled(20.0f)));

    draw_logo(draw, ImVec2(x, y), scaled(36.0f));
    const char* title = has_project ? state.project.name.c_str() : "Hocho";
    float title_size = scaled(INTERFACE_FONT_SIZE * 1.8f);
    draw->AddText(ImGui::GetFont(), title_size, ImVec2(x + scaled(50.0f), y + scaled(3.0f)),
                  colors.text, title);
    y += line * 2.4f;
    for (const Hint& hint : HINTS)
    {
        draw->AddText(ImVec2(x, y), colors.accent, hint.keys);
        draw->AddText(ImVec2(x + scaled(120.0f), y), colors.text_dim, hint.text);
        y += line;
    }
    if (has_project)
    {
        return;
    }

    y += line * 0.5f;
    if (recent_count > 0)
    {
        draw->AddText(ImVec2(x, y), colors.text, "Recent projects");
        y += line;
    }
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, colors.row_hover);
    for (size_t i = 0; i < recent_count; i++)
    {
        const std::string& path = state.settings.projects[i].path;
        ImGui::SetCursorScreenPos(ImVec2(x - scaled(6.0f), y - scaled(3.0f)));
        ImGui::PushID((int)i);
        if (ImGui::Selectable("##recent", false, 0,
                              ImVec2(width, ImGui::GetTextLineHeight() + scaled(6.0f))))
        {
            push_request(state, RequestKind::OPEN).path = path;
        }
        ImGui::PopID();
        std::string name = files_name(path);
        name = name.substr(0, name.find_last_of('.'));
        draw->AddText(ImVec2(x, y), colors.source_file, name.c_str());
        draw->AddText(ImVec2(x + scaled(120.0f), y), colors.text_dim,
                      files_directory(path).c_str());
        y += line;
    }
    ImGui::PopStyleColor();
    ImGui::SetCursorScreenPos(ImVec2(x, y + line * 0.4f));
    if (ImGui::Button("New project...", ImVec2(scaled(120.0f), 0.0f)))
    {
        push_request(state, RequestKind::NEW_PROJECT);
    }
}

// -------------------------------------------------------------------------
// Find in this file
// -------------------------------------------------------------------------

static void draw_find_bar(AppState& state, CodeView& view, Document& document)
{
    FindBar& find = state.find;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(scaled(8.0f), scaled(5.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(scaled(4.0f), scaled(5.0f)));
    ImGui::BeginChild("##find", ImVec2(0.0f, 0.0f),
                      ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);
    // Both fields in one row where there is room, else below each other
    float room = ImGui::GetContentRegionAvail().x;
    float buttons = ImGui::GetFrameHeight() * 5.0f + scaled(24.0f);
    float count_width = scaled(86.0f);
    float replace_buttons = scaled(150.0f);
    bool is_one_row = room > scaled(820.0f);
    float field = is_one_row ? std::min((room - buttons - count_width - replace_buttons) / 2.0f,
                                        scaled(360.0f))
                             : std::max(room - buttons - count_width, scaled(60.0f));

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
    if (icon_button("##case", Icon::MATCH_CASE, find.options.is_case_sensitive,
                    "Match upper and lower case"))
    {
        find.options.is_case_sensitive = !find.options.is_case_sensitive;
        is_typed = true;
    }
    ImGui::SameLine();
    if (icon_button("##word", Icon::WHOLE_WORD, find.options.is_whole_word, "Whole words only"))
    {
        find.options.is_whole_word = !find.options.is_whole_word;
        is_typed = true;
    }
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
    if (icon_button("##previous", Icon::UP, false, "Previous (Shift+Enter)"))
    {
        go_to_match(find, view, document, -1, false);
    }
    ImGui::SameLine();
    if (icon_button("##next", Icon::DOWN, false, "Next (Enter)"))
    {
        go_to_match(find, view, document, 1, false);
    }
    ImGui::SameLine();
    auto current = std::lower_bound(find.matches.begin(), find.matches.end(),
                                    std::min(view.cursor, view.anchor));
    bool is_at_match = current != find.matches.end() &&
                       *current == std::min(view.cursor, view.anchor) &&
                       view.cursor != view.anchor;
    char count[48] = "";
    if (is_at_match)
    {
        snprintf(count, sizeof(count), "%d of %d", (int)(current - find.matches.begin()) + 1,
                 (int)find.matches.size());
    }
    else if (find.needle[0] != '\0')
    {
        snprintf(count, sizeof(count), find.matches.empty() ? "nothing" : "%d found",
                 (int)find.matches.size());
    }
    ImVec2 count_place = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(count_width, ImGui::GetFrameHeight()));
    ImGui::GetWindowDrawList()->AddText(
        ImVec2(count_place.x + scaled(4.0f), count_place.y + ImGui::GetStyle().FramePadding.y),
        find.matches.empty() ? theme_colors().error : theme_colors().text_dim, count);

    if (is_one_row)
    {
        ImGui::SameLine();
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
    if (ImGui::Button("All"))
    {
        replace_all(state, view, document);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - ImGui::GetFrameHeight() - scaled(6.0f));
    bool is_closed = icon_button("##close", Icon::CLOSE, false, "Close (Escape)");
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
    const std::vector<TabItem> items = { { 1, "Output", "", false }, { 2, "Search", "", false } };
    float close_width = ImGui::GetFrameHeight() + scaled(4.0f);
    ImVec2 corner = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x;
    float scroll = 0.0f;
    TabStripResult tabs = tab_strip("##panel tabs", items, (int)state.panel_tab, false, false,
                                    false, scroll, close_width);
    if (tabs.clicked >= 0)
    {
        state.panel_tab = (PanelTab)tabs.clicked;
        state.search.is_focus_wanted = state.panel_tab == PanelTab::SEARCH;
    }
    ImVec2 below = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(corner.x + width - close_width, corner.y));
    if (icon_button("##hide", Icon::CLOSE, false, "Hide"))
    {
        state.is_panel_shown = false;
    }
    ImGui::SetCursorScreenPos(below);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, theme_colors().list);
    switch (state.panel_tab)
    {
        case PanelTab::OUTPUT:
            draw_output(state);
            break;
        case PanelTab::SEARCH:
            draw_search(state);
            break;
    }
    ImGui::PopStyleColor();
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
    ImGui::PushFont(state.code_font, state.settings.font_size * POINT_SIZE * LIST_FONT);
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
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(scaled(8.0f), scaled(5.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(scaled(4.0f), scaled(4.0f)));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, colors.panel);
    ImGui::BeginChild("##search header", ImVec2(0.0f, 0.0f),
                      ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);
    ImGui::PopStyleColor();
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
    if (icon_button("##case", Icon::MATCH_CASE, search.options.is_case_sensitive,
                    "Match upper and lower case"))
    {
        search.options.is_case_sensitive = !search.options.is_case_sensitive;
        is_changed = true;
    }
    ImGui::SameLine();
    if (icon_button("##word", Icon::WHOLE_WORD, search.options.is_whole_word, "Whole words only"))
    {
        search.options.is_whole_word = !search.options.is_whole_word;
        is_changed = true;
    }
    if (is_changed)
    {
        push_request(state, RequestKind::SEARCH_PROJECT);
    }
    ImGui::SameLine();
    if (search.needle[0] != '\0')
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("  %d in %d files%s", search.hit_count, (int)search.files.size(),
                            search.pending > 0 ? "..." : "");
    }
    if (is_left && app_active_view(state) != nullptr)
    {
        app_active_view(state)->is_focus_wanted = true;
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("##results");
    ImGui::PushFont(state.code_font, state.settings.font_size * POINT_SIZE * LIST_FONT);
    float letter = ImGui::GetFontBaked()->GetCharAdvance('0');
    size_t longest = 0;
    for (const SearchFile& file : search.files)
    {
        longest = std::max(longest, app_short_path(state, file.path).size());
    }
    float path_width = (float)std::min(longest, (size_t)MAX_PATH_LETTERS) * letter;
    float row_height = ImGui::GetTextLineHeight() + scaled(1.0f);
    ImGuiListClipper clipper;
    clipper.Begin((int)search.rows.size(), row_height);
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
        {
            // File, line and code in columns. A file's name is bright on its first row only
            const SearchRow& row = search.rows[(size_t)i];
            const SearchFile& file = search.files[(size_t)row.file];
            const SearchHit& hit = file.hits[(size_t)row.hit];
            ImGui::PushID(i);
            bool is_clicked = ImGui::InvisibleButton(
                "##row", ImVec2(std::max(ImGui::GetContentRegionAvail().x, 1.0f), row_height));
            ImVec2 min = ImGui::GetItemRectMin();
            ImVec2 max = ImGui::GetItemRectMax();
            ImDrawList* draw = ImGui::GetWindowDrawList();
            if (ImGui::IsItemHovered())
            {
                draw->AddRectFilled(min, max, colors.list_selected);
            }
            float x = min.x + scaled(12.0f);
            std::string path = app_short_path(state, file.path);
            if (path.size() > (size_t)MAX_PATH_LETTERS)
            {
                path = "..." + path.substr(path.size() - (size_t)MAX_PATH_LETTERS + 3);
            }
            draw->AddText(ImVec2(x, min.y), row.hit == 0 ? colors.text : colors.line_number,
                          path.c_str());
            x += path_width + letter * 2.0f;
            std::string number = std::to_string(hit.line + 1);
            draw->AddText(ImVec2(x + (float)(5 - std::min((int)number.size(), 5)) * letter, min.y),
                          colors.text_dim, number.c_str());
            x += letter * 7.0f;
            float before = ImGui::CalcTextSize(hit.text.c_str(),
                                               hit.text.c_str() + std::min((size_t)hit.text_column,
                                                                           hit.text.size()))
                               .x;
            draw->AddRectFilled(ImVec2(x + before, min.y),
                                ImVec2(x + before + (float)hit.len * letter, max.y),
                                colors.symbol_highlight);
            code_view_draw_text(draw, ImVec2(x, min.y), hit.text, state.index, max.x);
            if (is_clicked)
            {
                Request& request = push_request(state, RequestKind::OPEN);
                request.path = file.path;
                request.line = hit.line;
                request.column = hit.column;
                request.len = hit.len;
            }
            ImGui::PopID();
        }
    }
    ImGui::PopFont();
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
    if (!state.project.path.empty())
    {
        int pending = jobs_pending();
        right = pending > 0 ? "Reading " + std::to_string(pending) + " files"
                            : std::to_string(state.index.symbol_count) + " symbols";
    }
    const Document* document = app_active_document(state);
    if (document != nullptr && !app_active_view(state)->is_preview)
    {
        const CodeView* view = app_active_view(state);
        int line = text_buffer_line_of(document->buffer, view->cursor);
        right += right.empty() ? "" : "        ";
        right += document->indent == "\t" ? "Tabs"
                                          : std::to_string(document->indent.size()) + " spaces";
        right += document->buffer.is_crlf ? "        CRLF" : "        LF";
        right += "        Line " + std::to_string(line + 1) + "    Col " +
                 std::to_string(code_view_column(*document, view->cursor) + 1);
    }
    float width = ImGui::CalcTextSize(right.c_str()).x;
    draw->AddText(ImVec2(max.x - width - scaled(14.0f), y), colors.text_dim, right.c_str());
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
    ImGui::SetNextWindowPos(ImVec2(floorf(viewport->Pos.x + (viewport->Size.x - width) / 2.0f),
                                   floorf(viewport->Pos.y + viewport->Size.y * 0.16f)));
    ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(scaled(1.0f), scaled(1.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ImGui::GetStyle().PopupRounding);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, colors.list);
    ImGui::PushStyleColor(ImGuiCol_Border, colors.tab_active);
    if (picker.is_new)
    {
        ImGui::SetNextWindowFocus();
    }
    ImGui::Begin("##picker", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoNav);
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);

    if (picker.is_new)
    {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(scaled(10.0f), scaled(8.0f)));
    ImGui::InputTextWithHint("##typed",
                             is_files ? "Go to file" : "Several definitions: which one?",
                             picker.typed.data(), picker.typed.size());
    ImGui::PopStyleVar();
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

    float row_height = floorf(ImGui::GetTextLineHeight() + scaled(8.0f));
    ImGui::BeginChild("##items",
                      ImVec2(0.0f, row_height * (float)std::min(std::max(count, 1), PICKER_ROWS)));
    if (count == 0)
    {
        ImGui::SetCursorPos(ImVec2(scaled(10.0f), scaled(4.0f)));
        ImGui::TextDisabled(state.files.empty() && is_files ? "No project files" : "Nothing fits");
    }
    std::string typed = files_key(picker.typed.data());
    for (int i = 0; i < count; i++)
    {
        ImGui::PushID(i);
        int item = picker.items[(size_t)i];
        if (ImGui::InvisibleButton("##item", ImVec2(ImGui::GetContentRegionAvail().x, row_height)))
        {
            accepted = i;
        }
        if (i == picker.selected && previous != i)
        {
            ImGui::SetScrollHereY(0.5f);
        }
        ImVec2 min = ImGui::GetItemRectMin();
        ImVec2 max = ImGui::GetItemRectMax();
        bool is_visible = ImGui::IsItemVisible();
        bool is_hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        if (!is_visible)
        {
            continue;
        }
        ImDrawList* draw = ImGui::GetWindowDrawList();
        if (i == picker.selected || is_hovered)
        {
            draw->AddRectFilled(min, max,
                                i == picker.selected ? colors.list_selected : colors.row_hover);
        }
        float y = floorf((min.y + max.y - ImGui::GetTextLineHeight()) / 2.0f);
        float x = min.x + scaled(10.0f);
        std::string first;
        std::string second;
        if (is_files)
        {
            first = files_name(state.short_paths[(size_t)item]);
            second = files_directory(state.short_paths[(size_t)item]);
            draw_badge(draw, ImVec2(x, (min.y + max.y) / 2.0f),
                       file_badge(files_extension(first)));
            x += badge_width() + scaled(8.0f);
        }
        else
        {
            const Place& place = picker.places[(size_t)item];
            first = place.signature;
            second = app_short_path(state, place.path) + ":" + std::to_string(place.line + 1);
        }

        // What was typed, where it is in the name in one piece
        size_t found = typed.empty() ? std::string::npos : files_key(first).find(typed);
        if (found != std::string::npos)
        {
            const char* text = first.c_str();
            float from = ImGui::CalcTextSize(text, text + found).x;
            float to = ImGui::CalcTextSize(text, text + found + typed.size()).x;
            draw->AddRectFilled(ImVec2(x + from, y),
                                ImVec2(x + to, y + ImGui::GetTextLineHeight()),
                                colors.symbol_highlight);
        }
        draw->AddText(ImVec2(x, y), colors.text, first.c_str());
        float second_x = max.x - scaled(10.0f) - ImGui::CalcTextSize(second.c_str()).x;
        float first_end = x + ImGui::CalcTextSize(first.c_str()).x + scaled(16.0f);
        draw->AddText(ImVec2(floorf(std::max(second_x, first_end)), y), colors.text_dim,
                      second.c_str());
    }
    ImGui::EndChild();

    bool is_left =
        ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
        (!picker.is_new && !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows));
    ImGui::End();
    ImGui::PopStyleVar();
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
        ImGui::TextUnformatted("Hocho " VERSION_TEXT);
        ImGui::TextUnformatted("A small, fast code editor for C and C++, by RoyalPizza.");
        ImGui::TextLinkOpenURL("github.com/RoyalPizza/hocho",
                               "https://github.com/RoyalPizza/hocho");
        ImGui::Dummy(ImVec2(0.0f, scaled(6.0f)));
        ImGui::TextDisabled("Built with Dear ImGui, tomlc17 and JetBrains Mono. Their licenses:");
        ImGui::BeginChild("##licenses", ImVec2(scaled(600.0f), scaled(260.0f)),
                          ImGuiChildFlags_Borders);
        ImGui::TextUnformatted(state.licenses.c_str());
        ImGui::EndChild();
        if (ImGui::Button("Close") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            state.is_about_open = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}
