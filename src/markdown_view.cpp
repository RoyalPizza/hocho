#include "markdown_view.hpp"

#include "code_view.hpp"
#include "files.hpp"
#include "images.hpp"
#include "markdown.hpp"
#include "theme.hpp"
#include "widgets.hpp"

#include "imgui_internal.h"

#include <algorithm>
#include <cmath>

constexpr float MAX_PAGE_WIDTH = 900.0f; // at 100%: longer lines are hard to read
constexpr float PAGE_MARGIN = 32.0f;
constexpr float PARAGRAPH_GAP = 12.0f;
constexpr float ITEM_GAP = 4.0f;
constexpr float LINE_SPACING = 1.3f;
constexpr float LIST_INDENT = 24.0f;
constexpr float QUOTE_INDENT = 16.0f;
constexpr float CODE_PADDING = 10.0f;
constexpr float CELL_PADDING = 8.0f;
constexpr float CODE_SIZE = 0.95f; // of the text around it
constexpr float HEADING_SIZES[] = { 1.9f, 1.5f, 1.25f, 1.1f, 1.0f, 0.95f };
constexpr int LARGE_TEXT = 50000;     // bytes; longer ones are laid out again only in a pause
constexpr double LAYOUT_PAUSE = 0.15; // seconds
constexpr float WHEEL_STEP = 60.0f;
constexpr float KEY_STEP = 40.0f;
constexpr ImGuiKey KEYS[] = { ImGuiKey_UpArrow,  ImGuiKey_DownArrow, ImGuiKey_PageUp,
                              ImGuiKey_PageDown, ImGuiKey_Home,      ImGuiKey_End };

// Where text goes while laying out.
struct Writer
{
    Page* page = nullptr;
    const MarkdownInput* input = nullptr;
    float unit = 1.0f; // the monitor's scale
    float text_size = 0.0f;
    float width = 0.0f;
};

struct TextStyle
{
    float size = 0.0f;
    ImU32 color = 0;
    uint8_t style = 0; // added to each span's own
};

static ImFont* bold_font = nullptr;
static ImFont* italic_font = nullptr;
static ImFont* bold_italic_font = nullptr;

static void update_page(MarkdownView& view, const MarkdownInput& input, float width, float scale);
static float write_block(Writer& writer, const Block& block, float y);
static float write_code(Writer& writer, const Block& block, float x, float y);
static float write_table(Writer& writer, const std::vector<Block>& blocks, size_t first,
                         size_t count, float y);
static float write_spans(Writer& writer, const std::vector<Span>& spans, const TextStyle& style,
                         float x, float y, float width, CellAlign align);
static void align_line(Page& page, size_t first, float x, float width, float end, CellAlign align);
static float spans_width(const Writer& writer, const std::vector<Span>& spans,
                         const TextStyle& style);
static ImFont* font_for(const Writer& writer, uint8_t style);
static float text_width(ImFont* font, float size, const char* text, const char* end);
static size_t next_word(const std::string& text, size_t from);
static float block_x(const Writer& writer, const Block& block);
static bool draw_page(MarkdownView& view, const MarkdownInput& input, ImVec2 origin, ImVec2 min,
                      ImVec2 max, std::string& link);

void markdown_view_set_fonts(ImFont* bold, ImFont* italic, ImFont* bold_italic)
{
    bold_font = bold;
    italic_font = italic;
    bold_italic_font = bold_italic;
}

