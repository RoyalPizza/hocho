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

    // 0: worked out from the ones above
    uint32_t code_background = 0;
    uint32_t code_text = 0;
    uint32_t current_line = 0;
    uint32_t selection = 0;
    uint32_t selection_text = 0;
    uint32_t match = 0;
    uint32_t symbol_highlight = 0;
    uint32_t bracket_highlight = 0;
    uint32_t cursor = 0;
    uint32_t line_number = 0;
    uint32_t comment = 0;
    uint32_t punctuation = 0;
    uint32_t type_keyword = 0;
    uint32_t enum_type = 0;
    uint32_t enum_value = 0;
    uint32_t type_alias = 0;
    uint32_t name_space = 0;
    uint32_t member_function = 0;
    uint32_t variable = 0;
    uint32_t member = 0;
    uint32_t list = 0;
    uint32_t list_selected = 0;
    uint32_t tab_active = 0;
    uint32_t tab_inactive = 0;
    uint32_t menu = 0;
    uint32_t menu_highlight = 0;
    uint32_t scrollbar = 0;
    uint32_t source_file = 0;
    uint32_t header_file = 0;
    uint32_t folder = 0;
    uint32_t success = 0;
    uint32_t tree_selected = 0;
    uint32_t heading = 0;
    uint32_t bold = 0;
    uint32_t italic = 0;
    uint32_t link = 0;
    uint32_t code_text_mark = 0;
    uint32_t quote = 0;
    uint32_t list_mark = 0;
    uint32_t button = 0;
};

