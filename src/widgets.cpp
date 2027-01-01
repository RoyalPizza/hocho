#include "widgets.hpp"

#include "theme.hpp"

#include "imgui_internal.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

constexpr float TAB_HEIGHT = 25.0f;
constexpr float TAB_LINE = 2.0f;
constexpr float TAB_PADDING = 11.0f;
constexpr float BADGE_WIDTH = 13.0f;
constexpr float BADGE_FONT_SIZE = 14.0f;
constexpr float TAB_CROSS = 16.0f; // the room for it, and the dot of a changed file

static ImFont* bold_font = nullptr;

static void draw_icon(ImDrawList* draw, Icon icon, ImVec2 center, ImU32 color);
static void draw_cross(ImDrawList* draw, ImVec2 center, float size, ImU32 color);
static ImU32 with_alpha(ImU32 color, ImU32 alpha);

void widgets_set_bold_font(ImFont* font)
{
    bold_font = font;
}

float scaled(float size)
{
    return size * ImGui::GetStyle().FontScaleDpi;
}

bool icon_button(const char* id, Icon icon, bool is_on, const char* tooltip, ImU32 color)
{
    const ThemeColors& colors = theme_colors();
    float size = ImGui::GetFrameHeight();
    bool is_clicked = ImGui::InvisibleButton(id, ImVec2(size, size));
    bool is_hovered = ImGui::IsItemHovered();
    ImVec2 min = ImGui::GetItemRectMin();
    ImVec2 max = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float rounding = ImGui::GetStyle().FrameRounding;
    if (is_on)
    {
        draw->AddRectFilled(min, max, colors.tab_active, rounding);
    }
    else if (is_hovered)
    {
        draw->AddRectFilled(min, max, colors.row_hover, rounding);
    }
    color = color != 0 ? color : is_on || is_hovered ? colors.text : colors.text_dim;
    draw_icon(draw, icon, ImVec2((min.x + max.x) / 2.0f, (min.y + max.y) / 2.0f), color);
    ImGui::SetItemTooltip("%s", tooltip);
    return is_clicked;
}

float tab_strip_height()
{
    return floorf(scaled(TAB_HEIGHT)) + floorf(scaled(TAB_LINE));
}

