#include "code_view.hpp"

#include "lexer.hpp"
#include "theme.hpp"

#include "imgui.h"
#include "imgui_internal.h"

#include <emmintrin.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

constexpr int TAB_WIDTH = 4;
constexpr float LINE_SPACING = 1.04f; // line height, as a factor of the font's own
constexpr int WHEEL_LINES = 3;
constexpr int MIN_NUMBER_DIGITS = 4;
constexpr float GUTTER_GAP = 1.6f; // around the line numbers, in letters
constexpr float FOLD_WIDTH = 1.8f; // of the fold arrows, in letters
constexpr int REVEAL_MARGIN = 3;   // lines kept between the cursor and the edge
constexpr int REVEAL_COLUMNS = 6;
constexpr double BLINK_SECONDS = 0.5;
constexpr double BLINK_STOP_SECONDS = 10.0; // then it stays on, and the app can sleep
constexpr int COMPLETION_ROWS = 10;
constexpr int MIN_COMPLETION_PREFIX = 2;
constexpr float COMPLETION_WIDTH = 52.0f; // in letters
constexpr int MAX_BRACE_SEARCH = 200000;
constexpr float CURSOR_WIDTH = 2.0f;
constexpr float SQUIGGLE_SIZE = 2.0f;
constexpr float MAP_WIDTH = 64.0f; // at 100%
constexpr float MAP_LINE_HEIGHT = 2.0f;
constexpr float MAP_LETTER_WIDTH = 0.6f;
constexpr ImU32 MAP_ALPHA = 200;
constexpr int MAX_BRACKET_SEARCH = 20000; // bytes each way
constexpr int MAX_GUIDE_COLUMNS = 200;

// Sizes and places for this frame.
struct Layout
{
    ImVec2 min; // of the whole view
    ImVec2 max;
    float text_x = 0.0f; // where column 0 is drawn, before scrolling
    float gutter_right = 0.0f;
    float char_width = 0.0f;
    float line_height = 0.0f;
    float font_size = 0.0f;
    ImFont* font = nullptr;
    const std::vector<HiddenLines>* hidden = nullptr;
    int row_count = 0;
};

static void make_layout(Layout& layout, Document& document, const CodeViewInput& input,
                        ImVec2 size);
static int hidden_before(const Layout& layout, int line);
static int line_from_row(const Layout& layout, int row);
static int row_from_line(const Layout& layout, int line);
static void handle_mouse(CodeView& view, Document& document, const Layout& layout,
                         CodeViewResult& result);
static void handle_keyboard(CodeView& view, Document& document, const Layout& layout,
                            const CodeViewInput& input);
static bool handle_completion_keys(CodeView& view, Document& document);
static void type_text(CodeView& view, Document& document, const CodeViewInput& input);
static void insert_newline(CodeView& view, Document& document);
static void indent_lines(CodeView& view, Document& document, bool is_outward);
static void erase(CodeView& view, Document& document, int direction, bool is_word);
static void move_cursor(CodeView& view, Document& document, int offset, bool is_selecting);
static void move_rows(CodeView& view, Document& document, const Layout& layout, int rows,
                      bool is_selecting);
static void edit(CodeView& view, Document& document, int start, int end, std::string_view text,
                 bool is_typing);
static void after_edit(CodeView& view, Document& document);
static void update_completion(CodeView& view, Document& document, const CodeViewInput& input,
                              bool is_forced);
static void accept_completion(CodeView& view, Document& document, int item);
static void update_hint(CodeView& view, Document& document, const CodeViewInput& input);
static void scroll(CodeView& view, Document& document, const Layout& layout);
static void draw_lines(CodeView& view, Document& document, const Layout& layout,
                       const CodeViewInput& input, bool is_focused);
static void draw_map(CodeView& view, Document& document, const Layout& layout,
                     const CodeViewInput& input, ImVec2 min, ImVec2 max);
static void update_map(CodeView& view, Document& document, const Layout& layout, int first_row,
                       int row_count, float scale);
static void find_brackets(const Document& document, int cursor, int& bracket, int& pair);
static size_t first_fold_at(const Document& document, int line);
static void draw_code(ImDrawList* draw, const Layout& layout, std::string_view line, ImVec2 origin,
                      const std::vector<Token>& tokens, const SymbolIndex& index, int own_file,
                      bool is_code);
static void draw_run(ImDrawList* draw, const Layout& layout, std::string_view line, int start,
                     int end, int& byte, int& column, ImVec2 origin, ImU32 color);
static void draw_range(ImDrawList* draw, const Layout& layout, std::string_view line,
                       ImVec2 origin, int start, int end, bool has_newline, ImU32 color);
static void draw_squiggle(ImDrawList* draw, float x, float end_x, float y, float scale,
                          ImU32 color);
static ImU32 token_color(std::string_view line, const std::vector<Token>& tokens, size_t i,
                         const SymbolIndex& index, int own_file);
static void draw_completion(CodeView& view, Document& document, const Layout& layout);
static void draw_hint(const CodeView& view, const Document& document, const Layout& layout);
static ImVec2 screen_position(const CodeView& view, const Document& document, const Layout& layout,
                              int offset);
static int offset_at(const CodeView& view, const Document& document, const Layout& layout,
                     ImVec2 point);
static int byte_length(std::string_view text, int byte);
static int decode(std::string_view text, int byte, int len);
static int char_columns(std::string_view text, int byte, int len, int column);
static int plain_end(std::string_view text, int byte, int end);
static int column_at(std::string_view line, int byte);
static int byte_at(std::string_view line, int column, bool is_nearest);
static int next_offset(const Document& document, int offset);
static int previous_offset(const Document& document, int offset);
static int word_boundary(const Document& document, int offset, int direction);
static void word_around(const Document& document, int offset, int& start, int& end);
static int char_class(char c);
static std::string line_indent(const Document& document, int line, int max_len);
static int matching_open_brace(const Document& document, int offset);
static bool include_at(const Document& document, int offset, std::string& include);