// Indexed by Theme. Sunset has the values of the scheme of that name that comes with the 10x
// editor. Matsuri's code is coloured like its lanterns.
constexpr Palette PALETTES[THEME_COUNT] = {
    { .name = "Sunset",
      .key = "sunset",
      .window = 0x2F2D28,
      .panel = 0x2F2D28,
      .title_bar = 0x2F2D28,
      .frame = 0x1E1D1A,
      .frame_hover = 0x45423A,
      .border = 0x45433C,
      .text = 0xE6E4DF,
      .text_disabled = 0x8F8C84,
      .accent = 0xC8883A,
      .accent_soft = 0x2B537D,
      .tab = 0x2F2D28,
      .tab_selected = 0x9C6B17,
      .rounding = 0.0f,
      .keyword = 0x73BEDC,
      .type = 0xE7857C,
      .function = 0xFFC882,
      .number = 0xC8C8C8,
      .string = 0xC8D2DC,
      .directive = 0xAABE8C,
      .macro = 0xAABE8C,
      .error = 0xF0605A,
      .warning = 0xE6C86E,
      .code_background = 0x222222,
      .code_text = 0xD0D0D0,
      .current_line = 0x3B2F26,
      .selection = 0xDCDC5A,
      .selection_text = 0x010101,
      .match = 0x5F5819,
      .symbol_highlight = 0x551E14,
      .bracket_highlight = 0x57572D,
      .cursor = 0xFFFFC8,
      .line_number = 0x646464,
      .comment = 0x969696,
      .punctuation = 0xC8C8C8,
      .type_keyword = 0x73BEDC,
      .enum_type = 0xB477B9,
      .enum_value = 0xE6AAC8,
      .type_alias = 0x82DCF4,
      .name_space = 0xC8AADC,
      .member_function = 0xF9A768,
      .variable = 0xA5DCFF,
      .member = 0x88A8F8,
      .list = 0x1B1A18,
      .list_selected = 0x2B537D,
      .tab_active = 0x9C6B17,
      .tab_inactive = 0x535346,
      .menu = 0x231E14,
      .menu_highlight = 0xB47828,
      .scrollbar = 0x505050,
      .source_file = 0x78AAF0,
      .header_file = 0x5078AA,
      .folder = 0xFFDB4F,
      .success = 0x8CC265,
      .tree_selected = 0x1957AE,
      .heading = 0xFF8000,
      .bold = 0x78B4FF,
      .italic = 0xFFFF00,
      .link = 0x6FA8FF,
      .code_text_mark = 0x96FFFF,
      .quote = 0xFFC8AA,
      .list_mark = 0xFFFFA0,
      .button = 0x45423A },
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
constexpr float FRAME_PADDING_Y = 4.0f;
constexpr float ITEM_SPACING_X = 8.0f;
constexpr float ITEM_SPACING_Y = 5.0f;
constexpr float WINDOW_PADDING = 12.0f;
constexpr float SCROLLBAR_SIZE = 12.0f;
constexpr float MODAL_DIM = 0.35f;
constexpr float SCROLLBAR_GRAB_MIX = 0.3f;
constexpr float CURRENT_LINE_MIX = 0.45f; // from the background toward the fields' colour
constexpr float SELECTION_MIX = 0.28f;    // from the background toward the accent
constexpr float SELECTION_INACTIVE_MIX = 0.14f;
constexpr float MATCH_MIX = 0.3f;
constexpr float LINE_NUMBER_MIX = 0.6f;
constexpr float PUNCTUATION_MIX = 0.75f;
constexpr float SYMBOL_MIX = 0.2f;
constexpr float INDENT_LINE_MIX = 0.1f;

static ThemeColors colors;

static void apply_palette(const Palette& palette, ImGuiStyle& style);
static ImVec4 rgb(uint32_t value);
static ImVec4 mix(ImVec4 a, ImVec4 b, float t);
static ImU32 mix_u32(uint32_t a, uint32_t b, float t);
static ImU32 solid(uint32_t value);
static uint32_t or_else(uint32_t value, uint32_t fallback);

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

    uint32_t background =
        or_else(palette.code_background, palette.is_light ? palette.frame : palette.window);
    uint32_t text = or_else(palette.code_text, palette.text);
    colors = ThemeColors{};
    colors.is_light = palette.is_light;
    colors.title_bar = solid(palette.title_bar);
    colors.code_background = solid(background);
    colors.margin = colors.code_background;
    colors.current_line = palette.current_line != 0
                              ? solid(palette.current_line)
                              : mix_u32(background, palette.frame_hover, CURRENT_LINE_MIX);
    colors.selection = palette.selection != 0 ? solid(palette.selection)
                                              : mix_u32(background, palette.accent, SELECTION_MIX);
    colors.selection_text = palette.selection_text != 0 ? solid(palette.selection_text) : 0;
    colors.selection_inactive = mix_u32(background, palette.accent, SELECTION_INACTIVE_MIX);
    colors.match = palette.match != 0 ? solid(palette.match)
                                      : mix_u32(background, palette.warning, MATCH_MIX);
    colors.symbol_highlight = palette.symbol_highlight != 0
                                  ? solid(palette.symbol_highlight)
                                  : mix_u32(background, palette.accent, SYMBOL_MIX);
    colors.bracket_highlight = palette.bracket_highlight != 0
                                   ? solid(palette.bracket_highlight)
                                   : mix_u32(background, palette.warning, SYMBOL_MIX);
    colors.indent_line = mix_u32(background, text, INDENT_LINE_MIX);
    colors.line_number = palette.line_number != 0
                             ? solid(palette.line_number)
                             : mix_u32(background, palette.text_disabled, LINE_NUMBER_MIX);
    colors.line_number_current = solid(text);
    colors.cursor = solid(or_else(palette.cursor, palette.accent));
    colors.text = solid(palette.text);
    colors.text_dim = solid(palette.text_disabled);
    colors.border = solid(palette.border);
    colors.panel = solid(palette.panel);
    colors.row_hover = mix_u32(palette.panel, palette.frame_hover, 0.6f);
    colors.accent = solid(palette.accent);
    colors.error = solid(palette.error);
    colors.warning = solid(palette.warning);
    colors.success = solid(or_else(palette.success, palette.string));
    colors.list = solid(or_else(palette.list, background));
    colors.list_selected = solid(or_else(palette.list_selected, palette.accent_soft));
    colors.tab_active = solid(or_else(palette.tab_active, palette.tab_selected));
    colors.tab_inactive =
        palette.tab_inactive != 0
            ? solid(palette.tab_inactive)
            : mix_u32(palette.panel, or_else(palette.tab_active, palette.tab_selected), 0.5f);
    colors.tab_text = colors.text;
    colors.menu_highlight = solid(or_else(palette.menu_highlight, palette.frame_hover));
    colors.source_file = solid(or_else(palette.source_file, palette.keyword));
    colors.header_file = solid(or_else(palette.header_file, palette.macro));
    colors.folder_edge = mix_u32(palette.panel, or_else(palette.folder, palette.warning), 0.65f);
    colors.tree_selected = solid(or_else(palette.tree_selected, palette.accent_soft));
    colors.tree_title = mix_u32(palette.panel, palette.text, 0.09f);
    colors.folder = solid(or_else(palette.folder, palette.warning));

    colors.keyword = solid(palette.keyword);
    colors.type_keyword = solid(or_else(palette.type_keyword, palette.type));
    colors.type = solid(palette.type);
    colors.enum_type = solid(or_else(palette.enum_type, palette.type));
    colors.enum_value = solid(or_else(palette.enum_value, palette.number));
    colors.type_alias = solid(or_else(palette.type_alias, palette.type));
    colors.name_space = solid(or_else(palette.name_space, palette.type));
    colors.function = solid(palette.function);
    colors.member_function = solid(or_else(palette.member_function, palette.function));
    colors.variable = solid(or_else(palette.variable, text));
    colors.member = solid(or_else(palette.member, text));
    colors.number = solid(palette.number);
    colors.string = solid(palette.string);
    colors.comment = solid(or_else(palette.comment, palette.text_disabled));
    colors.directive = solid(palette.directive);
    colors.macro = solid(palette.macro);
    colors.heading = solid(or_else(palette.heading, palette.accent));
    colors.bold = solid(or_else(palette.bold, palette.keyword));
    colors.italic = solid(or_else(palette.italic, palette.type));
    colors.link = solid(or_else(palette.link, palette.keyword));
    colors.code_text = solid(or_else(palette.code_text_mark, palette.string));
    colors.quote = solid(or_else(palette.quote, palette.text_disabled));
    colors.list_mark = solid(or_else(palette.list_mark, palette.accent));
    colors.punctuation = palette.punctuation != 0 ? solid(palette.punctuation)
                                                  : mix_u32(background, text, PUNCTUATION_MIX);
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
            return colors.variable;
        case TokenKind::KEYWORD:
            return colors.keyword;
        case TokenKind::TYPE_KEYWORD:
            return colors.type_keyword;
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
        case TokenKind::PLAIN:
            return colors.line_number_current;
        case TokenKind::HEADING:
            return colors.heading;
        case TokenKind::BOLD:
            return colors.bold;
        case TokenKind::ITALIC:
            return colors.italic;
        case TokenKind::LINK:
            return colors.link;
        case TokenKind::CODE_TEXT:
            return colors.code_text;
        case TokenKind::QUOTE:
            return colors.quote;
        case TokenKind::LIST_MARK:
            return colors.list_mark;
        case TokenKind::MARK:
            return colors.text_dim;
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
    style.ScrollbarSize = SCROLLBAR_SIZE;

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
    set[ImGuiCol_PopupBg] = rgb(or_else(palette.menu, palette.panel));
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
    set[ImGuiCol_ScrollbarGrab] =
        palette.scrollbar != 0 ? rgb(palette.scrollbar)
                               : mix(border, rgb(palette.text_disabled), SCROLLBAR_GRAB_MIX);
    set[ImGuiCol_ScrollbarGrabHovered] = rgb(palette.text_disabled);
    set[ImGuiCol_ScrollbarGrabActive] = accent;
    set[ImGuiCol_CheckMark] = accent;
    set[ImGuiCol_SliderGrab] = accent;
    set[ImGuiCol_SliderGrabActive] = accent;
    set[ImGuiCol_Button] = rgb(or_else(palette.button, palette.frame));
    set[ImGuiCol_ButtonHovered] = palette.button != 0 ? rgb(palette.menu_highlight) : hover;
    set[ImGuiCol_ButtonActive] = soft;
    set[ImGuiCol_Header] = soft;
    set[ImGuiCol_HeaderHovered] = hover;
    set[ImGuiCol_TitleBgActive] = rgb(or_else(palette.tab_active, palette.window));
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

static ImU32 solid(uint32_t value)
{
    return ImGui::ColorConvertFloat4ToU32(rgb(value));
}

static uint32_t or_else(uint32_t value, uint32_t fallback)
{
    return value != 0 ? value : fallback;
}