TabStripResult tab_strip(const char* id, const std::vector<TabItem>& items, int active,
                         bool is_focused, bool can_close, bool is_revealing, float& scroll,
                         float keep_free)
{
    const ThemeColors& colors = theme_colors();
    TabStripResult result;
    ImGui::PushID(id);
    ImVec2 min = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x - keep_free;
    float height = floorf(scaled(TAB_HEIGHT));
    float line = floorf(scaled(TAB_LINE));
    float cross = can_close ? scaled(TAB_CROSS) : 0.0f;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImU32 active_color = is_focused ? colors.tab_active : colors.tab_inactive;
    const ImGuiIO& io = ImGui::GetIO();

    std::vector<float> starts;
    float total = 0.0f;
    for (const TabItem& item : items)
    {
        starts.push_back(total);
        total +=
            floorf(ImGui::CalcTextSize(item.label.c_str()).x + scaled(TAB_PADDING) * 2.0f + cross);
    }
    starts.push_back(total);

    ImRect area(min, ImVec2(min.x + width, min.y + height));
    if (area.Contains(io.MousePos) && ImGui::IsWindowHovered())
    {
        scroll -= (io.MouseWheel + io.MouseWheelH) * scaled(60.0f);
    }
    if (is_revealing && active >= 0 && active < (int)items.size())
    {
        scroll = std::min(scroll, starts[(size_t)active]);
        scroll = std::max(scroll, starts[(size_t)active + 1] - width);
    }
    scroll = floorf(std::clamp(scroll, 0.0f, std::max(total - width, 0.0f)));

    ImGui::PushClipRect(area.Min, area.Max, true);
    for (int i = 0; i < (int)items.size(); i++)
    {
        const TabItem& item = items[(size_t)i];
        ImVec2 tab_min(min.x + starts[(size_t)i] - scroll, min.y);
        ImVec2 tab_max(min.x + starts[(size_t)i + 1] - scroll, min.y + height);
        if (tab_max.x < area.Min.x || tab_min.x > area.Max.x)
        {
            continue;
        }
        ImGui::SetCursorScreenPos(tab_min);
        ImGui::PushID(item.id);
        ImGui::InvisibleButton("##tab", ImVec2(tab_max.x - tab_min.x, height),
                               ImGuiButtonFlags_MouseButtonLeft |
                                   ImGuiButtonFlags_MouseButtonMiddle |
                                   ImGuiButtonFlags_PressedOnClick);
        bool is_hovered = ImGui::IsItemHovered();
        bool is_open = i == active;
        ImVec2 cross_center(tab_max.x - scaled(TAB_PADDING) + scaled(2.0f) - cross / 2.0f,
                            (tab_min.y + tab_max.y) / 2.0f);
        bool is_on_cross =
            can_close && is_hovered && fabsf(io.MousePos.x - cross_center.x) < cross / 2.0f;

        if (is_hovered && can_close &&
            (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) ||
             (is_on_cross && ImGui::IsMouseClicked(ImGuiMouseButton_Left))))
        {
            result.closed = i;
        }
        else if (is_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        {
            result.clicked = i;
        }
        else if (ImGui::IsItemActive() && can_close && ImGui::IsMouseDragging(0))
        {
            // Past the middle of a neighbour, they change places
            float x = io.MousePos.x - min.x + scroll;
            bool is_left = i > 0 && x < (starts[(size_t)i - 1] + starts[(size_t)i]) / 2.0f;
            bool is_right = i + 1 < (int)items.size() &&
                            x > (starts[(size_t)i + 1] + starts[(size_t)i + 2]) / 2.0f;
            result.moved_from = is_left || is_right ? i : -1;
            result.moved_to = is_left ? i - 1 : is_right ? i + 1 : -1;
        }

        if (is_open || is_hovered)
        {
            draw->AddRectFilled(tab_min, tab_max, is_open ? active_color : colors.row_hover);
        }
        float text_y = floorf((tab_min.y + tab_max.y - ImGui::GetTextLineHeight()) / 2.0f);
        bool is_bright = is_open || is_hovered;
        draw->AddText(ImVec2(tab_min.x + scaled(TAB_PADDING), text_y),
                      is_bright ? colors.tab_text : colors.text_dim, item.label.c_str());
        if (can_close && item.is_modified && !is_on_cross)
        {
            draw->AddCircleFilled(cross_center, scaled(3.5f),
                                  is_open ? colors.tab_text : colors.accent);
        }
        else if (can_close && (is_open || is_hovered))
        {
            if (is_on_cross)
            {
                float half = scaled(8.0f);
                draw->AddRectFilled(ImVec2(cross_center.x - half, cross_center.y - half),
                                    ImVec2(cross_center.x + half, cross_center.y + half),
                                    with_alpha(colors.text, 40));
            }
            draw_cross(draw, cross_center, scaled(3.5f),
                       is_on_cross ? colors.tab_text : with_alpha(colors.tab_text, 150));
        }
        if (!item.tooltip.empty())
        {
            ImGui::SetItemTooltip("%s", item.tooltip.c_str());
        }
        ImGui::PopID();
    }
    ImGui::PopClipRect();
    draw->AddRectFilled(ImVec2(min.x, min.y + height),
                        ImVec2(min.x + width + keep_free, min.y + height + line), active_color);
    ImGui::SetCursorScreenPos(ImVec2(min.x, min.y));
    ImGui::Dummy(ImVec2(width, height + line));
    ImGui::PopID();
    return result;
}

void draw_arrow(ImDrawList* draw, ImVec2 center, bool is_open)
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