CodeViewResult code_view_draw(CodeView& view, Document& document, const CodeViewInput& input)
{
    CodeViewResult result;
    code_view_follow(view, document);

    ImGui::PushFont(input.font, input.font_size);
    Layout layout;
    float scrollbar = input.is_map_shown ? floorf(MAP_WIDTH * ImGui::GetStyle().FontScaleDpi)
                                         : ImGui::GetStyle().ScrollbarSize;
    ImVec2 region = ImGui::GetContentRegionAvail();
    ImVec2 size(std::max(region.x - scrollbar, 1.0f), std::max(region.y, 1.0f));
    make_layout(layout, document, input, size);

    bool is_focus_new = view.is_focus_wanted;
    if (view.is_focus_wanted)
    {
        ImGui::SetWindowFocus();
        view.is_focus_wanted = false;
    }
    ImGui::InvisibleButton("##code", size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    handle_mouse(view, document, layout, result);
    result.is_focused = ImGui::IsWindowFocused();
    // The key that brought the focus here (Escape or Enter somewhere else) isn't meant for this
    if (result.is_focused && !input.is_keyboard_blocked && !is_focus_new)
    {
        // Ask Windows to send text here, and to open its input window at the cursor
        ImGuiContext* context = ImGui::GetCurrentContext();
        ImVec2 position = screen_position(view, document, layout, view.cursor);
        context->PlatformImeData.WantVisible = true;
        context->PlatformImeData.WantTextInput = true;
        context->PlatformImeData.InputPos = position;
        context->PlatformImeData.InputLineHeight = layout.line_height;
        context->PlatformImeData.ViewportId = ImGui::GetWindowViewport()->ID;
        handle_keyboard(view, document, layout, input);
    }
    if (!result.is_focused)
    {
        view.hint.is_open = false;
    }

    // A very long line is read many times below: keep it in one piece, so nothing copies it
    int line = text_buffer_line_of(document.buffer, view.cursor);
    int line_end = text_buffer_line_end(document.buffer, line);
    if (line_end - text_buffer_line_start(document.buffer, line) > MAX_LEXED_LINE)
    {
        text_buffer_move_gap(document.buffer, line_end);
    }

    // Folds and lines may have changed above
    make_layout(layout, document, input, size);
    scroll(view, document, layout);
    draw_lines(view, document, layout, input, result.is_focused);

    ImRect bar(ImVec2(layout.max.x, layout.min.y), ImVec2(layout.max.x + scrollbar, layout.max.y));
    if (input.is_map_shown)
    {
        draw_map(view, document, layout, input, bar.Min, bar.Max);
    }
    else
    {
        ImS64 content = (ImS64)((double)layout.row_count * layout.line_height + size.y / 2.0f);
        ImGui::ScrollbarEx(bar, ImGui::GetCurrentWindow()->GetID("##scrollbar"), ImGuiAxis_Y,
                           &view.scroll_y, (ImS64)size.y, std::max(content, (ImS64)size.y));
    }

    if (view.hint.is_open && !view.completion.is_open)
    {
        draw_hint(view, document, layout);
    }
    if (view.completion.is_open)
    {
        draw_completion(view, document, layout);
    }
    ImGui::PopFont();
    return result;
}

void code_view_follow(CodeView& view, const Document& document)
{
    for (; view.changes_seen < document.buffer.changes.size(); view.changes_seen++)
    {
        const TextChange& change = document.buffer.changes[view.changes_seen];
        int* offsets[] = { &view.cursor, &view.anchor };
        for (int* offset : offsets)
        {
            if (*offset >= change.position + change.removed)
            {
                *offset += change.inserted - change.removed;
            }
            else
            {
                *offset = std::min(*offset, change.position);
            }
        }
    }
    int size = text_buffer_size(document.buffer);
    view.cursor = std::clamp(view.cursor, 0, size);
    view.anchor = std::clamp(view.anchor, 0, size);
}

void code_view_go_to(CodeView& view, Document& document, int offset)
{
    code_view_select(view, document, offset, offset);
}

void code_view_go_to_line(CodeView& view, Document& document, int line, int column)
{
    line = std::clamp(line, 0, text_buffer_line_count(document.buffer) - 1);
    int start = text_buffer_line_start(document.buffer, line);
    int end = text_buffer_line_end(document.buffer, line);
    code_view_go_to(view, document, std::min(start + std::max(column, 0), end));
}

void code_view_select(CodeView& view, Document& document, int start, int end)
{
    int size = text_buffer_size(document.buffer);
    view.anchor = std::clamp(start, 0, size);
    view.cursor = std::clamp(end, 0, size);
    view.changes_seen = document.buffer.changes.size();
    view.wanted_column = -1;
    view.is_reveal_wanted = true;
    view.is_reveal_centered = true;
    view.is_focus_wanted = true;
    view.completion.is_open = false;
    view.hint.is_open = false;
    view.last_input_time = ImGui::GetTime();
    document_reveal_line(document, text_buffer_line_of(document.buffer, view.cursor));
}

std::string code_view_selection(const CodeView& view, const Document& document)
{
    return text_buffer_range(document.buffer, std::min(view.cursor, view.anchor),
                             std::max(view.cursor, view.anchor));
}

void code_view_undo(CodeView& view, Document& document)
{
    int position = view.cursor;
    if (text_buffer_undo(document.buffer, position))
    {
        view.cursor = position;
        view.anchor = position;
        after_edit(view, document);
    }
    view.completion.is_open = false;
}

void code_view_redo(CodeView& view, Document& document)
{
    int position = view.cursor;
    if (text_buffer_redo(document.buffer, position))
    {
        view.cursor = position;
        view.anchor = position;
        after_edit(view, document);
    }
    view.completion.is_open = false;
}

void code_view_cut(CodeView& view, Document& document)
{
    code_view_copy(view, document);
    int start = std::min(view.cursor, view.anchor);
    int end = std::max(view.cursor, view.anchor);
    if (start == end)
    {
        int line = text_buffer_line_of(document.buffer, view.cursor);
        start = text_buffer_line_start(document.buffer, line);
        end = std::min(text_buffer_line_end(document.buffer, line) + 1,
                       text_buffer_size(document.buffer));
    }
    edit(view, document, start, end, "", false);
}

void code_view_copy(const CodeView& view, const Document& document)
{
    std::string text = code_view_selection(view, document);
    if (text.empty())
    {
        // Nothing selected: the whole line, as in Visual Studio
        int line = text_buffer_line_of(document.buffer, view.cursor);
        text = text_buffer_range(document.buffer, text_buffer_line_start(document.buffer, line),
                                 text_buffer_line_end(document.buffer, line));
        text += '\n';
    }
    ImGui::SetClipboardText(text.c_str());
}

void code_view_paste(CodeView& view, Document& document)
{
    const char* clipboard = ImGui::GetClipboardText();
    if (clipboard == nullptr || clipboard[0] == '\0')
    {
        return;
    }
    std::string text;
    for (const char* c = clipboard; *c != '\0'; c++)
    {
        if (*c != '\r')
        {
            text += *c;
        }
        else if (c[1] != '\n')
        {
            text += '\n';
        }
    }
    edit(view, document, std::min(view.cursor, view.anchor), std::max(view.cursor, view.anchor),
         text, false);
}

void code_view_select_all(CodeView& view, const Document& document)
{
    view.anchor = 0;
    view.cursor = text_buffer_size(document.buffer);
}

void code_view_replace(CodeView& view, Document& document, int start, int end,
                       std::string_view text)
{
    edit(view, document, start, end, text, false);
}

int code_view_column(const Document& document, int offset)
{
    std::string scratch;
    int line = text_buffer_line_of(document.buffer, offset);
    return column_at(text_buffer_line(document.buffer, line, scratch),
                     offset - text_buffer_line_start(document.buffer, line));
}

// -------------------------------------------------------------------------
// Layout
// -------------------------------------------------------------------------

static void make_layout(Layout& layout, Document& document, const CodeViewInput& input,
                        ImVec2 size)
{
    if (layout.font == nullptr)
    {
        layout.min = ImGui::GetCursorScreenPos();
        layout.max = ImVec2(layout.min.x + size.x, layout.min.y + size.y);
    }
    layout.font = input.font;
    layout.font_size = ImGui::GetFontSize();
    layout.char_width = ImGui::GetFontBaked()->GetCharAdvance('0');
    layout.line_height = ceilf(layout.font_size * LINE_SPACING);
    int digits = 1;
    for (int count = text_buffer_line_count(document.buffer); count >= 10; count /= 10)
    {
        digits++;
    }
    digits = std::max(digits, MIN_NUMBER_DIGITS);
    layout.gutter_right = layout.min.x + floorf(((float)digits + GUTTER_GAP) * layout.char_width);
    layout.text_x = floorf(layout.gutter_right + FOLD_WIDTH * layout.char_width);
    layout.hidden = &document_hidden(document);
    layout.row_count = text_buffer_line_count(document.buffer);
    if (!layout.hidden->empty())
    {
        const HiddenLines& last = layout.hidden->back();
        layout.row_count -= last.count_before + last.last - last.first + 1;
    }
}

static int line_from_row(const Layout& layout, int row)
{
    // The last fold whose first hidden row is at or before this one
    const std::vector<HiddenLines>& hidden = *layout.hidden;
    int first = 0;
    int last = (int)hidden.size();
    while (first < last)
    {
        int middle = (first + last) / 2;
        const HiddenLines& lines = hidden[(size_t)middle];
        if (lines.first - lines.count_before <= row)
        {
            first = middle + 1;
        }
        else
        {
            last = middle;
        }
    }
    if (first == 0)
    {
        return row;
    }
    const HiddenLines& lines = hidden[(size_t)first - 1];
    return row + lines.count_before + lines.last - lines.first + 1;
}

static int row_from_line(const Layout& layout, int line)
{
    return line - hidden_before(layout, line);
}

// How many lines are hidden before or at a line.
static int hidden_before(const Layout& layout, int line)
{
    const std::vector<HiddenLines>& hidden = *layout.hidden;
    int first = 0;
    int last = (int)hidden.size();
    while (first < last)
    {
        int middle = (first + last) / 2;
        if (hidden[(size_t)middle].first <= line)
        {
            first = middle + 1;
        }
        else
        {
            last = middle;
        }
    }
    if (first == 0)
    {
        return 0;
    }
    const HiddenLines& lines = hidden[(size_t)first - 1];
    return lines.count_before + std::min(line, lines.last) - lines.first + 1;
}

static ImVec2 screen_position(const CodeView& view, const Document& document, const Layout& layout,
                              int offset)
{
    std::string scratch;
    int line = text_buffer_line_of(document.buffer, offset);
    int column = column_at(text_buffer_line(document.buffer, line, scratch),
                           offset - text_buffer_line_start(document.buffer, line));
    double y = (double)row_from_line(layout, line) * layout.line_height - (double)view.scroll_y;
    return ImVec2(layout.text_x + (float)column * layout.char_width - view.scroll_x,
                  layout.min.y + (float)y);
}

static int offset_at(const CodeView& view, const Document& document, const Layout& layout,
                     ImVec2 point)
{
    int row = (int)floor(((double)(point.y - layout.min.y) + (double)view.scroll_y) /
                         layout.line_height);
    row = std::clamp(row, 0, layout.row_count - 1);
    int line = std::min(line_from_row(layout, row), text_buffer_line_count(document.buffer) - 1);
    float column = (point.x - layout.text_x + view.scroll_x) / layout.char_width;
    std::string scratch;
    std::string_view text = text_buffer_line(document.buffer, line, scratch);
    return text_buffer_line_start(document.buffer, line) +
           byte_at(text, (int)floorf(std::max(column, 0.0f) + 0.5f), true);
}

// Bring the cursor into view if asked, and keep the scroll position inside the text.
static void scroll(CodeView& view, Document& document, const Layout& layout)
{
    float height = layout.max.y - layout.min.y;
    if (view.is_reveal_wanted)
    {
        int line = text_buffer_line_of(document.buffer, view.cursor);
        double y = (double)row_from_line(layout, line) * layout.line_height;
        double margin = std::min((double)REVEAL_MARGIN * layout.line_height,
                                 (double)(height - layout.line_height) / 2.0);
        margin = std::max(margin, 0.0);
        double top = y - margin;
        double bottom = y + layout.line_height + margin - height;
        bool is_visible = (double)view.scroll_y <= top && (double)view.scroll_y >= bottom;
        if (!is_visible && view.is_reveal_centered)
        {
            view.scroll_y = (ImS64)(y - height / 3.0);
        }
        else if (!is_visible)
        {
            view.scroll_y = (ImS64)((double)view.scroll_y > top ? top : bottom);
        }

        float x = (float)code_view_column(document, view.cursor) * layout.char_width;
        float width = layout.max.x - layout.text_x;
        float side = (float)REVEAL_COLUMNS * layout.char_width;
        if (x < view.scroll_x)
        {
            view.scroll_x = x > width - side ? x - side : 0.0f;
        }
        else if (x > view.scroll_x + width - side)
        {
            view.scroll_x = x - width + side;
        }
        view.is_reveal_wanted = false;
        view.is_reveal_centered = false;
    }

    double content = (double)layout.row_count * layout.line_height + height / 2.0;
    ImS64 furthest = (ImS64)std::max(content - height, 0.0);
    view.scroll_y = std::clamp(view.scroll_y, (ImS64)0, furthest);
    view.scroll_x = floorf(std::max(view.scroll_x, 0.0f));
}

// -------------------------------------------------------------------------
// Input
// -------------------------------------------------------------------------

static void handle_mouse(CodeView& view, Document& document, const Layout& layout,
                         CodeViewResult& result)
{
    const ImGuiIO& io = ImGui::GetIO();
    bool is_hovered = ImGui::IsItemHovered();
    bool is_over_text = is_hovered && io.MousePos.x >= layout.gutter_right;
    if (is_hovered && io.MouseWheel != 0.0f)
    {
        if (io.KeyShift)
        {
            view.scroll_x -= io.MouseWheel * WHEEL_LINES * layout.char_width * 2.0f;
        }
        else
        {
            view.scroll_y -= (ImS64)(io.MouseWheel * WHEEL_LINES * layout.line_height);
        }
        view.completion.is_open = false;
        view.hint.is_open = false;
    }
    if (is_hovered && io.MouseWheelH != 0.0f)
    {
        view.scroll_x -= io.MouseWheelH * WHEEL_LINES * layout.char_width * 2.0f;
    }
    if (is_over_text)
    {
        ImGui::SetMouseCursor(io.KeyCtrl ? ImGuiMouseCursor_Hand : ImGuiMouseCursor_TextInput);
    }

    if (is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        int offset = offset_at(view, document, layout, io.MousePos);
        view.completion.is_open = false;
        view.hint.is_open = false;
        view.last_input_time = ImGui::GetTime();
        if (io.MousePos.x >= layout.gutter_right && io.MousePos.x < layout.text_x)
        {
            int line = text_buffer_line_of(document.buffer, offset);
            document_toggle_fold(document, line);
            return;
        }
        if (io.KeyCtrl)
        {
            int start = 0;
            int end = 0;
            word_around(document, offset, start, end);
            result.is_include_wanted = include_at(document, offset, result.include);
            result.is_definition_wanted = !result.is_include_wanted && end > start;
            result.definition_offset = end;
            view.cursor = offset;
            view.anchor = offset;
            return;
        }

        view.select_unit = 1 + (io.MouseClickedCount[0] - 1) % 3;
        bool is_gutter = io.MousePos.x < layout.gutter_right;
        view.select_unit = is_gutter ? 3 : view.select_unit;
        view.select_start = io.KeyShift ? view.anchor : offset;
        view.select_end = view.select_start;
        if (view.select_unit == 2)
        {
            word_around(document, offset, view.select_start, view.select_end);
        }
        view.is_selecting = true;
    }

    if (view.is_selecting && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        view.is_selecting = false;
    }
    if (view.is_selecting)
    {
        int offset = offset_at(view, document, layout, io.MousePos);
        int start = offset;
        int end = offset;
        if (view.select_unit == 2)
        {
            word_around(document, offset, start, end);
        }
        else if (view.select_unit == 3)
        {
            int size = text_buffer_size(document.buffer);
            int line = text_buffer_line_of(document.buffer, offset);
            start = text_buffer_line_start(document.buffer, line);
            end = std::min(text_buffer_line_end(document.buffer, line) + 1, size);
            line = text_buffer_line_of(document.buffer, view.select_start);
            view.select_start = text_buffer_line_start(document.buffer, line);
            view.select_end = std::min(text_buffer_line_end(document.buffer, line) + 1, size);
        }
        bool is_backward = start < view.select_start;
        view.anchor = is_backward ? view.select_end : view.select_start;
        view.cursor = is_backward ? start : std::max(end, view.select_end);
        view.wanted_column = -1;

        // Past the edge: scroll along, faster the further out
        float over = io.MousePos.y < layout.min.y   ? io.MousePos.y - layout.min.y
                     : io.MousePos.y > layout.max.y ? io.MousePos.y - layout.max.y
                                                    : 0.0f;
        view.scroll_y += (ImS64)(over * 0.5f);
    }

    if (is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
    {
        int offset = offset_at(view, document, layout, io.MousePos);
        bool is_in_selection = offset >= std::min(view.cursor, view.anchor) &&
                               offset <= std::max(view.cursor, view.anchor) &&
                               view.cursor != view.anchor;
        if (!is_in_selection)
        {
            view.cursor = offset;
            view.anchor = offset;
        }
    }
    if (ImGui::BeginPopupContextItem("##code menu"))
    {
        ImGui::PushFont(ImGui::GetIO().FontDefault, INTERFACE_FONT_SIZE);
        if (ImGui::MenuItem("Go to definition", "Ctrl+click"))
        {
            int start = 0;
            word_around(document, view.cursor, start, result.definition_offset);
            result.is_definition_wanted = result.definition_offset > start;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Cut", "Ctrl+X"))
        {
            code_view_cut(view, document);
        }
        if (ImGui::MenuItem("Copy", "Ctrl+C"))
        {
            code_view_copy(view, document);
        }
        if (ImGui::MenuItem("Paste", "Ctrl+V"))
        {
            code_view_paste(view, document);
        }
        ImGui::PopFont();
        ImGui::EndPopup();
    }
}

static bool is_pressed(ImGuiKey key)
{
    return ImGui::IsKeyPressed(key, true);
}

static void handle_keyboard(CodeView& view, Document& document, const Layout& layout,
                            const CodeViewInput& input)
{
    const ImGuiIO& io = ImGui::GetIO();
    bool is_ctrl = io.KeyCtrl && !io.KeyAlt; // Ctrl+Alt is AltGr, which types letters
    bool is_shift = io.KeyShift;
    if (io.KeyAlt && !io.KeyCtrl)
    {
        return;
    }
    if (handle_completion_keys(view, document))
    {
        return;
    }

    int size = text_buffer_size(document.buffer);
    int page = std::max((int)((layout.max.y - layout.min.y) / layout.line_height) - 2, 1);
    int start = std::min(view.cursor, view.anchor);
    int end = std::max(view.cursor, view.anchor);
    int line = text_buffer_line_of(document.buffer, view.cursor);
    bool is_moved = true;

    if (is_pressed(ImGuiKey_LeftArrow))
    {
        int to = is_ctrl                     ? word_boundary(document, view.cursor, -1)
                 : start != end && !is_shift ? start
                                             : previous_offset(document, view.cursor);
        move_cursor(view, document, to, is_shift);
    }
    else if (is_pressed(ImGuiKey_RightArrow))
    {
        int to = is_ctrl                     ? word_boundary(document, view.cursor, 1)
                 : start != end && !is_shift ? end
                                             : next_offset(document, view.cursor);
        move_cursor(view, document, to, is_shift);
    }
    else if (is_pressed(ImGuiKey_UpArrow))
    {
        if (is_ctrl)
        {
            view.scroll_y -= (ImS64)layout.line_height;
        }
        else
        {
            move_rows(view, document, layout, -1, is_shift);
        }
    }
    else if (is_pressed(ImGuiKey_DownArrow))
    {
        if (is_ctrl)
        {
            view.scroll_y += (ImS64)layout.line_height;
        }
        else
        {
            move_rows(view, document, layout, 1, is_shift);
        }
    }
    else if (is_pressed(ImGuiKey_PageUp))
    {
        move_rows(view, document, layout, -page, is_shift);
    }
    else if (is_pressed(ImGuiKey_PageDown))
    {
        move_rows(view, document, layout, page, is_shift);
    }
    else if (is_pressed(ImGuiKey_Home))
    {
        // To the first letter, and from there to the edge
        int line_start = text_buffer_line_start(document.buffer, line);
        int indent = (int)line_indent(document, line, INT32_MAX).size();
        int to = view.cursor == line_start + indent ? line_start : line_start + indent;
        move_cursor(view, document, is_ctrl ? 0 : to, is_shift);
    }
    else if (is_pressed(ImGuiKey_End))
    {
        move_cursor(view, document, is_ctrl ? size : text_buffer_line_end(document.buffer, line),
                    is_shift);
    }
    else if (is_ctrl && is_pressed(ImGuiKey_A))
    {
        code_view_select_all(view, document);
    }
    else if (is_ctrl && is_pressed(ImGuiKey_C))
    {
        code_view_copy(view, document);
    }
    else if (is_ctrl && is_pressed(ImGuiKey_X))
    {
        code_view_cut(view, document);
    }
    else if (is_ctrl && !(is_shift && document.is_markdown) && is_pressed(ImGuiKey_V))
    {
        code_view_paste(view, document);
    }
    else if (is_ctrl && is_pressed(ImGuiKey_Z))
    {
        is_shift ? code_view_redo(view, document) : code_view_undo(view, document);
    }
    else if (is_ctrl && is_pressed(ImGuiKey_Y))
    {
        code_view_redo(view, document);
    }
    else if (is_ctrl && is_pressed(ImGuiKey_Space))
    {
        update_completion(view, document, input, true);
    }
    else if (is_pressed(ImGuiKey_Escape))
    {
        view.hint.is_open = false;
        view.anchor = view.cursor;
    }
    else
    {
        is_moved = false;
    }
    if (is_moved)
    {
        view.last_input_time = ImGui::GetTime();
        if (view.hint.is_open)
        {
            update_hint(view, document, input);
        }
        return;
    }

    // Keys that edit
    bool is_edited = true;
    if (is_pressed(ImGuiKey_Backspace))
    {
        erase(view, document, -1, is_ctrl);
        if (view.completion.is_open)
        {
            update_completion(view, document, input, false);
        }
    }
    else if (is_pressed(ImGuiKey_Delete))
    {
        if (is_shift)
        {
            code_view_cut(view, document);
        }
        else
        {
            erase(view, document, 1, is_ctrl);
        }
    }
    else if (!is_ctrl && (is_pressed(ImGuiKey_Enter) || is_pressed(ImGuiKey_KeypadEnter)))
    {
        insert_newline(view, document);
    }
    else if (!is_ctrl && is_pressed(ImGuiKey_Tab))
    {
        bool is_many_lines = text_buffer_line_of(document.buffer, start) !=
                             text_buffer_line_of(document.buffer, end);
        if (is_shift || is_many_lines)
        {
            indent_lines(view, document, is_shift);
        }
        else if (document.indent == "\t")
        {
            edit(view, document, start, end, "\t", true);
        }
        else
        {
            // Spaces to the next stop
            int width = (int)document.indent.size();
            int column = code_view_column(document, start);
            edit(view, document, start, end, std::string((size_t)(width - column % width), ' '),
                 true);
        }
    }
    else if (!is_ctrl && io.InputQueueCharacters.Size > 0)
    {
        type_text(view, document, input);
        return;
    }
    else
    {
        is_edited = false;
    }
    if (is_edited)
    {
        view.last_input_time = ImGui::GetTime();
        if (view.hint.is_open)
        {
            update_hint(view, document, input);
        }
    }
}

// Keys for the open list of suggestions. Returns true if it used one.
static bool handle_completion_keys(CodeView& view, Document& document)
{
    Completion& completion = view.completion;
    if (!completion.is_open)
    {
        return false;
    }
    int count = (int)completion.items.size();
    if (is_pressed(ImGuiKey_UpArrow))
    {
        completion.selected = (completion.selected + count - 1) % count;
        return true;
    }
    if (is_pressed(ImGuiKey_DownArrow))
    {
        completion.selected = (completion.selected + 1) % count;
        return true;
    }
    if (is_pressed(ImGuiKey_Escape))
    {
        completion.is_open = false;
        return true;
    }
    if (is_pressed(ImGuiKey_Tab) || is_pressed(ImGuiKey_Enter) || is_pressed(ImGuiKey_KeypadEnter))
    {
        std::string typed = text_buffer_range(document.buffer, completion.replace_start,
                                              std::max(view.cursor, completion.replace_start));
        completion.is_open = false;
        if (typed == completion.items[(size_t)completion.selected].text)
        {
            return false; // already typed in full: the key does what it always does
        }
        accept_completion(view, document, completion.selected);
        return true;
    }
    bool is_leaving = is_pressed(ImGuiKey_LeftArrow) || is_pressed(ImGuiKey_RightArrow) ||
                      is_pressed(ImGuiKey_Home) || is_pressed(ImGuiKey_End) ||
                      is_pressed(ImGuiKey_PageUp) || is_pressed(ImGuiKey_PageDown);
    if (is_leaving)
    {
        completion.is_open = false;
    }
    return false;
}

static void type_text(CodeView& view, Document& document, const CodeViewInput& input)
{
    std::string text;
    for (ImWchar c : ImGui::GetIO().InputQueueCharacters)
    {
        char utf8[5] = {};
        if (c >= 32 && c != 127)
        {
            ImTextCharToUtf8(utf8, c);
            text += utf8;
        }
    }
    if (text.empty())
    {
        return;
    }
    view.last_input_time = ImGui::GetTime();

    int start = std::min(view.cursor, view.anchor);
    int end = std::max(view.cursor, view.anchor);
    int line = text_buffer_line_of(document.buffer, start);
    int line_start = text_buffer_line_start(document.buffer, line);
    bool is_line_blank = (int)line_indent(document, line, INT32_MAX).size() >= start - line_start;
    if (text == "}" && is_line_blank && start == end)
    {
        // A '}' alone on its line goes below its '{'
        int open = matching_open_brace(document, start);
        if (open >= 0)
        {
            int open_line = text_buffer_line_of(document.buffer, open);
            edit(view, document, line_start, start,
                 line_indent(document, open_line, INT32_MAX) + "}", false);
            view.completion.is_open = false;
            return;
        }
    }
    edit(view, document, start, end, text, true);

    char last = text.back();
    if (last == '(' || last == ',')
    {
        update_hint(view, document, input);
    }
    else if (view.hint.is_open)
    {
        update_hint(view, document, input);
    }
    bool is_member = last == '.' || (view.cursor >= 2 && (last == '>' || last == ':') &&
                                     text_buffer_at(document.buffer, view.cursor - 2) ==
                                         (last == '>' ? '-' : ':'));
    if (lexer_is_name(last) || is_member)
    {
        update_completion(view, document, input, is_member);
    }
    else
    {
        view.completion.is_open = false;
    }
}

static void insert_newline(CodeView& view, Document& document)
{
    int start = std::min(view.cursor, view.anchor);
    int end = std::max(view.cursor, view.anchor);
    int line = text_buffer_line_of(document.buffer, start);
    int column = start - text_buffer_line_start(document.buffer, line);
    std::string indent = line_indent(document, line, column);
    std::string text = "\n" + indent;
    int before = start - 1;
    while (before >= 0 && (text_buffer_at(document.buffer, before) == ' ' ||
                           text_buffer_at(document.buffer, before) == '\t'))
    {
        before--;
    }
    bool is_after_open = before >= 0 && text_buffer_at(document.buffer, before) == '{';
    bool is_before_close =
        end < text_buffer_size(document.buffer) && text_buffer_at(document.buffer, end) == '}';
    if (is_after_open)
    {
        text += document.indent;
    }
    int cursor = start + (int)text.size();
    if (is_after_open && is_before_close)
    {
        text += "\n" + indent;
    }
    edit(view, document, start, end, text, false);
    view.cursor = cursor;
    view.anchor = cursor;
}

static void indent_lines(CodeView& view, Document& document, bool is_outward)
{
    int first = text_buffer_line_of(document.buffer, std::min(view.cursor, view.anchor));
    int end = std::max(view.cursor, view.anchor);
    int last = text_buffer_line_of(document.buffer, end);
    if (last > first && end == text_buffer_line_start(document.buffer, last))
    {
        last--; // the selection ends before this line's first letter
    }

    // As one edit, so a thousand lines are as quick as one
    int start_offset = text_buffer_line_start(document.buffer, first);
    int end_offset = text_buffer_line_end(document.buffer, last);
    std::string text;
    std::string scratch;
    int width = document.indent == "\t" ? TAB_WIDTH : (int)document.indent.size();
    for (int line = first; line <= last; line++)
    {
        std::string_view content = text_buffer_line(document.buffer, line, scratch);
        text += line > first ? "\n" : "";
        if (!is_outward)
        {
            text += content.empty() ? "" : document.indent;
        }
        else if (!content.empty() && content[0] == '\t')
        {
            content.remove_prefix(1);
        }
        else
        {
            size_t spaces = std::min(content.find_first_not_of(' '), content.size());
            content.remove_prefix(std::min(spaces, (size_t)width));
        }
        text += content;
    }
    if (text == text_buffer_range(document.buffer, start_offset, end_offset))
    {
        return;
    }
    bool has_selection = view.cursor != view.anchor;
    int from_end = end_offset - view.cursor;
    edit(view, document, start_offset, end_offset, text, false);
    int new_end = start_offset + (int)text.size();
    view.anchor = has_selection ? start_offset : std::max(start_offset, new_end - from_end);
    view.cursor = has_selection ? new_end : view.anchor;
}

static void erase(CodeView& view, Document& document, int direction, bool is_word)
{
    int start = std::min(view.cursor, view.anchor);
    int end = std::max(view.cursor, view.anchor);
    bool has_selection = start != end;
    if (!has_selection && direction < 0)
    {
        start = is_word ? word_boundary(document, end, -1) : previous_offset(document, end);

        // Between spaces at the start of a line, a whole step of indent
        int line = text_buffer_line_of(document.buffer, end);
        int column = end - text_buffer_line_start(document.buffer, line);
        int width = (int)document.indent.size();
        bool is_in_indent =
            column > 0 && document.indent != "\t" &&
            line_indent(document, line, column) == std::string((size_t)column, ' ');
        if (!is_word && is_in_indent)
        {
            start = end - ((column - 1) % width + 1);
        }
    }
    else if (!has_selection)
    {
        end = is_word ? word_boundary(document, start, 1) : next_offset(document, start);
    }
    if (start != end)
    {
        edit(view, document, start, end, "", !has_selection);
    }
}

static void move_cursor(CodeView& view, Document& document, int offset, bool is_selecting)
{
    view.cursor = offset;
    if (!is_selecting)
    {
        view.anchor = offset;
    }
    view.wanted_column = -1;
    view.is_reveal_wanted = true;
    document_reveal_line(document, text_buffer_line_of(document.buffer, offset));
}

static void move_rows(CodeView& view, Document& document, const Layout& layout, int rows,
                      bool is_selecting)
{
    int column =
        view.wanted_column >= 0 ? view.wanted_column : code_view_column(document, view.cursor);
    int line = text_buffer_line_of(document.buffer, view.cursor);
    int row = std::clamp(row_from_line(layout, line) + rows, 0, layout.row_count - 1);
    if (rows != 1 && rows != -1)
    {
        view.scroll_y += (ImS64)((double)rows * layout.line_height); // pages keep their place
    }
    int to = line_from_row(layout, row);
    std::string scratch;
    int byte = byte_at(text_buffer_line(document.buffer, to, scratch), column, false);
    move_cursor(view, document, text_buffer_line_start(document.buffer, to) + byte, is_selecting);
    view.wanted_column = column;
}

static void edit(CodeView& view, Document& document, int start, int end, std::string_view text,
                 bool is_typing)
{
    text_buffer_replace(document.buffer, start, end, text, is_typing);
    view.cursor = start + (int)text.size();
    view.anchor = view.cursor;
    after_edit(view, document);
}

static void after_edit(CodeView& view, Document& document)
{
    document_update(document);
    view.changes_seen = document.buffer.changes.size();
    view.wanted_column = -1;
    view.is_reveal_wanted = true;
    document_reveal_line(document, text_buffer_line_of(document.buffer, view.cursor));
}

// -------------------------------------------------------------------------
// Suggestions
// -------------------------------------------------------------------------

static void update_completion(CodeView& view, Document& document, const CodeViewInput& input,
                              bool is_forced)
{
    Completion& completion = view.completion;
    bool was_open = completion.is_open;
    completion.is_open = false;
    if (!document.is_code)
    {
        return;
    }
    CodeContext context = { input.index, &document.buffer, document.edited, view.cursor,
                            document.path };
    resolver_complete(context, completion.items, completion.replace_start);
    int typed = view.cursor - completion.replace_start;
    char before = completion.replace_start > 0
                      ? text_buffer_at(document.buffer, completion.replace_start - 1)
                      : ' ';
    bool is_member = typed > 0 && (before == '.' || before == '>' || before == ':');
    bool is_long_enough = is_forced || was_open || is_member || typed >= MIN_COMPLETION_PREFIX;
    bool is_only_itself =
        completion.items.size() == 1 && (int)completion.items[0].text.size() == typed;
    completion.is_open = is_long_enough && !completion.items.empty() && !is_only_itself;
    completion.selected = 0;
    completion.first_shown = 0;
}

static void accept_completion(CodeView& view, Document& document, int item)
{
    std::string text = view.completion.items[(size_t)item].text;
    edit(view, document, view.completion.replace_start, view.cursor, text, false);
    view.completion.is_open = false;
}

static void update_hint(CodeView& view, Document& document, const CodeViewInput& input)
{
    view.hint.is_open = false;
    if (!document.is_code)
    {
        return;
    }
    CodeContext context = { input.index, &document.buffer, document.edited, view.cursor,
                            document.path };
    view.hint.is_open = resolver_call(context, view.hint.signatures, view.hint.argument);
}

static void draw_completion(CodeView& view, Document& document, const Layout& layout)
{
    Completion& completion = view.completion;
    const ThemeColors& colors = theme_colors();
    int count = (int)completion.items.size();
    int rows = std::min(count, COMPLETION_ROWS);
    completion.first_shown =
        std::clamp(completion.first_shown, completion.selected - rows + 1, completion.selected);

    ImVec2 origin = screen_position(view, document, layout, completion.replace_start);
    float padding = layout.char_width;
    ImVec2 size(COMPLETION_WIDTH * layout.char_width,
                (float)(rows + 1) * layout.line_height + padding * 2.0f);
    ImVec2 position(origin.x - padding, origin.y + layout.line_height);
    ImVec2 screen = ImGui::GetMainViewport()->Size;
    if (position.y + size.y > screen.y)
    {
        position.y = origin.y - size.y; // above the line instead
    }
    position.x = std::max(std::min(position.x, screen.x - size.x), 0.0f);

    ImGui::SetNextWindowPos(position);
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_Tooltip;
    ImGui::Begin("##completion", nullptr, flags);
    ImGui::PopStyleVar();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(position, ImVec2(position.x + size.x, position.y + size.y), colors.panel,
                        ImGui::GetStyle().PopupRounding);
    draw->AddRect(position, ImVec2(position.x + size.x, position.y + size.y), colors.border,
                  ImGui::GetStyle().PopupRounding);

    const ImGuiIO& io = ImGui::GetIO();
    ImRect bounds(position, ImVec2(position.x + size.x, position.y + size.y));
    bool is_hovered = bounds.Contains(io.MousePos);
    float text_offset = floorf((layout.line_height - layout.font_size) / 2.0f);
    for (int i = 0; i < rows; i++)
    {
        int item = completion.first_shown + i;
        const Suggestion& suggestion = completion.items[(size_t)item];
        ImVec2 row(position.x, position.y + padding + (float)i * layout.line_height);
        ImVec2 row_end(row.x + size.x, row.y + layout.line_height);
        bool is_row_hovered = is_hovered && io.MousePos.y >= row.y && io.MousePos.y < row_end.y;
        if (is_row_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        {
            accept_completion(view, document, item);
            view.is_focus_wanted = true;
            break;
        }
        if (item == completion.selected || is_row_hovered)
        {
            draw->AddRectFilled(row, row_end,
                                item == completion.selected ? colors.list_selected
                                                            : colors.row_hover);
        }
        ImU32 color = colors.text;
        switch (suggestion.kind)
        {
            case SymbolKind::NAMESPACE:
                color = colors.name_space;
                break;
            case SymbolKind::STRUCT:
                color = colors.type;
                break;
            case SymbolKind::ENUM:
                color = colors.enum_type;
                break;
            case SymbolKind::TYPEDEF:
                color = colors.type_alias;
                break;
            case SymbolKind::FUNCTION:
                color = colors.function;
                break;
            case SymbolKind::ENUM_MEMBER:
                color = colors.enum_value;
                break;
            case SymbolKind::MACRO:
                color = suggestion.is_keyword ? colors.keyword : colors.macro;
                break;
            case SymbolKind::VARIABLE:
                color = colors.variable;
                break;
            case SymbolKind::MEMBER:
                color = colors.member;
                break;
        }
        draw->PushClipRect(row, ImVec2(row_end.x - padding, row_end.y), true);
        draw->AddText(ImVec2(row.x + padding, row.y + text_offset), color,
                      suggestion.text.c_str());
        draw->PopClipRect();
    }

    // The whole declaration of the selected one
    const Suggestion& selected = completion.items[(size_t)completion.selected];
    float line_y = position.y + padding + (float)rows * layout.line_height;
    draw->AddLine(ImVec2(position.x, line_y), ImVec2(position.x + size.x, line_y), colors.border);
    draw->PushClipRect(position, ImVec2(position.x + size.x - padding, position.y + size.y), true);
    draw->AddText(ImVec2(position.x + padding, line_y + text_offset + padding / 2.0f),
                  colors.text_dim, selected.signature.c_str());
    draw->PopClipRect();
    if (is_hovered && io.MouseWheel != 0.0f)
    {
        completion.selected = std::clamp(completion.selected - (int)io.MouseWheel, 0, count - 1);
    }
    ImGui::End();
}

// The signatures above the line, with the argument being typed in the accent colour.
static void draw_hint(const CodeView& view, const Document& document, const Layout& layout)
{
    const ThemeColors& colors = theme_colors();
    size_t longest = 0;
    for (const std::string& signature : view.hint.signatures)
    {
        longest = std::max(longest, signature.size());
    }
    float padding = layout.char_width;
    ImVec2 origin = screen_position(view, document, layout, view.cursor);
    ImVec2 size((float)longest * layout.char_width + padding * 2.0f,
                (float)view.hint.signatures.size() * layout.line_height + padding);
    ImVec2 position(origin.x, origin.y - size.y - 2.0f);
    if (position.y < layout.min.y)
    {
        position.y = origin.y + layout.line_height + 2.0f;
    }
    float right = ImGui::GetMainViewport()->Size.x;
    position.x = std::max(std::min(position.x, right - size.x), 0.0f);

    ImDrawList* draw = ImGui::GetForegroundDrawList();
    float rounding = ImGui::GetStyle().PopupRounding;
    ImVec2 end(position.x + size.x, position.y + size.y);
    draw->AddRectFilled(position, end, colors.panel, rounding);
    draw->AddRect(position, end, colors.border, rounding);
    float y = position.y + padding / 2.0f + floorf((layout.line_height - layout.font_size) / 2.0f);
    for (const std::string& signature : view.hint.signatures)
    {
        // Where the argument is: between the commas that aren't in brackets
        size_t start = signature.find('(');
        size_t open = start;
        int depth = 0;
        int argument = 0;
        size_t argument_start = open == std::string::npos ? signature.size() : open + 1;
        size_t argument_end = argument_start;
        for (size_t i = argument_start; i < signature.size(); i++)
        {
            char c = signature[i];
            bool is_end = depth == 0 && (c == ',' || c == ')');
            if (is_end && argument == view.hint.argument)
            {
                argument_end = i;
                break;
            }
            if (is_end)
            {
                argument++;
                argument_start = i + 1;
                argument_end = argument_start;
            }
            depth += c == '(' || c == '<' ? 1 : c == ')' || c == '>' ? -1 : 0;
        }
        const char* text = signature.c_str();
        float x = position.x + padding;
        draw->AddText(layout.font, layout.font_size, ImVec2(x, y), colors.text_dim, text,
                      text + argument_start);
        draw->AddText(layout.font, layout.font_size,
                      ImVec2(x + (float)argument_start * layout.char_width, y), colors.accent,
                      text + argument_start, text + argument_end);
        draw->AddText(layout.font, layout.font_size,
                      ImVec2(x + (float)argument_end * layout.char_width, y), colors.text_dim,
                      text + argument_end, text + signature.size());
        y += layout.line_height;
    }
}

// -------------------------------------------------------------------------
// Drawing
// -------------------------------------------------------------------------

static void draw_lines(CodeView& view, Document& document, const Layout& layout,
                       const CodeViewInput& input, bool is_focused)
{
    const ThemeColors& colors = theme_colors();
    const ImGuiIO& io = ImGui::GetIO();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float scale = ImGui::GetStyle().FontScaleDpi;
    draw->PushClipRect(layout.min, layout.max, true);
    draw->AddRectFilled(layout.min, layout.max, colors.code_background);

    int select_start = std::min(view.cursor, view.anchor);
    int select_end = std::max(view.cursor, view.anchor);
    int cursor_line = text_buffer_line_of(document.buffer, view.cursor);
    int line_count = text_buffer_line_count(document.buffer);
    int first_row = (int)((double)view.scroll_y / layout.line_height);
    int last_row =
        (int)(((double)view.scroll_y + layout.max.y - layout.min.y) / layout.line_height);
    last_row = std::min(last_row, layout.row_count - 1);
    float text_offset = floorf((layout.line_height - layout.font_size) / 2.0f);
    size_t fold = first_fold_at(document, line_from_row(layout, first_row));
    std::string scratch;
    std::vector<Token> tokens;
    const Diagnostic* hovered = nullptr;
    int own_file = symbol_index_file(*input.index, document.path);
    int guide_columns = 0; // of the last line with text, for the blank ones after it
    int guide_width = document.indent == "\t" ? TAB_WIDTH : (int)document.indent.size();

    // The name the cursor is on, to mark its other places, and the pair of a bracket beside it
    std::string symbol;
    if (select_start == select_end && is_focused && document.is_code)
    {
        int start = 0;
        int end = 0;
        word_around(document, view.cursor, start, end);
        bool is_name = end > start && lexer_is_name(text_buffer_at(document.buffer, start)) &&
                       end - start < MAX_LEXED_LINE;
        symbol = is_name ? text_buffer_range(document.buffer, start, end) : "";
    }
    int bracket = -1;
    int pair = -1;
    if (is_focused)
    {
        find_brackets(document, view.cursor, bracket, pair);
    }
    bool is_mouse_here = ImGui::IsWindowHovered() && io.MousePos.x >= layout.gutter_right;

    for (int row = first_row; row <= last_row; row++)
    {
        int line = line_from_row(layout, row);
        if (line >= line_count)
        {
            break;
        }
        float y = layout.min.y + (float)((double)row * layout.line_height - (double)view.scroll_y);
        ImVec2 origin(layout.text_x - view.scroll_x, y);
        LexState state =
            document_has_colors(document) ? document_line_state(document, line) : LexState{};
        std::string_view text = text_buffer_line(document.buffer, line, scratch);
        int line_start = text_buffer_line_start(document.buffer, line);
        int line_end = line_start + (int)text.size();

        tokens.clear();
        bool is_plain = !document_has_colors(document) || text.size() > (size_t)MAX_LEXED_LINE;
        if (!is_plain)
        {
            document_lex(document, text, state, tokens);
        }

        // Behind the text
        draw->PushClipRect(ImVec2(layout.text_x - 2.0f, layout.min.y), layout.max, true);
        if (line == cursor_line && select_start == select_end)
        {
            draw->AddRectFilled(ImVec2(layout.text_x - 2.0f, y),
                                ImVec2(layout.max.x, y + layout.line_height), colors.current_line);
        }
        size_t first_letter = text.find_first_not_of(" \t\r");
        if (first_letter != std::string_view::npos)
        {
            // No more than one step deeper than before: the rest is lining things up
            int columns = column_at(text, (int)first_letter);
            guide_columns =
                row == first_row ? columns : std::min(columns, guide_columns + guide_width);
            guide_columns = std::min(guide_columns, MAX_GUIDE_COLUMNS);
        }
        for (int column = guide_width; column < guide_columns; column += guide_width)
        {
            float x = floorf(origin.x + (float)column * layout.char_width) + 0.5f;
            draw->AddLine(ImVec2(x, y), ImVec2(x, y + layout.line_height), colors.indent_line);
        }
        for (const Token& token : tokens)
        {
            if (!symbol.empty() && token.kind == TokenKind::IDENTIFIER &&
                text.substr((size_t)token.start, (size_t)token.len) == symbol)
            {
                draw_range(draw, layout, text, origin, token.start, token.start + token.len, false,
                           colors.symbol_highlight);
            }
        }
        const int brackets[] = { bracket, pair };
        for (int place : brackets)
        {
            if (pair >= 0 && place >= line_start && place < line_end)
            {
                draw_range(draw, layout, text, origin, place - line_start, place - line_start + 1,
                           false, colors.bracket_highlight);
            }
        }
        if (input.matches != nullptr)
        {
            auto match = std::lower_bound(input.matches->begin(), input.matches->end(),
                                          line_start - input.match_len + 1);
            for (; match != input.matches->end() && *match <= line_end; ++match)
            {
                draw_range(draw, layout, text, origin, std::max(*match - line_start, 0),
                           std::min(*match + input.match_len, line_end) - line_start, false,
                           colors.match);
            }
        }
        if (select_start < select_end && select_start <= line_end && select_end > line_start)
        {
            draw_range(draw, layout, text, origin, std::max(select_start, line_start) - line_start,
                       std::min(select_end, line_end) - line_start, select_end > line_end,
                       is_focused || input.matches != nullptr ? colors.selection
                                                              : colors.selection_inactive);
            bool is_match = input.matches != nullptr && select_end <= line_end &&
                            select_end - select_start == input.match_len;
            if (is_match)
            {
                float x = origin.x +
                          (float)column_at(text, select_start - line_start) * layout.char_width;
                float end_x =
                    origin.x + (float)column_at(text, select_end - line_start) * layout.char_width;
                draw->AddRect(ImVec2(x - scale, y), ImVec2(end_x + scale, y + layout.line_height),
                              colors.accent, 0.0f, 0, scale);
            }
        }

        // The text
        draw_code(draw, layout, text, ImVec2(origin.x, origin.y + text_offset), tokens,
                  *input.index, own_file, !is_plain);

        // Selected text, where the theme has a colour for it, goes over the coloured one
        bool is_bright = colors.selection_text != 0 && (is_focused || input.matches != nullptr);
        if (is_bright && select_start < line_end && select_end > line_start &&
            select_start < select_end)
        {
            int from = std::max(select_start, line_start) - line_start;
            int to = std::min(select_end, line_end) - line_start;
            float x = origin.x + (float)column_at(text, from) * layout.char_width;
            float end_x = origin.x + (float)column_at(text, to) * layout.char_width;
            draw->PushClipRect(ImVec2(x, y), ImVec2(end_x, y + layout.line_height), true);
            draw->AddRectFilled(ImVec2(x, y), ImVec2(end_x, y + layout.line_height),
                                colors.selection);
            int byte = 0;
            int column = 0;
            draw_run(draw, layout, text, from, to, byte, column,
                     ImVec2(origin.x, origin.y + text_offset), colors.selection_text);
            draw->PopClipRect();
        }

        for (const Diagnostic& diagnostic : document.diagnostics)
        {
            if (diagnostic.line != line)
            {
                continue;
            }
            size_t letter = text.find_first_not_of(" \t");
            int from = letter == std::string_view::npos ? 0 : (int)letter;
            int to = (int)text.size();
            if (diagnostic.column >= 0 && diagnostic.column < (int)text.size())
            {
                from = diagnostic.column;
                for (const Token& token : tokens)
                {
                    bool is_inside = from >= token.start && from < token.start + token.len;
                    to = is_inside ? token.start + token.len : to;
                }
            }
            float x = origin.x + (float)column_at(text, from) * layout.char_width;
            float end_x = origin.x + (float)column_at(text, to) * layout.char_width;
            end_x = std::max(end_x, x + layout.char_width);
            draw_squiggle(draw, x, end_x, y + layout.line_height - 3.0f * scale, scale,
                          diagnostic.is_error ? colors.error : colors.warning);
            bool is_over = is_mouse_here && io.MousePos.y >= y &&
                           io.MousePos.y < y + layout.line_height && io.MousePos.x < end_x &&
                           io.MousePos.x >= x;
            hovered = is_over ? &diagnostic : hovered;
        }

        // With Ctrl down, a name under the mouse is a link
        bool is_mouse_on_line =
            is_mouse_here && io.MousePos.y >= y && io.MousePos.y < y + layout.line_height;
        if (is_mouse_on_line && io.KeyCtrl && !io.KeyAlt)
        {
            int start = 0;
            int end = 0;
            word_around(document, offset_at(view, document, layout, io.MousePos), start, end);
            if (end > start && lexer_is_name(text_buffer_at(document.buffer, start)))
            {
                float x =
                    origin.x + (float)column_at(text, start - line_start) * layout.char_width;
                float end_x =
                    origin.x + (float)column_at(text, end - line_start) * layout.char_width;
                float line_y = y + layout.line_height - 2.0f * scale;
                draw->AddLine(ImVec2(x, line_y), ImVec2(end_x, line_y), colors.accent, scale);
            }
        }

        // The cursor
        double since = ImGui::GetTime() - view.last_input_time;
        bool is_lit =
            since > BLINK_STOP_SECONDS || fmod(since, BLINK_SECONDS * 2.0) < BLINK_SECONDS;
        if (line == cursor_line && is_focused && is_lit)
        {
            float x =
                origin.x + (float)column_at(text, view.cursor - line_start) * layout.char_width;
            draw->AddRectFilled(
                ImVec2(x - 1.0f, y),
                ImVec2(x - 1.0f + floorf(CURSOR_WIDTH * scale), y + layout.line_height),
                colors.cursor);
        }

        // Folds: an arrow before the line, and dots after a folded one
        while (fold < document.folds.size() && document.folds[fold].first_line < line)
        {
            fold++;
        }
        bool has_fold = fold < document.folds.size() && document.folds[fold].first_line == line;
        if (has_fold && document.folds[fold].is_folded)
        {
            float x =
                origin.x + ((float)column_at(text, (int)text.size()) + 1.0f) * layout.char_width;
            ImVec2 box(x, y + 2.0f * scale);
            ImVec2 box_end(x + 4.0f * layout.char_width, y + layout.line_height - 2.0f * scale);
            draw->AddRect(box, box_end, colors.border, 3.0f * scale);
            draw->AddText(layout.font, layout.font_size,
                          ImVec2(x + layout.char_width / 2.0f, y + text_offset), colors.text_dim,
                          "...");
        }
        draw->PopClipRect();
        if (has_fold)
        {
            float size = layout.char_width * 0.45f;
            ImVec2 center((layout.gutter_right + layout.text_x) / 2.0f,
                          y + layout.line_height / 2.0f);
            bool is_near = ImGui::IsWindowHovered() && io.MousePos.x < layout.text_x;
            ImU32 color =
                document.folds[fold].is_folded || is_near ? colors.text_dim : colors.indent_line;
            if (document.folds[fold].is_folded)
            {
                draw->AddTriangleFilled(ImVec2(center.x - size * 0.6f, center.y - size),
                                        ImVec2(center.x + size * 0.8f, center.y),
                                        ImVec2(center.x - size * 0.6f, center.y + size), color);
            }
            else
            {
                draw->AddTriangleFilled(ImVec2(center.x - size, center.y - size * 0.6f),
                                        ImVec2(center.x + size, center.y - size * 0.6f),
                                        ImVec2(center.x, center.y + size * 0.8f), color);
            }
        }

        char number[16];
        int digits = snprintf(number, sizeof(number), "%d", line + 1);
        draw->AddText(
            layout.font, layout.font_size,
            ImVec2(layout.gutter_right - (float)digits * layout.char_width, y + text_offset),
            line == cursor_line ? colors.line_number_current : colors.line_number, number);
    }
    draw->PopClipRect();

    if (hovered != nullptr)
    {
        ImGui::PushFont(io.FontDefault, INTERFACE_FONT_SIZE);
        ImGui::SetTooltip("%s", hovered->message.c_str());
        ImGui::PopFont();
    }
}

// The code itself as a scrollbar: every line two pixels high, with what was found and what is
// wrong marked on it. In a long file it moves along, more slowly than the text.
static void draw_map(CodeView& view, Document& document, const Layout& layout,
                     const CodeViewInput& input, ImVec2 min, ImVec2 max)
{
    const ThemeColors& colors = theme_colors();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float scale = ImGui::GetStyle().FontScaleDpi;
    float row_height = MAP_LINE_HEIGHT * scale;
    float height = max.y - min.y;
    double view_rows = (double)height / layout.line_height;
    double furthest = std::max((double)layout.row_count + view_rows / 2.0 - view_rows, 0.0);
    double fitting = height / row_height;
    double overflow = std::max((double)layout.row_count - fitting, 0.0);
    double box_height = view_rows * row_height;
    double track = furthest > 0.0 ? (furthest - overflow) * row_height : 0.0; // the box's way

    ImGui::SetCursorScreenPos(min);
    ImGui::InvisibleButton("##map", ImVec2(max.x - min.x, height));
    double top = (double)view.scroll_y / layout.line_height;
    if (ImGui::IsItemActive() && track > 0.0)
    {
        // The box comes to the mouse, and then follows it
        double box_top = ImGui::GetIO().MousePos.y - min.y - box_height / 2.0;
        top = std::clamp(box_top / track, 0.0, 1.0) * furthest;
        view.scroll_y = (ImS64)(top * layout.line_height);
    }
    if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.0f)
    {
        view.scroll_y -= (ImS64)(ImGui::GetIO().MouseWheel * WHEEL_LINES * layout.line_height);
    }

    double part = furthest > 0.0 ? std::clamp(top / furthest, 0.0, 1.0) : 0.0;
    double first = part * overflow;
    int first_row = (int)first;
    update_map(view, document, layout, first_row, (int)fitting + 2, scale);
    draw->PushClipRect(min, max, true);
    draw->AddRectFilled(min, max, colors.code_background);
    float shift = min.y - (float)((first - first_row) * row_height);
    float box_y = min.y + (float)((top - first) * row_height);
    bool is_near = ImGui::IsItemHovered() || ImGui::IsItemActive();
    draw->AddRectFilled(ImVec2(min.x, box_y), ImVec2(max.x, box_y + (float)box_height),
                        (colors.text & 0x00FFFFFF) | ((is_near ? 36u : 20u) << IM_COL32_A_SHIFT));
    float left = min.x + 4.0f * scale;
    for (const MapRun& run : view.map.runs)
    {
        float y = shift + (float)run.row * row_height;
        draw->AddRectFilled(ImVec2(left + run.start, y),
                            ImVec2(left + run.end, y + std::max(row_height - scale, 1.0f)),
                            run.color);
    }

    // Marks for what was found, and for errors, across the whole width
    int last_row = first_row + (int)fitting + 1;
    if (input.matches != nullptr)
    {
        int from_line = line_from_row(layout, first_row);
        int from = from_line < text_buffer_line_count(document.buffer)
                       ? text_buffer_line_start(document.buffer, from_line)
                       : text_buffer_size(document.buffer);
        auto match = std::lower_bound(input.matches->begin(), input.matches->end(), from);
        int drawn = -1;
        for (; match != input.matches->end(); ++match)
        {
            int row = row_from_line(layout, text_buffer_line_of(document.buffer, *match));
            if (row > last_row)
            {
                break;
            }
            float y = shift + (float)(row - first_row) * row_height;
            if (row != drawn)
            {
                draw->AddRectFilled(ImVec2(min.x, y), ImVec2(max.x, y + row_height),
                                    (colors.accent & 0x00FFFFFF) | (170u << IM_COL32_A_SHIFT));
            }
            drawn = row;
        }
    }
    for (const Diagnostic& diagnostic : document.diagnostics)
    {
        int row = row_from_line(layout, diagnostic.line);
        if (row >= first_row && row <= last_row)
        {
            float y = shift + (float)(row - first_row) * row_height;
            draw->AddRectFilled(ImVec2(min.x, y), ImVec2(max.x, y + row_height),
                                diagnostic.is_error ? colors.error : colors.warning);
        }
    }
    draw->PopClipRect();
}

// Work out the coloured strokes of the map, when the text or the part that shows has changed.
static void update_map(CodeView& view, Document& document, const Layout& layout, int first_row,
                       int row_count, float scale)
{
    CodeMap& map = view.map;
    bool is_same = map.version == document.buffer.version && map.first_row == first_row &&
                   map.row_count == row_count && map.total_rows == layout.row_count &&
                   map.scale == scale && map.keyword_color == theme_colors().keyword &&
                   map.parsed_version == document.parsed_version;
    if (is_same)
    {
        return;
    }
    map.version = document.buffer.version;
    map.parsed_version = document.parsed_version;
    map.first_row = first_row;
    map.row_count = row_count;
    map.total_rows = layout.row_count;
    map.scale = scale;
    map.keyword_color = theme_colors().keyword;
    map.runs.clear();

    float letter = MAP_LETTER_WIDTH * scale;
    std::string scratch;
    std::vector<Token> tokens;
    int line_count = text_buffer_line_count(document.buffer);
    for (int i = 0; i < row_count && first_row + i < layout.row_count; i++)
    {
        int line = line_from_row(layout, first_row + i);
        if (line >= line_count)
        {
            break;
        }
        std::string_view text = text_buffer_line(document.buffer, line, scratch);
        if (text.size() > (size_t)MAX_LEXED_LINE)
        {
            map.runs.push_back({ i, 0.0f, MAP_WIDTH * scale, theme_colors().text_dim });
            continue;
        }
        tokens.clear();
        if (document_has_colors(document))
        {
            document_lex(document, text, document_line_state(document, line), tokens);
        }
        else if (size_t start = text.find_first_not_of(" \t"); start != std::string_view::npos)
        {
            tokens.push_back(
                { (int)start, (int)(text.size() - start), TokenKind::IDENTIFIER, false });
        }
        int byte = 0;
        int column = 0;
        for (size_t k = 0; k < tokens.size(); k++)
        {
            const Token& token = tokens[k];
            while (byte < token.start)
            {
                int len = byte_length(text, byte);
                column += char_columns(text, byte, len, column);
                byte += len;
            }
            bool is_call = token.kind == TokenKind::IDENTIFIER && k + 1 < tokens.size() &&
                           text[(size_t)tokens[k + 1].start] == '(';
            ImU32 color = is_call ? theme_colors().function : theme_token_color(token.kind);
            color = (color & 0x00FFFFFF) | (MAP_ALPHA << IM_COL32_A_SHIFT);
            float start = (float)column * letter;
            float end = start + (float)token.len * letter;
            bool is_joined = !map.runs.empty() && map.runs.back().row == i &&
                             map.runs.back().color == color &&
                             start - map.runs.back().end < letter * 1.5f;
            if (is_joined)
            {
                map.runs.back().end = end;
            }
            else if (start < MAP_WIDTH * scale)
            {
                map.runs.push_back({ i, start, end, color });
            }
        }
    }
}

// The bracket just before or after the cursor, and its partner; -1 if there is none near. Doesn't
// look at strings or comments.
static void find_brackets(const Document& document, int cursor, int& bracket, int& pair)
{
    constexpr std::string_view OPEN = "([{";
    constexpr std::string_view CLOSE = ")]}";
    const TextBuffer& buffer = document.buffer;
    int size = text_buffer_size(buffer);
    const int places[] = { cursor - 1, cursor };
    for (int place : places)
    {
        if (place < 0 || place >= size)
        {
            continue;
        }
        char c = text_buffer_at(buffer, place);
        size_t open = OPEN.find(c);
        size_t close = CLOSE.find(c);
        if (open == std::string_view::npos && close == std::string_view::npos)
        {
            continue;
        }
        int step = open != std::string_view::npos ? 1 : -1;
        char partner = step > 0 ? CLOSE[open] : OPEN[close];
        int depth = 0;
        for (int i = place; i >= 0 && i < size && abs(i - place) < MAX_BRACKET_SEARCH; i += step)
        {
            char here = text_buffer_at(buffer, i);
            depth += here == c ? 1 : here == partner ? -1 : 0;
            if (depth == 0)
            {
                bracket = place;
                pair = i;
                return;
            }
        }
    }
}

void code_view_draw_text(ImDrawList* draw, ImVec2 position, const std::string& text,
                         const SymbolIndex& index, float right)
{
    Layout layout;
    layout.font = ImGui::GetFont();
    layout.font_size = ImGui::GetFontSize();
    layout.char_width = ImGui::GetFontBaked()->GetCharAdvance('0');
    layout.text_x = position.x;
    layout.max = ImVec2(right, position.y);
    std::vector<Token> tokens;
    lexer_line(text, LexState{}, tokens);
    draw_code(draw, layout, text, position, tokens, index, -1, true);
}

// The first fold that starts at or after a line.
static size_t first_fold_at(const Document& document, int line)
{
    size_t first = 0;
    size_t last = document.folds.size();
    while (first < last)
    {
        size_t middle = (first + last) / 2;
        if (document.folds[middle].first_line < line)
        {
            first = middle + 1;
        }
        else
        {
            last = middle;
        }
    }
    return first;
}

static void draw_code(ImDrawList* draw, const Layout& layout, std::string_view line, ImVec2 origin,
                      const std::vector<Token>& tokens, const SymbolIndex& index, int own_file,
                      bool is_code)
{
    int byte = 0;
    int column = 0;
    if (!is_code)
    {
        draw_run(draw, layout, line, 0, (int)line.size(), byte, column, origin,
                 theme_colors().text);
        return;
    }
    for (size_t i = 0; i < tokens.size(); i++)
    {
        draw_run(draw, layout, line, tokens[i].start, tokens[i].start + tokens[i].len, byte,
                 column, origin, token_color(line, tokens, i, index, own_file));
    }
}

// Draw part of a line in one colour. byte and column say how far the line has been measured,
// and move along. Plain letters go out in one piece; tabs and others one by one, so that
// everything stays on the grid.
static void draw_run(ImDrawList* draw, const Layout& layout, std::string_view line, int start,
                     int end, int& byte, int& column, ImVec2 origin, ImU32 color)
{
    while (byte < start)
    {
        int len = byte_length(line, byte);
        column += char_columns(line, byte, len, column);
        byte += len;
    }
    while (byte < end)
    {
        float x = origin.x + (float)column * layout.char_width;
        if (x > layout.max.x)
        {
            byte = end; // the rest is out of sight, and so is everything after it
            return;
        }
        int run = plain_end(line, byte, end);
        if (run > byte)
        {
            // Skip what is left of the view
            int hidden = (int)((layout.text_x - x) / layout.char_width) - 1;
            hidden = std::clamp(hidden, 0, run - byte);
            int visible = (int)((layout.max.x - x) / layout.char_width) + 2;
            int last = std::min(run, byte + std::max(visible, hidden));
            draw->AddText(layout.font, layout.font_size,
                          ImVec2(x + (float)hidden * layout.char_width, origin.y), color,
                          line.data() + byte + hidden, line.data() + last);
            column += run - byte;
            byte = run;
            continue;
        }
        int len = byte_length(line, byte);
        if ((unsigned char)line[(size_t)byte] >= 0x80)
        {
            draw->AddText(layout.font, layout.font_size, ImVec2(x, origin.y), color,
                          line.data() + byte, line.data() + byte + len);
        }
        column += char_columns(line, byte, len, column);
        byte += len;
    }
}

static void draw_range(ImDrawList* draw, const Layout& layout, std::string_view line,
                       ImVec2 origin, int start, int end, bool has_newline, ImU32 color)
{
    float x = origin.x + (float)column_at(line, start) * layout.char_width;
    float end_x =
        origin.x + ((float)column_at(line, end) + (has_newline ? 0.6f : 0.0f)) * layout.char_width;
    draw->AddRectFilled(ImVec2(x, origin.y), ImVec2(end_x, origin.y + layout.line_height), color);
}

static void draw_squiggle(ImDrawList* draw, float x, float end_x, float y, float scale,
                          ImU32 color)
{
    float step = SQUIGGLE_SIZE * scale;
    end_x = std::min(end_x, x + ImGui::GetWindowWidth());
    bool is_up = false;
    while (x < end_x)
    {
        float next = x + step;
        draw->AddLine(ImVec2(x, y + (is_up ? step : 0.0f)),
                      ImVec2(next, y + (is_up ? 0.0f : step)), color, scale);
        is_up = !is_up;
        x = next;
    }
}

// Names get the colour of what they mean. own_file is the file's number in the index: a struct's
// own members are recognised where they are declared.
static ImU32 token_color(std::string_view line, const std::vector<Token>& tokens, size_t i,
                         const SymbolIndex& index, int own_file)
{
    const Token& token = tokens[i];
    if (token.kind != TokenKind::IDENTIFIER)
    {
        return theme_token_color(token.kind);
    }
    const ThemeColors& colors = theme_colors();
    char before = i > 0 ? line[(size_t)tokens[i - 1].start] : ' ';
    bool is_pair_before = i > 0 && tokens[i - 1].len == 2;
    bool is_member =
        (before == '.' && tokens[i - 1].len == 1) || (before == '-' && is_pair_before);
    bool is_call = i + 1 < tokens.size() && line[(size_t)tokens[i + 1].start] == '(';
    bool is_scope = i + 1 < tokens.size() && tokens[i + 1].len == 2 &&
                    line[(size_t)tokens[i + 1].start] == ':';
    if (is_member)
    {
        return is_call ? colors.member_function : colors.member;
    }

    std::string_view name = line.substr((size_t)token.start, (size_t)token.len);
    const std::vector<SymbolRef>* refs = symbol_index_find(index, name);
    if (refs == nullptr)
    {
        if (name.size() > 2 && name.substr(name.size() - 2) == "_t" && !is_call)
        {
            return colors.type_alias; // size_t, uint32_t
        }
        bool is_standard =
            before == ':' && is_pair_before && i > 1 &&
            line.substr((size_t)tokens[i - 2].start, (size_t)tokens[i - 2].len) == "std";
        return is_scope      ? colors.name_space
               : is_call     ? colors.function
               : is_standard ? colors.type
                             : colors.variable;
    }
    const Symbol& symbol = symbol_index_symbol(index, symbol_index_best(index, *refs));
    switch (symbol.kind)
    {
        case SymbolKind::STRUCT:
            return colors.type;
        case SymbolKind::ENUM:
            return colors.enum_type;
        case SymbolKind::TYPEDEF:
            return colors.type_alias;
        case SymbolKind::NAMESPACE:
            return colors.name_space;
        case SymbolKind::MACRO:
            return colors.macro;
        case SymbolKind::ENUM_MEMBER:
            return colors.enum_value;
        case SymbolKind::FUNCTION:
        case SymbolKind::VARIABLE:
        case SymbolKind::MEMBER:
            break;
    }
    if (is_call)
    {
        return colors.function;
    }
    constexpr size_t MAX_CHECKED = 32;
    for (size_t k = 0; k < refs->size() && k < MAX_CHECKED; k++)
    {
        const Symbol& own = symbol_index_symbol(index, (*refs)[k]);
        if ((*refs)[k].file == own_file && own.kind == SymbolKind::MEMBER &&
            own.column == token.start)
        {
            return colors.member;
        }
    }
    return colors.variable;
}

// -------------------------------------------------------------------------
// Letters, columns and words
// -------------------------------------------------------------------------

// The bytes of the UTF-8 letter at byte; 1 if it isn't valid.
static int byte_length(std::string_view text, int byte)
{
    unsigned char c = (unsigned char)text[(size_t)byte];
    int len = c < 0xC0 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    if (byte + len > (int)text.size())
    {
        return 1;
    }
    for (int i = 1; i < len; i++)
    {
        if (((unsigned char)text[(size_t)(byte + i)] & 0xC0) != 0x80)
        {
            return 1;
        }
    }
    return len;
}

static int decode(std::string_view text, int byte, int len)
{
    unsigned char c = (unsigned char)text[(size_t)byte];
    int code = len == 1 ? c : c & (0xFF >> (len + 1));
    for (int i = 1; i < len; i++)
    {
        code = (code << 6) | ((unsigned char)text[(size_t)(byte + i)] & 0x3F);
    }
    return code;
}

// Chinese, Japanese and Korean letters and emoji are two columns wide.
static int char_columns(std::string_view text, int byte, int len, int column)
{
    if (len == 1)
    {
        return text[(size_t)byte] == '\t' ? TAB_WIDTH - column % TAB_WIDTH : 1;
    }
    int code = decode(text, byte, len);
    bool is_wide = (code >= 0x1100 && code <= 0x115F) || (code >= 0x2E80 && code <= 0xA4CF) ||
                   (code >= 0xAC00 && code <= 0xD7A3) || (code >= 0xF900 && code <= 0xFAFF) ||
                   (code >= 0xFE30 && code <= 0xFE6F) || (code >= 0xFF00 && code <= 0xFF60) ||
                   (code >= 0xFFE0 && code <= 0xFFE6) || code >= 0x1F300;
    return is_wide ? 2 : 1;
}

// Where the run of plain letters from byte on ends: no tabs, and nothing outside ASCII. Each of
// those is one byte and one column, so lines of megabytes can be measured quickly.
static int plain_end(std::string_view text, int byte, int end)
{
    const __m128i space = _mm_set1_epi8(' ' - 1);
    while (byte + (int)sizeof(__m128i) <= end)
    {
        // Compared as signed numbers, bytes from 0x80 on are less than a space too
        __m128i letters = _mm_loadu_si128((const __m128i*)(text.data() + byte));
        if (_mm_movemask_epi8(_mm_cmpgt_epi8(letters, space)) != 0xFFFF)
        {
            break;
        }
        byte += (int)sizeof(__m128i);
    }
    while (byte < end && text[(size_t)byte] >= ' ')
    {
        byte++;
    }
    return byte;
}

static int column_at(std::string_view line, int byte)
{
    int column = 0;
    int i = 0;
    int end = std::min(byte, (int)line.size());
    while (i < end)
    {
        int plain = plain_end(line, i, end);
        column += plain - i;
        i = plain;
        if (i < end)
        {
            int len = byte_length(line, i);
            column += char_columns(line, i, len, column);
            i += len;
        }
    }
    return column;
}

// The byte of the letter at a column. With is_nearest, past the middle of a wide one counts as
// after it.
static int byte_at(std::string_view line, int column, bool is_nearest)
{
    int at = 0;
    int i = 0;
    int size = (int)line.size();
    while (i < size)
    {
        int plain = plain_end(line, i, std::min(size, i + std::max(column - at, 0)));
        at += plain - i;
        i = plain;
        if (i >= size || at >= column)
        {
            return i;
        }
        int len = byte_length(line, i);
        int width = char_columns(line, i, len, at);
        if (at + width > column)
        {
            bool is_after = is_nearest && (column - at) * 2 >= width && width > 1;
            return is_after ? i + len : i;
        }
        at += width;
        i += len;
    }
    return size;
}

static int next_offset(const Document& document, int offset)
{
    int size = text_buffer_size(document.buffer);
    offset = std::min(offset + 1, size);
    while (offset < size &&
           ((unsigned char)text_buffer_at(document.buffer, offset) & 0xC0) == 0x80)
    {
        offset++;
    }
    return offset;
}

static int previous_offset(const Document& document, int offset)
{
    offset = std::max(offset - 1, 0);
    while (offset > 0 && ((unsigned char)text_buffer_at(document.buffer, offset) & 0xC0) == 0x80)
    {
        offset--;
    }
    return offset;
}

// Where Ctrl+Left or Ctrl+Right goes: to the start of a word, stopping at the ends of lines.
static int word_boundary(const Document& document, int offset, int direction)
{
    const TextBuffer& buffer = document.buffer;
    int size = text_buffer_size(buffer);
    if (direction < 0)
    {
        if (offset > 0 && text_buffer_at(buffer, offset - 1) == '\n')
        {
            return offset - 1;
        }
        while (offset > 0 && char_class(text_buffer_at(buffer, offset - 1)) == 0)
        {
            offset--;
        }
        if (offset > 0 && text_buffer_at(buffer, offset - 1) != '\n')
        {
            int wanted = char_class(text_buffer_at(buffer, offset - 1));
            while (offset > 0 && char_class(text_buffer_at(buffer, offset - 1)) == wanted)
            {
                offset--;
            }
        }
        return offset;
    }

    if (offset < size && text_buffer_at(buffer, offset) == '\n')
    {
        return offset + 1;
    }
    if (offset < size)
    {
        int wanted = char_class(text_buffer_at(buffer, offset));
        while (offset < size && wanted != 0 &&
               char_class(text_buffer_at(buffer, offset)) == wanted)
        {
            offset++;
        }
        while (offset < size && char_class(text_buffer_at(buffer, offset)) == 0)
        {
            offset++;
        }
    }
    return offset;
}

static void word_around(const Document& document, int offset, int& start, int& end)
{
    const TextBuffer& buffer = document.buffer;
    int size = text_buffer_size(buffer);
    start = offset;
    end = offset;
    int right = offset < size ? char_class(text_buffer_at(buffer, offset)) : -1;
    int left = offset > 0 ? char_class(text_buffer_at(buffer, offset - 1)) : -1;
    int wanted = right == 1 || left != 1 ? right : left;
    if (wanted < 0 || wanted == 3)
    {
        return;
    }
    while (start > 0 && char_class(text_buffer_at(buffer, start - 1)) == wanted)
    {
        start--;
    }
    while (end < size && char_class(text_buffer_at(buffer, end)) == wanted)
    {
        end++;
    }
}

// 0 space, 1 letter of a name, 2 anything else, 3 the end of a line.
static int char_class(char c)
{
    return c == '\n' ? 3 : c == ' ' || c == '\t' || c == '\r' ? 0 : lexer_is_name(c) ? 1 : 2;
}

// The space a line starts with, no longer than max_len.
static std::string line_indent(const Document& document, int line, int max_len)
{
    std::string scratch;
    std::string_view text = text_buffer_line(document.buffer, line, scratch);
    size_t len = std::min(text.find_first_not_of(" \t"), text.size());
    return std::string(text.substr(0, std::min(len, (size_t)max_len)));
}

// The '{' that a '}' at offset would close, or -1. Doesn't look at strings or comments.
static int matching_open_brace(const Document& document, int offset)
{
    int depth = 0;
    int stop = std::max(0, offset - MAX_BRACE_SEARCH);
    for (int i = offset - 1; i >= stop; i--)
    {
        char c = text_buffer_at(document.buffer, i);
        if (c == '}')
        {
            depth++;
        }
        else if (c == '{')
        {
            if (depth == 0)
            {
                return i;
            }
            depth--;
        }
    }
    return -1;
}

static bool include_at(const Document& document, int offset, std::string& include)
{
    std::string scratch;
    int line = text_buffer_line_of(document.buffer, offset);
    std::string_view text = text_buffer_line(document.buffer, line, scratch);
    std::vector<Token> tokens;
    lexer_line(text, LexState{}, tokens);
    if (tokens.size() < 2 || tokens[0].kind != TokenKind::DIRECTIVE ||
        tokens[1].kind != TokenKind::STRING || tokens[1].len < 3 ||
        text.find("include") == std::string_view::npos)
    {
        return false;
    }
    include = text.substr((size_t)tokens[1].start + 1, (size_t)tokens[1].len - 2);
    return true;
}
