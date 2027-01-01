#include "theme.hpp"

#include <cstdint>

// A theme's colours as 0xRRGGBB. The first part is from dev-standards/themes/themes.md.
struct Palette
{
    const char* name = "";
    const char* key = "";
    bool is_light = false;
    uint32_t window = 0;
    uint32_t panel = 0;
    uint32_t title_bar = 0;
    uint32_t frame = 0;
    uint32_t frame_hover = 0;
    uint32_t border = 0;
    uint32_t text = 0;
    uint32_t text_disabled = 0;
    uint32_t accent = 0;
    uint32_t accent_soft = 0;
    uint32_t tab = 0;
    uint32_t tab_selected = 0;
    float rounding = 0.0f;

    uint32_t keyword = 0;
    uint32_t type = 0;
    uint32_t function = 0;
    uint32_t number = 0;
    uint32_t string = 0;
    uint32_t directive = 0;
    uint32_t macro = 0;
    uint32_t error = 0;
    uint32_t warning = 0;
};

// Indexed by Theme. Matsuri's code is coloured like its lanterns.
constexpr Palette PALETTES[THEME_COUNT] = {
    { .name = "Matsuri",
      .key = "matsuri",
      .window = 0x1E2235,
      .panel = 0x262B42,
      .title_bar = 0x161A2B,
      .frame = 0x323856,
      .frame_hover = 0x3D4466,
      .border = 0x3A4062,
      .text = 0xF6EEDF,
      .text_disabled = 0x8D93B0,
      .accent = 0xFF5A3C,
      .accent_soft = 0x5B3048,
      .tab = 0x363D63,
      .tab_selected = 0x505A8F,
      .rounding = 8.0f,
      .keyword = 0xB99AFF,
      .type = 0x35C9C9,
      .function = 0xFFE14D,
      .number = 0xFFB627,
      .string = 0x6BD68A,
      .directive = 0xFF8A70,
      .macro = 0xFF8A70,
      .error = 0xFF5A3C,
      .warning = 0xFFB627 },
    { .name = "Graphite",
      .key = "graphite",
      .window = 0x202020,
      .panel = 0x1A1A1A,
      .title_bar = 0x1A1A1A,
      .frame = 0x2D2D2D,
      .frame_hover = 0x383838,
      .border = 0x303030,
      .text = 0xE6E6E6,
      .text_disabled = 0x8C8C8C,
      .accent = 0x4C8DF6,
      .accent_soft = 0x2E3F5C,
      .tab = 0x1A1A1A,
      .tab_selected = 0x2B2B2B,
      .rounding = 6.0f,
      .keyword = 0x66B3FF,
      .type = 0x5FD1C0,
      .function = 0xE8D28A,
      .number = 0xD9A06B,
      .string = 0x8CCB78,
      .directive = 0xC08FD6,
      .macro = 0xC08FD6,
      .error = 0xFF6666,
      .warning = 0xE6B333 },
    { .name = "Daylight",
      .key = "daylight",
      .is_light = true,
      .window = 0xF3F3F3,
      .panel = 0xFBFBFB,
      .title_bar = 0xEBEBEB,
      .frame = 0xFFFFFF,
      .frame_hover = 0xEDEDED,
      .border = 0xDCDCDC,
      .text = 0x1B1B1B,
      .text_disabled = 0x767676,
      .accent = 0x0067C0,
      .accent_soft = 0xD6E6F7,
      .tab = 0xF3F3F3,
      .tab_selected = 0xFFFFFF,
      .rounding = 6.0f,
      .keyword = 0x1A4FC4,
      .type = 0x0B7285,
      .function = 0x7A4B00,
      .number = 0xA8480A,
      .string = 0x1A7F1A,
      .directive = 0x8430A8,
      .macro = 0x8430A8,
      .error = 0xCC1A1A,
      .warning = 0xA86A00 },
    { .name = "Washi",
      .key = "washi",
      .is_light = true,
      .window = 0xF4EFE6,
      .panel = 0xFAF7F1,
      .title_bar = 0xEBE3D5,
      .frame = 0xFFFDF9,
      .frame_hover = 0xEFE7DA,
      .border = 0xDCD2C2,
      .text = 0x2B2622,
      .text_disabled = 0x857B70,
      .accent = 0xB8292F,
      .accent_soft = 0xF1D6D2,
      .tab = 0xF4EFE6,
      .tab_selected = 0xFFFDF9,
      .rounding = 4.0f,
      .keyword = 0x2F5F8F,
      .type = 0x2E7468,
      .function = 0x8A5A00,
      .number = 0xA8540A,
      .string = 0x3F7D3A,
      .directive = 0x8E3FA0,
      .macro = 0x8E3FA0,
      .error = 0xB8292F,
      .warning = 0xA8650A },
};