void draw_folder(ImDrawList* draw, ImVec2 left)
{
    float unit = scaled(1.0f);
    ImVec2 top(floorf(left.x), floorf(left.y - 4.0f * unit));
    ImU32 color = theme_colors().folder;
    ImU32 edge = theme_colors().folder_edge;
    draw->AddRectFilled(ImVec2(top.x + 4.0f * unit, top.y - unit),
                        ImVec2(top.x + 10.0f * unit, top.y + 2.0f * unit), color);
    draw->AddRectFilled(ImVec2(top.x, top.y + unit),
                        ImVec2(top.x + 12.0f * unit, top.y + 10.0f * unit), edge);
    draw->AddRectFilled(ImVec2(top.x + unit, top.y + unit),
                        ImVec2(top.x + 11.0f * unit, top.y + 9.0f * unit), color);
}

void draw_badge(ImDrawList* draw, ImVec2 left, const std::string& badge)
{
    // As in 10x: a square with a dark edge, and a white c or h in it. Others are a page of text
    const ThemeColors& colors = theme_colors();
    float unit = std::max(1.0f, floorf(scaled(1.0f)));
    float size = floorf(scaled(BADGE_WIDTH));
    ImVec2 min(floorf(left.x), floorf(left.y - size / 2.0f + 0.5f));
    ImVec2 max(min.x + size, min.y + size);
    ImVec2 inner(min.x + unit, min.y + unit);
    ImVec2 inner_end(max.x - unit, max.y - unit);
    draw->AddRectFilled(min, max, IM_COL32_BLACK);
    if (badge.empty())
    {
        draw->AddRectFilled(inner, inner_end, IM_COL32_WHITE);
        for (int i = 0; i < 3; i++)
        {
            float y = inner.y + floorf(scaled(2.0f + 3.0f * (float)i));
            float end = inner_end.x - (i == 1 ? 4.0f : 2.0f) * unit;
            draw->AddRectFilled(ImVec2(inner.x + 2.0f * unit, y), ImVec2(end, y + unit),
                                IM_COL32_BLACK);
        }
        return;
    }
    bool is_header = badge[0] == 'H';
    draw->AddRectFilled(inner, inner_end, is_header ? colors.header_file : colors.source_file);
    const char* letter = is_header ? "h" : "c";
    ImFont* font = bold_font != nullptr ? bold_font : ImGui::GetFont();
    float font_size = scaled(BADGE_FONT_SIZE);
    float width = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, letter).x;
    draw->AddText(font, font_size,
                  ImVec2(floorf((min.x + max.x - width) / 2.0f + 0.5f),
                         floorf((min.y + max.y - font_size) / 2.0f) - unit),
                  IM_COL32_WHITE, letter);
}

float badge_width()
{
    return scaled(BADGE_WIDTH);
}

// A kitchen knife, point down to the left. tools/make_icon.py draws the same shape.
void draw_logo(ImDrawList* draw, ImVec2 min, float size)
{
    const ThemeColors& colors = theme_colors();
    float unit = size / 16.0f;
    const ImVec2 blade[] = { ImVec2(min.x + 1.0f * unit, min.y + 14.0f * unit),
                             ImVec2(min.x + 2.2f * unit, min.y + 9.0f * unit),
                             ImVec2(min.x + 9.6f * unit, min.y + 2.6f * unit),
                             ImVec2(min.x + 12.2f * unit, min.y + 5.8f * unit) };
    draw->AddConvexPolyFilled(blade, 4, colors.text);
    draw->AddLine(ImVec2(min.x + 11.6f * unit, min.y + 3.6f * unit),
                  ImVec2(min.x + 14.6f * unit, min.y + 1.0f * unit), colors.accent, 3.0f * unit);
}

const char* file_badge(const std::string& extension)
{
    struct Badge
    {
        const char* extension;
        const char* text;
    };
    constexpr Badge BADGES[] = { { "c", "C" },    { "h", "H" },     { "cpp", "C++" },
                                 { "cc", "C++" }, { "cxx", "C++" }, { "hpp", "H++" },
                                 { "hh", "H++" }, { "hxx", "H++" } };
    for (const Badge& badge : BADGES)
    {
        if (extension == badge.extension)
        {
            return badge.text;
        }
    }
    return "";
}