bool markdown_view_draw(MarkdownView& view, const MarkdownInput& input, std::string& link)
{
    const ThemeColors& colors = theme_colors();
    const ImGuiIO& io = ImGui::GetIO();
    float scrollbar = ImGui::GetStyle().ScrollbarSize;
    ImVec2 min = ImGui::GetCursorScreenPos();
    ImVec2 region = ImGui::GetContentRegionAvail();
    ImVec2 size(std::max(region.x - scrollbar, 1.0f), std::max(region.y, 1.0f));
    ImVec2 max(min.x + size.x, min.y + size.y);
    float unit = scaled(1.0f);
    float margin = PAGE_MARGIN * unit;
    float width = std::max(std::min(size.x - margin * 2.0f, MAX_PAGE_WIDTH * unit), 40.0f * unit);
    update_page(view, input, width, unit);

    ImGui::InvisibleButton("##page", size);
    if (ImGui::IsItemHovered())
    {
        view.scroll -= io.MouseWheel * WHEEL_STEP * unit;
    }
    if (ImGui::IsWindowFocused() && !input.is_keyboard_blocked && !io.KeyCtrl && !io.KeyAlt)
    {
        const float steps[] = { -KEY_STEP * unit, KEY_STEP * unit,   -size.y * 0.9f,
                                size.y * 0.9f,    -view.page.height, view.page.height };
        for (size_t i = 0; i < std::size(KEYS); i++)
        {
            view.scroll += ImGui::IsKeyPressed(KEYS[i]) ? steps[i] : 0.0f;
        }
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(min, max, true);
    draw->AddRectFilled(min, max, colors.code_background);
    float height = view.page.height + margin * 2.0f;
    view.scroll = floorf(std::clamp(view.scroll, 0.0f, std::max(height - size.y, 0.0f)));
    ImVec2 origin(floorf(min.x + std::max((size.x - width) / 2.0f, margin)),
                  min.y + margin - view.scroll);
    bool is_clicked = draw_page(view, input, origin, min, max, link);
    draw->PopClipRect();

    if (is_clicked && !link.empty() && link[0] == '#')
    {
        for (const PageAnchor& anchor : view.page.anchors)
        {
            if (link.compare(1, std::string::npos, anchor.name) == 0)
            {
                view.scroll = anchor.y;
            }
        }
        is_clicked = false;
    }

    ImRect bar(ImVec2(max.x, min.y), ImVec2(max.x + scrollbar, max.y));
    ImS64 scroll = (ImS64)view.scroll;
    ImGui::ScrollbarEx(bar, ImGui::GetCurrentWindow()->GetID("##scrollbar"), ImGuiAxis_Y, &scroll,
                       (ImS64)size.y, std::max((ImS64)height, (ImS64)size.y));
    view.scroll = (ImS64)view.scroll == scroll ? view.scroll : (float)scroll;
    return is_clicked;
}

// Draw the pieces in sight. Returns true and the address when a link was clicked.
static bool draw_page(MarkdownView& view, const MarkdownInput& input, ImVec2 origin, ImVec2 min,
                      ImVec2 max, std::string& link)
{
    const ThemeColors& colors = theme_colors();
    const Page& page = view.page;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 mouse = ImGui::GetIO().MousePos;
    bool is_mouse_here = ImGui::IsItemHovered();
    int hovered = -1;
    for (const PagePiece& piece : page.pieces)
    {
        ImVec2 from(origin.x + piece.min.x, origin.y + piece.min.y);
        ImVec2 to(origin.x + piece.max.x, origin.y + piece.max.y);
        if (from.y > max.y + page.tallest)
        {
            break;
        }
        if (to.y < min.y || from.y > max.y)
        {
            continue;
        }
        bool is_over = is_mouse_here && mouse.x >= from.x && mouse.x < to.x && mouse.y >= from.y &&
                       mouse.y < to.y;
        hovered = is_over && piece.link >= 0 ? piece.link : hovered;
        switch (piece.kind)
        {
            case PieceKind::TEXT:
                draw->AddText(piece.font, piece.font_size, ImVec2(floorf(from.x), floorf(from.y)),
                              piece.color, piece.text.c_str());
                if (piece.is_struck)
                {
                    float y = floorf((from.y + to.y) / 2.0f);
                    draw->AddLine(ImVec2(from.x, y), ImVec2(to.x, y), piece.color, scaled(1.0f));
                }
                break;

            case PieceKind::CODE_LINE:
                ImGui::PushFont(piece.font, piece.font_size / ImGui::GetStyle().FontScaleDpi);
                code_view_draw_text(draw, ImVec2(floorf(from.x), floorf(from.y)), piece.text,
                                    *input.index, max.x);
                ImGui::PopFont();
                break;

            case PieceKind::FILL:
                draw->AddRectFilled(from, to, piece.color);
                break;

            case PieceKind::CHECK:
            {
                float side = to.x - from.x;
                const ImVec2 points[] = { ImVec2(from.x + side * 0.22f, from.y + side * 0.52f),
                                          ImVec2(from.x + side * 0.43f, from.y + side * 0.74f),
                                          ImVec2(from.x + side * 0.8f, from.y + side * 0.28f) };
                draw->AddRectFilled(from, to, piece.color);
                draw->AddPolyline(points, 3, colors.code_background, 0, scaled(1.8f));
                break;
            }

            case PieceKind::FRAME:
                draw->AddRect(from, to, piece.color);
                break;

            case PieceKind::IMAGE:
            {
                const Image& image = images_get(piece.text);
                if (image.texture != ImTextureID_Invalid)
                {
                    draw->AddImage(image.texture, from, to);
                }
                break;
            }
        }
    }
    if (hovered < 0)
    {
        return false;
    }

    // A link may be in several pieces: all get the line
    for (const PagePiece& piece : page.pieces)
    {
        if (piece.link == hovered && piece.kind == PieceKind::TEXT)
        {
            float y = origin.y + piece.max.y - scaled(2.0f);
            draw->AddLine(ImVec2(origin.x + piece.min.x, y), ImVec2(origin.x + piece.max.x, y),
                          colors.link, scaled(1.0f));
        }
    }
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::SetTooltip("%s", page.links[(size_t)hovered].c_str());
    link = page.links[(size_t)hovered];
    return ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

// -------------------------------------------------------------------------
// Laying out
// -------------------------------------------------------------------------

static void update_page(MarkdownView& view, const MarkdownInput& input, float width, float scale)
{
    Page& page = view.page;
    ImU32 color = theme_colors().heading;
    bool is_same = page.version == input.buffer->version && page.width == width &&
                   page.scale == scale && page.text_size == input.text_size && page.color == color;
    if (view.seen_version != input.buffer->version)
    {
        view.seen_version = input.buffer->version;
        view.change_time = ImGui::GetTime();
    }
    bool is_only_text = page.version >= 0 && page.width == width && page.scale == scale &&
                        page.text_size == input.text_size && page.color == color &&
                        view.wanted_line < 0;
    bool is_waiting = text_buffer_size(*input.buffer) > LARGE_TEXT &&
                      ImGui::GetTime() - view.change_time < LAYOUT_PAUSE;
    if (!is_same && is_only_text && is_waiting)
    {
        return; // the main loop draws again soon after an edit
    }
    if (!is_same)
    {
        page = Page{};
        page.version = input.buffer->version;
        page.width = width;
        page.scale = scale;
        page.text_size = input.text_size;
        page.color = color;
    }
    if (is_same && view.wanted_line < 0)
    {
        return;
    }

    std::vector<Block> blocks;
    markdown_parse(text_buffer_text(*input.buffer), blocks);
    page = is_same
               ? Page{ {}, {}, {}, 0.0f, 0.0f, page.version, width, scale, page.text_size, color }
               : page;
    Writer writer = { &page, &input, scale, input.text_size * scale, width };
    float y = 0.0f;
    float wanted = -1.0f;
    for (size_t i = 0; i < blocks.size(); i++)
    {
        const Block& block = blocks[i];
        if (view.wanted_line >= block.line)
        {
            wanted = y;
        }
        float top = y;
        if (block.kind == BlockKind::TABLE_ROW)
        {
            size_t count = 1;
            while (i + count < blocks.size() && blocks[i + count].kind == BlockKind::TABLE_ROW &&
                   !blocks[i + count].is_first_row)
            {
                count++;
            }
            y = write_table(writer, blocks, i, count, y);
            i += count - 1;
        }
        else
        {
            y = write_block(writer, block, y);
        }

        bool is_next_item = i + 1 < blocks.size() && blocks[i].kind == BlockKind::LIST_ITEM &&
                            blocks[i + 1].kind == BlockKind::LIST_ITEM;
        float gap = (is_next_item ? ITEM_GAP : PARAGRAPH_GAP) * scale;
        for (int k = 0; k < block.quote; k++)
        {
            // A bar down the side; it goes on over the gap to the next block of the quote
            bool is_going_on = i + 1 < blocks.size() && blocks[i + 1].quote > k;
            float x = (float)k * QUOTE_INDENT * scale;
            page.pieces.push_back({ PieceKind::FILL, ImVec2(x, top),
                                    ImVec2(x + 3.0f * scale, y + (is_going_on ? gap : 0.0f)),
                                    theme_colors().border });
        }
        y += gap;
    }
    page.height = y;
    for (const PagePiece& piece : page.pieces)
    {
        page.tallest = std::max(page.tallest, piece.max.y - piece.min.y);
    }
    if (view.wanted_line >= 0)
    {
        view.scroll = std::max(wanted, 0.0f);
        view.wanted_line = -1;
    }
}

static float block_x(const Writer& writer, const Block& block)
{
    return ((float)block.quote * QUOTE_INDENT + (float)block.indent * LIST_INDENT) * writer.unit;
}

// Write a block from y on. Returns where it ends.
static float write_block(Writer& writer, const Block& block, float y)
{
    const ThemeColors& colors = theme_colors();
    Page& page = *writer.page;
    float unit = writer.unit;
    float x = block_x(writer, block);
    TextStyle style = { writer.text_size,
                        block.quote > 0 ? colors.text_dim : colors.line_number_current, 0 };
    switch (block.kind)
    {
        case BlockKind::PARAGRAPH:
            return write_spans(writer, block.spans, style, x, y, writer.width - x,
                               CellAlign::LEFT);

        case BlockKind::HEADING:
        {
            style.size *= HEADING_SIZES[std::clamp(block.level, 1, 6) - 1];
            style.color = colors.heading;
            style.style = SPAN_BOLD;
            y += y > 0.0f ? PARAGRAPH_GAP * unit * 0.7f : 0.0f;
            page.anchors.push_back({ markdown_anchor(block.spans), y });
            y = write_spans(writer, block.spans, style, x, y, writer.width - x, CellAlign::LEFT);
            if (block.level <= 2)
            {
                y += 4.0f * unit;
                page.pieces.push_back({ PieceKind::FILL, ImVec2(x, y),
                                        ImVec2(writer.width, y + std::max(1.0f, floorf(unit))),
                                        colors.border });
                y += unit;
            }
            return y;
        }

        case BlockKind::LIST_ITEM:
        {
            float middle = y + style.size * LINE_SPACING / 2.0f;
            float left = x - 16.0f * unit;
            if (block.task >= 0)
            {
                float half = 5.5f * unit;
                ImVec2 center(left + 5.0f * unit, middle);
                page.pieces.push_back({ block.task == 1 ? PieceKind::CHECK : PieceKind::FRAME,
                                        ImVec2(center.x - half, center.y - half),
                                        ImVec2(center.x + half, center.y + half),
                                        block.task == 1 ? colors.accent : colors.text_dim });
            }
            else if (block.number >= 0)
            {
                std::string number = std::to_string(block.number) + ".";
                ImFont* font = font_for(writer, 0);
                float width = text_width(font, style.size, number.c_str(), nullptr);
                float top = y + floorf((ceilf(style.size * LINE_SPACING) - style.size) / 2.0f);
                PagePiece piece = { PieceKind::TEXT,
                                    ImVec2(x - width - 6.0f * unit, top),
                                    ImVec2(x - 6.0f * unit, top + style.size),
                                    colors.text_dim,
                                    font,
                                    style.size,
                                    number };
                page.pieces.push_back(piece);
            }
            else
            {
                float half = 2.5f * unit;
                ImVec2 center(left + 5.0f * unit, middle);
                page.pieces.push_back({ block.indent % 2 == 1 ? PieceKind::FILL : PieceKind::FRAME,
                                        ImVec2(center.x - half, center.y - half),
                                        ImVec2(center.x + half, center.y + half),
                                        colors.text_dim });
            }
            float end =
                write_spans(writer, block.spans, style, x, y, writer.width - x, CellAlign::LEFT);
            return std::max(end, y + style.size * LINE_SPACING);
        }

        case BlockKind::CODE:
            return write_code(writer, block, x, y);

        case BlockKind::RULE:
            page.pieces.push_back({ PieceKind::FILL, ImVec2(x, y + 4.0f * unit),
                                    ImVec2(writer.width, y + 6.0f * unit), colors.border });
            return y + 10.0f * unit;

        case BlockKind::TABLE_ROW:
            break; // in write_table
    }
    return y;
}

static float write_code(Writer& writer, const Block& block, float x, float y)
{
    const ThemeColors& colors = theme_colors();
    Page& page = *writer.page;
    ImFont* font = writer.input->code_font;
    float size = writer.text_size * CODE_SIZE;
    float letter = text_width(font, size, "0", nullptr);
    float padding = CODE_PADDING * writer.unit;
    float line_height = ceilf(size * 1.1f);
    size_t letters = (size_t)std::max((writer.width - x - padding * 2.0f) / letter, 8.0f);
    size_t frame = page.pieces.size();
    page.pieces.push_back({ PieceKind::FILL, ImVec2(x, y), ImVec2(writer.width, y), colors.list });
    float end = y + padding;
    size_t start = 0;
    while (start < block.text.size())
    {
        size_t stop = std::min(block.text.find('\n', start), block.text.size());
        std::string line = block.text.substr(start, stop - start);
        start = stop + 1;
        size_t at = 0;
        do
        {
            // Lines too long for the page go on below
            size_t count = std::min(letters, line.size() - at);
            while (at + count < line.size() && count > 1 &&
                   ((unsigned char)line[at + count] & 0xC0) == 0x80)
            {
                count--;
            }
            PagePiece piece = { block.is_cpp ? PieceKind::CODE_LINE : PieceKind::TEXT,
                                ImVec2(x + padding, end),
                                ImVec2(x + padding + (float)count * letter, end + line_height),
                                colors.line_number_current,
                                font,
                                size,
                                line.substr(at, count) };
            std::replace(piece.text.begin(), piece.text.end(), '\t', ' ');
            page.pieces.push_back(std::move(piece));
            end += line_height;
            at += count;
        } while (at < line.size());
    }
    end += padding;
    page.pieces[frame].max.y = end;
    return end;
}

// Write rows of a table. Columns get the width they want, or less in proportion.
static float write_table(Writer& writer, const std::vector<Block>& blocks, size_t first,
                         size_t count, float y)
{
    const ThemeColors& colors = theme_colors();
    Page& page = *writer.page;
    float padding = CELL_PADDING * writer.unit;
    float x = block_x(writer, blocks[first]);
    TextStyle style = { writer.text_size, colors.line_number_current, 0 };
    std::vector<float> widths(blocks[first].cells.size(), 0.0f);
    for (size_t i = first; i < first + count; i++)
    {
        for (size_t k = 0; k < widths.size() && k < blocks[i].cells.size(); k++)
        {
            widths[k] = std::max(widths[k], spans_width(writer, blocks[i].cells[k].spans, style) +
                                                padding * 2.0f + 1.0f);
        }
    }
    float total = 0.0f;
    for (float width : widths)
    {
        total += width;
    }
    float room = writer.width - x;
    if (total > room)
    {
        // Narrow columns keep their width; the wide ones share what is left
        float fair = room / (float)widths.size();
        float narrow = 0.0f;
        float wide = 0.0f;
        for (float width : widths)
        {
            narrow += width <= fair ? width : 0.0f;
            wide += width > fair ? width : 0.0f;
        }
        for (float& width : widths)
        {
            width = width <= fair ? width : width * (room - narrow) / std::max(wide, 1.0f);
        }
        total = room;
    }

    for (size_t i = first; i < first + count; i++)
    {
        size_t fill = page.pieces.size();
        bool is_shaded = i == first || (i - first) % 2 == 0;
        page.pieces.push_back({ PieceKind::FILL, ImVec2(x, y), ImVec2(x + total, y),
                                i == first  ? colors.panel
                                : is_shaded ? colors.list
                                            : colors.code_background });
        float end = y + style.size * LINE_SPACING + padding;
        float left = x;
        for (size_t k = 0; k < widths.size() && k < blocks[i].cells.size(); k++)
        {
            const Cell& cell = blocks[i].cells[k];
            float cell_end =
                write_spans(writer, cell.spans, style, left + padding, y + padding / 2.0f,
                            std::max(widths[k] - padding * 2.0f, padding), cell.align);
            end = std::max(end, cell_end + padding / 2.0f);
            left += widths[k];
        }
        page.pieces[fill].max.y = end;
        left = x;
        for (float width : widths)
        {
            page.pieces.push_back({ PieceKind::FRAME, ImVec2(left, y),
                                    ImVec2(left + width + 1.0f, end + 1.0f), colors.border });
            left += width;
        }
        y = end;
    }
    return y;
}

// Write text in lines no wider than width. Returns where the last one ends.
static float write_spans(Writer& writer, const std::vector<Span>& spans, const TextStyle& style,
                         float x, float y, float width, CellAlign align)
{
    const ThemeColors& colors = theme_colors();
    Page& page = *writer.page;
    float line_height = ceilf(style.size * LINE_SPACING);
    float at = 0.0f; // in this line
    size_t line_start = page.pieces.size();
    if (spans.empty())
    {
        return y;
    }
    for (const Span& span : spans)
    {
        int link = -1;
        if (!span.url.empty() && (span.style & SPAN_IMAGE) == 0)
        {
            link = (int)page.links.size();
            page.links.push_back(span.url);
        }
        if (span.style & SPAN_IMAGE)
        {
            bool is_web = span.url.find("://") != std::string::npos;
            std::string path = is_web ? "" : files_absolute(writer.input->directory, span.url);
            Image image = is_web ? Image{} : images_get(path);
            if (image.texture != ImTextureID_Invalid)
            {
                float wanted = span.width > 0 ? (float)span.width : (float)image.width;
                float image_width = std::min(wanted * writer.unit, width);
                float image_height = image_width * (float)image.height / (float)image.width;
                if (at > 0.0f && at + image_width > width)
                {
                    align_line(page, line_start, x, width, x + at, align);
                    line_start = page.pieces.size();
                    y += line_height;
                    at = 0.0f;
                }
                PagePiece piece = { PieceKind::IMAGE, ImVec2(x + at, y),
                                    ImVec2(x + at + image_width, y + image_height) };
                piece.text = path;
                page.pieces.push_back(std::move(piece));
                at += image_width + style.size * 0.3f;
                y += std::max(image_height - line_height, 0.0f);
                continue;
            }
        }

        uint8_t all = (uint8_t)(span.style | style.style);
        bool is_code = (all & SPAN_CODE) != 0;
        ImFont* font = font_for(writer, all);
        float size = is_code ? style.size * CODE_SIZE : style.size;
        ImU32 color = link >= 0                   ? colors.link
                      : is_code                   ? colors.code_text
                      : (span.style & SPAN_IMAGE) ? colors.text_dim
                                                  : style.color;
        std::string text = (span.style & SPAN_IMAGE) ? "[" + span.text + "]" : span.text;
        size_t from = 0;
        while (from < text.size())
        {
            if (text[from] == '\n')
            {
                align_line(page, line_start, x, width, x + at, align);
                line_start = page.pieces.size();
                y += line_height;
                at = 0.0f;
                from++;
                continue;
            }

            // As many words as fit, as one piece
            size_t end = from;
            float piece_width = 0.0f;
            while (end < text.size() && text[end] != '\n')
            {
                size_t next = next_word(text, end);
                float with_next = text_width(font, size, text.c_str() + from, text.c_str() + next);
                size_t shown = next;
                while (shown > from && text[shown - 1] == ' ')
                {
                    shown--;
                }
                float visible = text_width(font, size, text.c_str() + from, text.c_str() + shown);
                if (at + visible > width && (at > 0.0f || end > from))
                {
                    break;
                }
                end = next;
                piece_width = with_next;
            }
            if (end == from)
            {
                align_line(page, line_start, x, width, x + at, align);
                line_start = page.pieces.size();
                y += line_height;
                at = 0.0f;
                from = std::min(text.find_first_not_of(' ', from), text.size());
                continue;
            }
            float top = y + floorf((line_height - size) / 2.0f);
            top += is_code ? floorf(size * 0.1f) : 0.0f; // onto the line of the text around it
            if (is_code)
            {
                page.pieces.push_back({ PieceKind::FILL, ImVec2(x + at - 2.0f, top),
                                        ImVec2(x + at + piece_width + 2.0f, top + size),
                                        colors.list });
            }
            PagePiece piece = { PieceKind::TEXT,
                                ImVec2(x + at, top),
                                ImVec2(x + at + piece_width, top + size),
                                color,
                                font,
                                size,
                                text.substr(from, end - from),
                                link,
                                (all & SPAN_STRIKE) != 0 };
            page.pieces.push_back(std::move(piece));
            at += piece_width;
            from = end;
        }
    }
    align_line(page, line_start, x, width, x + at, align);
    return y + line_height;
}

// Move the pieces of a finished line to the middle or the right of its cell.
static void align_line(Page& page, size_t first, float x, float width, float end, CellAlign align)
{
    float free = std::max(x + width - end, 0.0f);
    float shift = align == CellAlign::RIGHT    ? free
                  : align == CellAlign::CENTER ? free / 2.0f
                                               : 0.0f;
    for (size_t i = first; i < page.pieces.size() && shift > 0.0f; i++)
    {
        page.pieces[i].min.x += shift;
        page.pieces[i].max.x += shift;
    }
}

static float spans_width(const Writer& writer, const std::vector<Span>& spans,
                         const TextStyle& style)
{
    float width = 0.0f;
    for (const Span& span : spans)
    {
        uint8_t all = (uint8_t)(span.style | style.style);
        float size = all & SPAN_CODE ? style.size * CODE_SIZE : style.size;
        width += span.style & SPAN_IMAGE
                     ? (float)span.width * writer.unit
                     : text_width(font_for(writer, all), size, span.text.c_str(), nullptr);
    }
    return width;
}

static ImFont* font_for(const Writer& writer, uint8_t style)
{
    ImFont* normal = ImGui::GetIO().FontDefault;
    if (style & SPAN_CODE)
    {
        return writer.input->code_font;
    }
    bool is_bold = (style & SPAN_BOLD) != 0;
    bool is_italic = (style & SPAN_ITALIC) != 0;
    ImFont* font = is_bold && is_italic ? bold_italic_font
                   : is_bold            ? bold_font
                   : is_italic          ? italic_font
                                        : normal;
    return font != nullptr ? font : normal;
}

static float text_width(ImFont* font, float size, const char* text, const char* end)
{
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text, end).x;
}

// Just past the next word and the spaces after it. Letters outside ASCII count as words of their
// own: Japanese has no spaces to break lines at.
static size_t next_word(const std::string& text, size_t from)
{
    size_t i = from;
    if ((unsigned char)text[i] >= 0x80)
    {
        i++;
        while (i < text.size() && ((unsigned char)text[i] & 0xC0) == 0x80)
        {
            i++;
        }
    }
    else
    {
        while (i < text.size() && text[i] != ' ' && text[i] != '\n' &&
               (unsigned char)text[i] < 0x80)
        {
            i++;
        }
    }
    while (i < text.size() && text[i] == ' ')
    {
        i++;
    }
    return i;
}