constexpr float FRAME_PADDING_X = 8.0f;
constexpr float FRAME_PADDING_Y = 5.0f;
constexpr float ITEM_SPACING_X = 8.0f;
constexpr float ITEM_SPACING_Y = 6.0f;
constexpr float WINDOW_PADDING = 14.0f;
constexpr float MODAL_DIM = 0.35f;
constexpr float SCROLLBAR_GRAB_MIX = 0.3f;
constexpr float CURRENT_LINE_MIX = 0.45f; // from the background toward the fields' colour
constexpr float SELECTION_MIX = 0.28f;    // from the background toward the accent
constexpr float SELECTION_INACTIVE_MIX = 0.14f;
constexpr float MATCH_MIX = 0.3f;
constexpr float LINE_NUMBER_MIX = 0.6f;
constexpr float PUNCTUATION_MIX = 0.75f;

static ThemeColors colors;

static void apply_palette(const Palette& palette, ImGuiStyle& style);
static ImVec4 rgb(uint32_t value);
static ImVec4 mix(ImVec4 a, ImVec4 b, float t);
static ImU32 mix_u32(uint32_t a, uint32_t b, float t);

const char* theme_name(Theme theme)
{
    return PALETTES[(int)theme].name;
}

const char* theme_key(Theme theme)
{
    return PALETTES[(int)theme].key;
}

bool theme_from_key(const std::string& key, Theme& theme)
{
    for (int i = 0; i < THEME_COUNT; i++)
    {
        if (key == PALETTES[i].key)
        {
            theme = (Theme)i;
            return true;
        }
    }
    return false;
}

void theme_apply(Theme theme, float dpi_scale)
{
    const Palette& palette = PALETTES[(int)theme];
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle(); // reset first so scaling never compounds
    apply_palette(palette, style);
    style.ScaleAllSizes(dpi_scale);
    style.FontScaleDpi = dpi_scale;

    uint32_t background = palette.is_light ? palette.frame : palette.window;
    colors = ThemeColors{};
    colors.is_light = palette.is_light;
    colors.title_bar = mix_u32(palette.title_bar, palette.title_bar, 0.0f);
    colors.code_background = mix_u32(background, background, 0.0f);
    colors.current_line = mix_u32(background, palette.frame_hover, CURRENT_LINE_MIX);
    colors.selection = mix_u32(background, palette.accent, SELECTION_MIX);
    colors.selection_inactive = mix_u32(background, palette.accent, SELECTION_INACTIVE_MIX);
    colors.match = mix_u32(background, palette.warning, MATCH_MIX);
    colors.line_number = mix_u32(background, palette.text_disabled, LINE_NUMBER_MIX);
    colors.line_number_current = mix_u32(palette.text, palette.text, 0.0f);
    colors.cursor = mix_u32(palette.accent, palette.accent, 0.0f);
    colors.text = mix_u32(palette.text, palette.text, 0.0f);
    colors.text_dim = mix_u32(palette.text_disabled, palette.text_disabled, 0.0f);
    colors.border = mix_u32(palette.border, palette.border, 0.0f);
    colors.panel = mix_u32(palette.panel, palette.panel, 0.0f);
    colors.row_hover = mix_u32(palette.panel, palette.frame_hover, 0.6f);
    colors.folder = mix_u32(palette.panel, palette.warning, 0.75f);
    colors.folder_dark = mix_u32(palette.panel, palette.warning, 0.45f);
    colors.accent = colors.cursor;
    colors.error = mix_u32(palette.error, palette.error, 0.0f);
    colors.warning = mix_u32(palette.warning, palette.warning, 0.0f);
    colors.success = mix_u32(palette.string, palette.string, 0.0f);
    colors.keyword = mix_u32(palette.keyword, palette.keyword, 0.0f);
    colors.type = mix_u32(palette.type, palette.type, 0.0f);
    colors.function = mix_u32(palette.function, palette.function, 0.0f);
    colors.number = mix_u32(palette.number, palette.number, 0.0f);
    colors.string = colors.success;
    colors.comment = colors.text_dim;
    colors.directive = mix_u32(palette.directive, palette.directive, 0.0f);
    colors.macro = mix_u32(palette.macro, palette.macro, 0.0f);
    colors.punctuation = mix_u32(background, palette.text, PUNCTUATION_MIX);
}

const ThemeColors& theme_colors()
{
    return colors;
}

ImU32 theme_token_color(TokenKind kind)
{
    switch (kind)
    {
        case TokenKind::IDENTIFIER:
            return colors.text;
        case TokenKind::KEYWORD:
            return colors.keyword;
        case TokenKind::TYPE_KEYWORD:
            return colors.type;
        case TokenKind::NUMBER:
            return colors.number;
        case TokenKind::STRING:
        case TokenKind::CHARACTER:
            return colors.string;
        case TokenKind::COMMENT:
            return colors.comment;
        case TokenKind::DIRECTIVE:
            return colors.directive;
        case TokenKind::PUNCTUATION:
            return colors.punctuation;
    }
    return colors.text;
}