void draw_tree_arrow(ImDrawList* draw, ImVec2 center, bool is_open)
{
    float unit = scaled(1.0f);
    ImU32 color = theme_colors().text;
    if (is_open)
    {
        draw->AddTriangleFilled(ImVec2(center.x + 3.0f * unit, center.y - 4.0f * unit),
                                ImVec2(center.x + 3.0f * unit, center.y + 3.5f * unit),
                                ImVec2(center.x - 4.5f * unit, center.y + 3.5f * unit), color);
        return;
    }
    draw->AddTriangle(ImVec2(center.x - 2.0f * unit, center.y - 4.5f * unit),
                      ImVec2(center.x + 2.5f * unit, center.y),
                      ImVec2(center.x - 2.0f * unit, center.y + 4.5f * unit), color);
}

static void draw_icon(ImDrawList* draw, Icon icon, ImVec2 center, ImU32 color)
{
    float unit = scaled(1.0f);
    switch (icon)
    {
        case Icon::CLOSE:
            draw_cross(draw, center, 4.0f * unit, color);
            return;

        case Icon::UP:
        case Icon::DOWN:
        {
            float tip = icon == Icon::UP ? -2.5f * unit : 2.5f * unit;
            const ImVec2 points[] = { ImVec2(center.x - 4.5f * unit, center.y - tip),
                                      ImVec2(center.x, center.y + tip),
                                      ImVec2(center.x + 4.5f * unit, center.y - tip) };
            draw->AddPolyline(points, 3, color, 0, 1.5f * unit);
            return;
        }

        case Icon::PLAY:
            draw->AddTriangleFilled(ImVec2(center.x - 3.5f * unit, center.y - 5.0f * unit),
                                    ImVec2(center.x + 5.0f * unit, center.y),
                                    ImVec2(center.x - 3.5f * unit, center.y + 5.0f * unit), color);
            return;

        case Icon::STOP:
            draw->AddRectFilled(ImVec2(center.x - 4.5f * unit, center.y - 4.5f * unit),
                                ImVec2(center.x + 4.5f * unit, center.y + 4.5f * unit), color);
            return;

        case Icon::PREVIEW:
        {
            // An eye
            constexpr float HALF = 0.9f; // of each lid's arc, in radians
            float radius = 8.0f * unit;
            float drop = radius * cosf(HALF);
            draw->PathArcTo(ImVec2(center.x, center.y + drop), radius, -IM_PI / 2.0f - HALF,
                            -IM_PI / 2.0f + HALF, 12);
            draw->PathStroke(color, 0, 1.4f * unit);
            draw->PathArcTo(ImVec2(center.x, center.y - drop), radius, IM_PI / 2.0f - HALF,
                            IM_PI / 2.0f + HALF, 12);
            draw->PathStroke(color, 0, 1.4f * unit);
            draw->AddCircleFilled(center, 2.0f * unit, color);
            return;
        }

        case Icon::MATCH_CASE:
        case Icon::WHOLE_WORD:
        {
            const char* text = icon == Icon::MATCH_CASE ? "Aa" : "W";
            ImVec2 size = ImGui::CalcTextSize(text);
            draw->AddText(
                ImVec2(floorf(center.x - size.x / 2.0f), floorf(center.y - size.y / 2.0f)), color,
                text);
            if (icon == Icon::WHOLE_WORD)
            {
                float y = floorf(center.y + size.y / 2.0f) - 1.0f * unit;
                draw->AddLine(ImVec2(center.x - 7.0f * unit, y), ImVec2(center.x + 7.0f * unit, y),
                              color, unit);
            }
            return;
        }
    }
}

static void draw_cross(ImDrawList* draw, ImVec2 center, float size, ImU32 color)
{
    float line = scaled(1.3f);
    draw->AddLine(ImVec2(center.x - size, center.y - size),
                  ImVec2(center.x + size, center.y + size), color, line);
    draw->AddLine(ImVec2(center.x - size, center.y + size),
                  ImVec2(center.x + size, center.y - size), color, line);
}

static ImU32 with_alpha(ImU32 color, ImU32 alpha)
{
    return (color & 0x00FFFFFF) | (alpha << IM_COL32_A_SHIFT);
}