static void apply_palette(const Palette& palette, ImGuiStyle& style)
{
    if (palette.is_light)
    {
        ImGui::StyleColorsLight(&style);
    }
    else
    {
        ImGui::StyleColorsDark(&style);
    }

    style.WindowRounding = 0.0f;
    style.ChildRounding = 0.0f;
    style.FrameRounding = palette.rounding;
    style.PopupRounding = palette.rounding;
    style.GrabRounding = palette.rounding;
    style.TabRounding = palette.rounding;
    style.ScrollbarRounding = palette.rounding;
    style.FramePadding = ImVec2(FRAME_PADDING_X, FRAME_PADDING_Y);
    style.ItemSpacing = ImVec2(ITEM_SPACING_X, ITEM_SPACING_Y);
    style.WindowPadding = ImVec2(WINDOW_PADDING, WINDOW_PADDING);
    style.FrameBorderSize = palette.is_light ? 1.0f : 0.0f;
    style.PopupBorderSize = 1.0f;
    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.TabBorderSize = 0.0f;

    ImVec4* set = style.Colors;
    ImVec4 accent = rgb(palette.accent);
    ImVec4 soft = rgb(palette.accent_soft);
    ImVec4 frame = rgb(palette.frame);
    ImVec4 hover = rgb(palette.frame_hover);
    ImVec4 border = rgb(palette.border);
    ImVec4 window = rgb(palette.window);
    ImVec4 panel = rgb(palette.panel);
    ImVec4 none = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    ImVec4 tab = rgb(palette.tab);
    ImVec4 tab_selected = rgb(palette.tab_selected);

    set[ImGuiCol_Text] = rgb(palette.text);
    set[ImGuiCol_TextDisabled] = rgb(palette.text_disabled);
    set[ImGuiCol_WindowBg] = window;
    set[ImGuiCol_ChildBg] = panel;
    set[ImGuiCol_PopupBg] = panel;
    set[ImGuiCol_Border] = border;
    set[ImGuiCol_BorderShadow] = none;
    set[ImGuiCol_FrameBg] = frame;
    set[ImGuiCol_FrameBgHovered] = hover;
    set[ImGuiCol_FrameBgActive] = hover;
    set[ImGuiCol_TitleBg] = window;
    set[ImGuiCol_TitleBgActive] = window;
    set[ImGuiCol_TitleBgCollapsed] = window;
    set[ImGuiCol_MenuBarBg] = rgb(palette.title_bar);
    set[ImGuiCol_ScrollbarBg] = none;
    set[ImGuiCol_ScrollbarGrab] = mix(border, rgb(palette.text_disabled), SCROLLBAR_GRAB_MIX);
    set[ImGuiCol_ScrollbarGrabHovered] = rgb(palette.text_disabled);
    set[ImGuiCol_ScrollbarGrabActive] = accent;
    set[ImGuiCol_CheckMark] = accent;
    set[ImGuiCol_SliderGrab] = accent;
    set[ImGuiCol_SliderGrabActive] = accent;
    set[ImGuiCol_Button] = frame;
    set[ImGuiCol_ButtonHovered] = hover;
    set[ImGuiCol_ButtonActive] = soft;
    set[ImGuiCol_Header] = soft;
    set[ImGuiCol_HeaderHovered] = hover;
    set[ImGuiCol_HeaderActive] = soft;
    set[ImGuiCol_Separator] = border;
    set[ImGuiCol_SeparatorHovered] = accent;
    set[ImGuiCol_SeparatorActive] = accent;
    set[ImGuiCol_ResizeGrip] = none;
    set[ImGuiCol_InputTextCursor] = rgb(palette.text);
    set[ImGuiCol_Tab] = tab;
    set[ImGuiCol_TabHovered] = palette.is_light ? hover : tab_selected;
    set[ImGuiCol_TabSelected] = tab_selected;
    set[ImGuiCol_TabSelectedOverline] = accent;
    set[ImGuiCol_TabDimmed] = tab;
    set[ImGuiCol_TabDimmedSelected] = tab_selected;
    set[ImGuiCol_TabDimmedSelectedOverline] = accent;
    set[ImGuiCol_TextLink] = accent;
    set[ImGuiCol_TextSelectedBg] = soft;
    set[ImGuiCol_DragDropTarget] = accent;
    set[ImGuiCol_NavCursor] = accent;
    set[ImGuiCol_ModalWindowDimBg] = ImVec4(0.0f, 0.0f, 0.0f, MODAL_DIM);
}

static ImVec4 rgb(uint32_t value)
{
    return ImVec4((float)((value >> 16) & 0xFF) / 255.0f, (float)((value >> 8) & 0xFF) / 255.0f,
                  (float)(value & 0xFF) / 255.0f, 1.0f);
}

static ImVec4 mix(ImVec4 a, ImVec4 b, float t)
{
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, 1.0f);
}

static ImU32 mix_u32(uint32_t a, uint32_t b, float t)
{
    return ImGui::ColorConvertFloat4ToU32(mix(rgb(a), rgb(b), t));
}
