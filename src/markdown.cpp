#include "markdown.hpp"

#include <algorithm>
#include <unordered_map>

// A LexState's value inside a code block: this bit, the fence, and how C++ stands
constexpr uint32_t IN_FENCE = 1u << 31;
constexpr uint32_t FENCE_IS_TILDE = 1u << 30;
constexpr uint32_t FENCE_IS_CPP = 1u << 29;
constexpr uint32_t IN_COMMENT = 1u << 28; // <!-- of HTML
constexpr int FENCE_LENGTH_SHIFT = 8;
constexpr uint32_t CPP_STATE_MASK = 7;
constexpr uint32_t MAX_FENCE = 255;

constexpr size_t MAX_EMPHASIS = 1000; // bytes looked ahead for the end of *emphasis*
constexpr size_t MAX_INLINE = 100000; // longer paragraphs are shown as they are
constexpr int MAX_NESTING = 12;
constexpr int TAB_COLUMNS = 4;
constexpr int CODE_INDENT = 4;

struct Fence
{
    char letter = 0;
    int length = 0;
    std::string_view info; // the language after it
};

struct ListMark
{
    int indent = 0;  // columns before the mark
    int content = 0; // bytes up to the text
    int number = -1;
};

// What the lines so far have left open.
struct Reader
{
    std::vector<Block>* blocks = nullptr;
    std::unordered_map<std::string, std::string> references; // [name]: url
    std::string paragraph;                                   // its lines, joined
    Block open;                                              // the block that paragraph belongs to
    bool has_open = false;
    std::vector<int> lists; // the columns where the text of each open item starts
};

static std::string_view trim(std::string_view text);
static int indent_columns(std::string_view line, size_t& letters);
static bool read_fence(std::string_view line, Fence& fence);
static bool is_cpp_name(std::string_view name);
static int heading_level(std::string_view line);
static bool is_rule(std::string_view line);
static bool read_list_mark(std::string_view line, ListMark& mark);
static bool is_table_line(std::string_view line);
static void split_cells(std::string_view line, std::vector<std::string_view>& cells);
static void lex_inline(std::string_view line, size_t from, std::vector<Token>& tokens);
static void add_token(std::vector<Token>& tokens, size_t start, size_t end, TokenKind kind);
static void close_paragraph(Reader& reader);
static void read_references(const std::vector<std::string_view>& lines, Reader& reader);
static void parse_spans(const Reader& reader, std::string_view text, uint8_t style,
                        const std::string& url, std::vector<Span>& spans, int depth);
static size_t find_closing(std::string_view text, size_t from, std::string_view mark);
static bool read_link(const Reader& reader, std::string_view text, size_t open, size_t& close,
                      std::string& url, size_t& end);
static std::string attribute(std::string_view tag, std::string_view name);
static size_t read_entity(std::string_view text, size_t at, std::string& out);
static bool is_word(char c);
static std::string to_lower(std::string_view text);

// -------------------------------------------------------------------------
// Colours
// -------------------------------------------------------------------------

LexState markdown_line(std::string_view line, LexState state, std::vector<Token>& tokens)
{
    while (!line.empty() && line.back() == '\r')
    {
        line.remove_suffix(1);
    }
    Fence fence;
    bool is_fence = read_fence(line, fence);
    if (state.value & IN_FENCE)
    {
        bool is_tilde = (state.value & FENCE_IS_TILDE) != 0;
        int length = (int)((state.value >> FENCE_LENGTH_SHIFT) & MAX_FENCE);
        if (is_fence && (fence.letter == '~') == is_tilde && fence.length >= length &&
            fence.info.empty())
        {
            add_token(tokens, 0, line.size(), TokenKind::MARK);
            return {};
        }
        if ((state.value & FENCE_IS_CPP) == 0)
        {
            add_token(tokens, 0, line.size(), TokenKind::CODE_TEXT);
            return state;
        }
        // Raw strings over several lines are left out: their delimiter doesn't fit in here
        LexState after = lexer_line(line, { state.value & CPP_STATE_MASK }, tokens);
        uint32_t kind = after.value & CPP_STATE_MASK;
        kind = kind == (uint32_t)LexStateKind::RAW_STRING ? 0 : kind;
        return { (state.value & ~CPP_STATE_MASK) | kind };
    }
    if (state.value & IN_COMMENT)
    {
        size_t end = line.find("-->");
        size_t stop = end == std::string_view::npos ? line.size() : end + 3;
        add_token(tokens, 0, stop, TokenKind::COMMENT);
        if (end == std::string_view::npos)
        {
            return state;
        }
        lex_inline(line, stop, tokens);
        return {};
    }
    if (is_fence)
    {
        add_token(tokens, 0, line.size(), TokenKind::MARK);
        uint32_t length = std::min((uint32_t)fence.length, MAX_FENCE);
        return { IN_FENCE | (fence.letter == '~' ? FENCE_IS_TILDE : 0) |
                 (is_cpp_name(fence.info) ? FENCE_IS_CPP : 0) | (length << FENCE_LENGTH_SHIFT) };
    }

    size_t at = 0;
    indent_columns(line, at);
    while (at < line.size() && line[at] == '>')
    {
        add_token(tokens, at, at + 1, TokenKind::QUOTE);
        at++;
        while (at < line.size() && line[at] == ' ')
        {
            at++;
        }
    }
    bool is_quote = !tokens.empty();
    std::string_view rest = line.substr(at);
    if (heading_level(rest) > 0)
    {
        add_token(tokens, at, line.size(), TokenKind::HEADING);
        return {};
    }
    if (is_rule(rest))
    {
        add_token(tokens, at, line.size(), TokenKind::MARK);
        return {};
    }
    ListMark mark;
    if (read_list_mark(rest, mark))
    {
        size_t text = at + (size_t)mark.content;
        add_token(tokens, at, text, TokenKind::LIST_MARK);
        at = text;
    }
    else if (is_quote)
    {
        add_token(tokens, at, line.size(), TokenKind::QUOTE);
        return {};
    }
    size_t comment = line.find("<!--", at);
    if (comment != std::string_view::npos && line.find("-->", comment) == std::string_view::npos)
    {
        lex_inline(line.substr(0, comment), at, tokens);
        add_token(tokens, comment, line.size(), TokenKind::COMMENT);
        return { IN_COMMENT };
    }
    lex_inline(line, at, tokens);
    return {};
}

static void lex_inline(std::string_view line, size_t from, std::vector<Token>& tokens)
{
    size_t plain = from;
    size_t i = from;
    while (i < line.size())
    {
        char c = line[i];
        size_t end = 0;
        TokenKind kind = TokenKind::PLAIN;
        if (c == '\\')
        {
            i += 2;
            continue;
        }
        if (c == '`')
        {
            size_t length = 1;
            while (i + length < line.size() && line[i + length] == '`')
            {
                length++;
            }
            size_t close = line.find(line.substr(i, length), i + length);
            end = close == std::string_view::npos ? 0 : close + length;
            kind = TokenKind::CODE_TEXT;
        }
        else if (c == '[' || (c == '!' && i + 1 < line.size() && line[i + 1] == '['))
        {
            size_t close = line.find("](", i);
            size_t stop = close == std::string_view::npos ? close : line.find(')', close);
            end = stop == std::string_view::npos ? 0 : stop + 1;
            kind = TokenKind::LINK;
        }
        else if (line.substr(i, 7) == "http://" || line.substr(i, 8) == "https://")
        {
            end = std::min(line.find_first_of(" \t<>)\"", i), line.size());
            kind = TokenKind::LINK;
        }
        else if (line.substr(i, 4) == "<!--")
        {
            size_t close = line.find("-->", i);
            end = close == std::string_view::npos ? 0 : close + 3;
            kind = TokenKind::COMMENT;
        }
        else if (c == '<' && i + 1 < line.size() && (is_word(line[i + 1]) || line[i + 1] == '/'))
        {
            size_t close = line.find('>', i);
            end = close == std::string_view::npos ? 0 : close + 1;
            kind = TokenKind::MARK;
        }
        else if (c == '*' || c == '_' || c == '~')
        {
            bool is_double = i + 1 < line.size() && line[i + 1] == c;
            std::string_view mark = line.substr(i, is_double ? 2 : 1);
            bool is_inside_word = c == '_' && i > 0 && is_word(line[i - 1]);
            size_t close = is_inside_word || mark == "~"
                               ? std::string_view::npos
                               : find_closing(line, i + mark.size(), mark);
            end = close == std::string_view::npos ? 0 : close + mark.size();
            kind = is_double && c != '~' ? TokenKind::BOLD : TokenKind::ITALIC;
            i = end == 0 && is_double ? i + 1 : i;
        }
        if (end <= i)
        {
            i++;
            continue;
        }
        add_token(tokens, plain, i, TokenKind::PLAIN);
        add_token(tokens, i, end, kind);
        i = end;
        plain = end;
    }
    add_token(tokens, plain, line.size(), TokenKind::PLAIN);
}

static void add_token(std::vector<Token>& tokens, size_t start, size_t end, TokenKind kind)
{
    if (start < end)
    {
        tokens.push_back({ (int)start, (int)(end - start), kind, false });
    }
}

// -------------------------------------------------------------------------
// Blocks
// -------------------------------------------------------------------------

void markdown_parse(std::string_view text, std::vector<Block>& blocks)
{
    blocks.clear();
    std::vector<std::string_view> lines;
    size_t position = 0;
    while (position <= text.size())
    {
        size_t end = std::min(text.find('\n', position), text.size());
        std::string_view line = text.substr(position, end - position);
        while (!line.empty() && line.back() == '\r')
        {
            line.remove_suffix(1);
        }
        lines.push_back(line);
        position = end + 1;
    }

    Reader reader;
    reader.blocks = &blocks;
    read_references(lines, reader);
    bool was_blank = true;
    for (size_t i = 0; i < lines.size(); i++)
    {
        // Quote marks first; what follows them is read like any line
        std::string_view line = lines[i];
        int quote = 0;
        size_t letters = 0;
        while (indent_columns(line, letters) < CODE_INDENT && letters < line.size() &&
               line[letters] == '>' && quote < MAX_NESTING)
        {
            quote++;
            line.remove_prefix(letters + 1);
            if (!line.empty() && line[0] == ' ')
            {
                line.remove_prefix(1);
            }
        }
        std::string_view content = trim(line);
        if (content.empty())
        {
            close_paragraph(reader);
            was_blank = true;
            continue;
        }

        // How deep in lists: an item goes on while lines are indented as far as its text
        int columns = indent_columns(line, letters);
        bool is_new_quote = reader.has_open && reader.open.quote != quote;
        if (is_new_quote)
        {
            close_paragraph(reader);
        }
        ListMark mark;
        bool is_item = !is_rule(content) && read_list_mark(content, mark);
        if (was_blank || is_item)
        {
            while (!reader.lists.empty() && columns < reader.lists.back())
            {
                reader.lists.pop_back();
            }
        }
        bool is_after_blank = was_blank;
        was_blank = false;
        int list_columns = reader.lists.empty() ? 0 : reader.lists.back();

        Block block;
        block.line = (int)i;
        block.quote = quote;
        block.indent = (int)reader.lists.size();

        if (content.substr(0, 4) == "<!--")
        {
            close_paragraph(reader);
            while (i < lines.size() && lines[i].find("-->") == std::string_view::npos)
            {
                i++;
            }
            continue;
        }

        Fence fence;
        if (read_fence(content, fence))
        {
            close_paragraph(reader);
            block.kind = BlockKind::CODE;
            block.is_cpp = is_cpp_name(fence.info);
            for (i++; i < lines.size(); i++)
            {
                std::string_view code = lines[i];
                for (int k = 0; k < quote; k++)
                {
                    size_t at = code.find('>');
                    code = at == std::string_view::npos ? code : code.substr(at + 1);
                }
                Fence closing;
                if (read_fence(trim(code), closing) && closing.letter == fence.letter &&
                    closing.length >= fence.length && closing.info.empty())
                {
                    break;
                }
                size_t space = std::min(code.find_first_not_of(' '), code.size());
                code.remove_prefix(std::min(space, (size_t)columns));
                block.text += code;
                block.text += '\n';
            }
            blocks.push_back(std::move(block));
            continue;
        }
        if (columns >= list_columns + CODE_INDENT && is_after_blank && !is_item)
        {
            block.kind = BlockKind::CODE;
            size_t last = i;
            for (size_t k = i; k < lines.size(); k++)
            {
                size_t space = 0;
                bool is_blank = trim(lines[k]).empty();
                if (!is_blank && indent_columns(lines[k], space) < list_columns + CODE_INDENT)
                {
                    break;
                }
                last = is_blank ? last : k;
            }
            for (size_t k = i; k <= last; k++)
            {
                size_t space = std::min(lines[k].find_first_not_of(" \t"), lines[k].size());
                bool is_tab = !lines[k].empty() && lines[k][0] == '\t';
                size_t cut = is_tab ? 1 : (size_t)(list_columns + CODE_INDENT);
                block.text += lines[k].substr(std::min(space, cut));
                block.text += '\n';
            }
            i = last;
            blocks.push_back(std::move(block));
            continue;
        }

        int level = heading_level(content);
        if (level > 0)
        {
            close_paragraph(reader);
            block.kind = BlockKind::HEADING;
            block.level = level;
            std::string_view title = trim(content.substr((size_t)level));
            size_t last = title.find_last_not_of('#');
            bool is_closed =
                last != std::string_view::npos && last + 1 < title.size() && title[last] == ' ';
            title = is_closed ? trim(title.substr(0, last)) : title;
            parse_spans(reader, title, 0, "", block.spans, 0);
            blocks.push_back(std::move(block));
            continue;
        }
        bool is_underline = reader.has_open && reader.open.kind == BlockKind::PARAGRAPH &&
                            (content.find_first_not_of('=') == std::string_view::npos ||
                             content.find_first_not_of('-') == std::string_view::npos);
        if (is_underline)
        {
            reader.open.kind = BlockKind::HEADING;
            reader.open.level = content[0] == '=' ? 1 : 2;
            close_paragraph(reader);
            continue;
        }
        if (is_rule(content))
        {
            close_paragraph(reader);
            reader.lists.clear();
            block.kind = BlockKind::RULE;
            block.indent = 0;
            blocks.push_back(std::move(block));
            continue;
        }

        if (!reader.has_open && content.find('|') != std::string_view::npos &&
            i + 1 < lines.size() && is_table_line(trim(lines[i + 1])))
        {
            std::vector<std::string_view> marks;
            split_cells(trim(lines[i + 1]), marks);
            size_t first = i;
            for (; i < lines.size() && lines[i].find('|') != std::string_view::npos; i++)
            {
                if (i == first + 1)
                {
                    continue;
                }
                Block row = block;
                row.kind = BlockKind::TABLE_ROW;
                row.line = (int)i;
                row.is_first_row = i == first;
                std::vector<std::string_view> cells;
                split_cells(trim(lines[i]), cells);
                for (size_t k = 0; k < marks.size(); k++)
                {
                    Cell cell;
                    bool is_left = marks[k].front() == ':';
                    bool is_right = marks[k].back() == ':';
                    cell.align = is_left && is_right ? CellAlign::CENTER
                                 : is_right          ? CellAlign::RIGHT
                                                     : CellAlign::LEFT;
                    if (k < cells.size())
                    {
                        parse_spans(reader, cells[k], i == first ? SPAN_BOLD : 0, "", cell.spans,
                                    0);
                    }
                    row.cells.push_back(std::move(cell));
                }
                blocks.push_back(std::move(row));
            }
            i--;
            continue;
        }

        if (is_item)
        {
            close_paragraph(reader);
            block.kind = BlockKind::LIST_ITEM;
            block.number = mark.number;
            block.indent = (int)reader.lists.size() + 1;
            reader.lists.push_back(columns + mark.content);
            std::string_view item = content.substr((size_t)mark.content);
            bool is_task = item.size() >= 4 && item[0] == '[' && item[2] == ']' && item[3] == ' ';
            if (is_task && (item[1] == ' ' || item[1] == 'x' || item[1] == 'X'))
            {
                block.task = item[1] == ' ' ? 0 : 1;
                item.remove_prefix(4);
            }
            reader.open = std::move(block);
            reader.has_open = true;
            reader.paragraph = item;
            continue;
        }

        // [name]: url was read before
        size_t name_end = content.find("]:");
        if (!reader.has_open && content[0] == '[' && name_end != std::string_view::npos &&
            content.find(']') == name_end)
        {
            continue;
        }

        if (!reader.has_open)
        {
            reader.open = std::move(block);
            reader.has_open = true;
            reader.paragraph.clear();
        }
        bool is_break = line.size() >= 2 && line.substr(line.size() - 2) == "  ";
        reader.paragraph += reader.paragraph.empty() || reader.paragraph.back() == '\n' ? "" : " ";
        if (content.back() == '\\' && content.size() > 1)
        {
            is_break = true;
            content.remove_suffix(1);
        }
        reader.paragraph += content;
        reader.paragraph += is_break ? "\n" : "";
    }
    close_paragraph(reader);
}

std::string markdown_anchor(const std::vector<Span>& spans)
{
    std::string anchor;
    for (const Span& span : spans)
    {
        for (char c : to_lower(span.text))
        {
            if (is_word(c) || c == '-' || (unsigned char)c >= 0x80)
            {
                anchor += c;
            }
            else if (c == ' ')
            {
                anchor += '-';
            }
        }
    }
    return anchor;
}

static void close_paragraph(Reader& reader)
{
    if (!reader.has_open)
    {
        return;
    }
    reader.has_open = false;
    while (!reader.paragraph.empty() && reader.paragraph.back() == '\n')
    {
        reader.paragraph.pop_back();
    }
    parse_spans(reader, reader.paragraph, 0, "", reader.open.spans, 0);
    bool is_worth_showing = !reader.open.spans.empty() || reader.open.kind == BlockKind::LIST_ITEM;
    if (is_worth_showing)
    {
        reader.blocks->push_back(std::move(reader.open));
    }
    reader.open = Block{};
    reader.paragraph.clear();
}

static void read_references(const std::vector<std::string_view>& lines, Reader& reader)
{
    for (std::string_view line : lines)
    {
        std::string_view content = trim(line);
        size_t end = content.find("]:");
        if (content.empty() || content[0] != '[' || end == std::string_view::npos)
        {
            continue;
        }
        std::string_view url = trim(content.substr(end + 2));
        url = url.substr(0, url.find(' '));
        reader.references[to_lower(content.substr(1, end - 1))] = url;
    }
}

// -------------------------------------------------------------------------
// Inside a paragraph
// -------------------------------------------------------------------------

static void add_span(std::vector<Span>& spans, std::string&& text, uint8_t style,
                     const std::string& url)
{
    if (text.empty())
    {
        return;
    }
    bool is_same = !spans.empty() && spans.back().style == style && spans.back().url == url &&
                   (style & SPAN_IMAGE) == 0;
    if (is_same)
    {
        spans.back().text += text;
    }
    else
    {
        spans.push_back({ std::move(text), url, style, 0 });
    }
    text.clear();
}

static void parse_spans(const Reader& reader, std::string_view text, uint8_t style,
                        const std::string& url, std::vector<Span>& spans, int depth)
{
    std::string plain;
    if (depth > MAX_NESTING || text.size() > MAX_INLINE)
    {
        add_span(spans, std::string(text), style, url);
        return;
    }
    size_t i = 0;
    while (i < text.size())
    {
        char c = text[i];
        if (c == '\\' && i + 1 < text.size() && ispunct((unsigned char)text[i + 1]))
        {
            plain += text[i + 1];
            i += 2;
            continue;
        }
        if (c == '`')
        {
            size_t length = 1;
            while (i + length < text.size() && text[i + length] == '`')
            {
                length++;
            }
            size_t close = text.find(text.substr(i, length), i + length);
            if (close != std::string_view::npos)
            {
                add_span(spans, std::move(plain), style, url);
                plain.clear();
                std::string_view code = trim(text.substr(i + length, close - i - length));
                add_span(spans, std::string(code), (uint8_t)(style | SPAN_CODE), url);
                i = close + length;
                continue;
            }
            plain.append(length, '`');
            i += length;
            continue;
        }

        bool is_image = c == '!' && i + 1 < text.size() && text[i + 1] == '[';
        if (c == '[' || is_image)
        {
            size_t open = is_image ? i + 1 : i;
            size_t close = 0;
            size_t end = 0;
            std::string target;
            if (read_link(reader, text, open, close, target, end))
            {
                add_span(spans, std::move(plain), style, url);
                plain.clear();
                std::string_view label = text.substr(open + 1, close - open - 1);
                if (is_image)
                {
                    spans.push_back(
                        { std::string(label), target, (uint8_t)(style | SPAN_IMAGE), 0 });
                }
                else
                {
                    parse_spans(reader, label, style, target, spans, depth + 1);
                }
                i = end;
                continue;
            }
        }
        bool is_address = url.empty() && c == 'h' &&
                          (text.substr(i, 7) == "http://" || text.substr(i, 8) == "https://") &&
                          (i == 0 || !is_word(text[i - 1]));
        if (is_address)
        {
            size_t end = std::min(text.find_first_of(" \n<>\"", i), text.size());
            while (end > i &&
                   std::string_view(".,;:!?)").find(text[end - 1]) != std::string_view::npos)
            {
                end--;
            }
            std::string address(text.substr(i, end - i));
            add_span(spans, std::move(plain), style, url);
            plain.clear();
            add_span(spans, std::string(address), style, address);
            i = end;
            continue;
        }
        if (c == '<' && i + 1 < text.size())
        {
            size_t close = text.find('>', i);
            bool is_tag = close != std::string_view::npos &&
                          (is_word(text[i + 1]) || text[i + 1] == '/' || text[i + 1] == '!');
            if (is_tag)
            {
                std::string_view tag = text.substr(i + 1, close - i - 1);
                std::string lower = to_lower(tag.substr(0, 4));
                if (tag.substr(0, 7) == "http://" || tag.substr(0, 8) == "https://")
                {
                    add_span(spans, std::move(plain), style, url);
                    plain.clear();
                    add_span(spans, std::string(tag), style, std::string(tag));
                }
                else if (lower == "img ")
                {
                    add_span(spans, std::move(plain), style, url);
                    plain.clear();
                    std::string width = attribute(tag, "width");
                    spans.push_back({ attribute(tag, "alt"), attribute(tag, "src"),
                                      (uint8_t)(style | SPAN_IMAGE), atoi(width.c_str()) });
                }
                else if (lower.substr(0, 2) == "br")
                {
                    plain += '\n';
                }
                i = close + 1;
                continue;
            }
        }
        if (c == '*' || c == '_' || c == '~')
        {
            bool is_double = i + 1 < text.size() && text[i + 1] == c;
            std::string_view mark = text.substr(i, is_double ? 2 : 1);
            bool is_allowed = !(c == '_' && i > 0 && is_word(text[i - 1])) && mark != "~";
            size_t close =
                is_allowed ? find_closing(text, i + mark.size(), mark) : std::string_view::npos;
            if (close != std::string_view::npos)
            {
                add_span(spans, std::move(plain), style, url);
                plain.clear();
                uint8_t more = c == '~' ? SPAN_STRIKE : is_double ? SPAN_BOLD : SPAN_ITALIC;
                parse_spans(reader, text.substr(i + mark.size(), close - i - mark.size()),
                            (uint8_t)(style | more), url, spans, depth + 1);
                i = close + mark.size();
                continue;
            }
            plain += mark;
            i += mark.size();
            continue;
        }
        if (c == '&')
        {
            size_t length = read_entity(text, i, plain);
            if (length > 0)
            {
                i += length;
                continue;
            }
        }
        plain += c;
        i++;
    }
    add_span(spans, std::move(plain), style, url);
}

// Where emphasis ends, or npos. It can't start or end at a space.
static size_t find_closing(std::string_view text, size_t from, std::string_view mark)
{
    if (from >= text.size() || text[from] == ' ' || text[from] == '\n')
    {
        return std::string_view::npos;
    }
    size_t stop = std::min(text.size(), from + MAX_EMPHASIS);
    size_t i = from;
    while (i + mark.size() <= stop)
    {
        if (text[i] == '\\')
        {
            i += 2;
            continue;
        }
        if (text[i] == '`')
        {
            size_t close = text.find('`', i + 1);
            i = close == std::string_view::npos ? i + 1 : close + 1;
            continue;
        }
        if (text.substr(i, mark.size()) != mark)
        {
            i++;
            continue;
        }
        size_t after = i;
        while (after < text.size() && text[after] == mark[0])
        {
            after++;
        }
        size_t length = after - i;
        bool is_end = i > from && text[i - 1] != ' ' && (length == mark.size() || length == 3) &&
                      !(mark[0] == '_' && after < text.size() && is_word(text[after]));
        if (is_end)
        {
            return length == 3 && mark.size() == 2 ? i + 1 : i;
        }
        i = after;
    }
    return std::string_view::npos;
}

// Read [label](url) or [label][name] at open. Returns false if it's neither.
static bool read_link(const Reader& reader, std::string_view text, size_t open, size_t& close,
                      std::string& url, size_t& end)
{
    int depth = 0;
    close = std::string_view::npos;
    for (size_t i = open; i < text.size() && i < open + MAX_EMPHASIS; i++)
    {
        if (text[i] == '\\')
        {
            i++;
            continue;
        }
        depth += text[i] == '[' ? 1 : text[i] == ']' ? -1 : 0;
        if (depth == 0)
        {
            close = i;
            break;
        }
    }
    if (close == std::string_view::npos)
    {
        return false;
    }
    std::string name = to_lower(text.substr(open + 1, close - open - 1));
    end = close + 1;
    if (end < text.size() && text[end] == '(')
    {
        int brackets = 0;
        size_t stop = end;
        for (; stop < text.size(); stop++)
        {
            brackets += text[stop] == '(' ? 1 : text[stop] == ')' ? -1 : 0;
            if (brackets == 0)
            {
                break;
            }
        }
        if (stop >= text.size())
        {
            return false;
        }
        std::string_view target = trim(text.substr(end + 1, stop - end - 1));
        if (!target.empty() && target[0] == '<')
        {
            target = target.substr(1, target.find('>') == std::string_view::npos
                                          ? std::string_view::npos
                                          : target.find('>') - 1);
        }
        else
        {
            target = target.substr(0, target.find(' ')); // a title may follow
        }
        url = target;
        end = stop + 1;
        return true;
    }
    if (end < text.size() && text[end] == '[')
    {
        size_t stop = text.find(']', end);
        if (stop == std::string_view::npos)
        {
            return false;
        }
        std::string other = to_lower(text.substr(end + 1, stop - end - 1));
        name = other.empty() ? name : other;
        end = stop + 1;
    }
    auto found = reader.references.find(name);
    if (found == reader.references.end())
    {
        return false;
    }
    url = found->second;
    return true;
}

// -------------------------------------------------------------------------
// Small pieces
// -------------------------------------------------------------------------

static std::string_view trim(std::string_view text)
{
    size_t start = text.find_first_not_of(" \t");
    if (start == std::string_view::npos)
    {
        return {};
    }
    return text.substr(start, text.find_last_not_of(" \t") + 1 - start);
}

// How far a line is indented, and where its first letter is.
static int indent_columns(std::string_view line, size_t& letters)
{
    int columns = 0;
    letters = 0;
    while (letters < line.size() && (line[letters] == ' ' || line[letters] == '\t'))
    {
        columns += line[letters] == '\t' ? TAB_COLUMNS - columns % TAB_COLUMNS : 1;
        letters++;
    }
    return columns;
}

static bool read_fence(std::string_view line, Fence& fence)
{
    line = trim(line);
    if (line.size() < 3 || (line[0] != '`' && line[0] != '~'))
    {
        return false;
    }
    size_t length = std::min(line.find_first_not_of(line[0]), line.size());
    fence.letter = line[0];
    fence.length = (int)length;
    fence.info = trim(line.substr(length));
    return length >= 3 && fence.info.find('`') == std::string_view::npos;
}

static bool is_cpp_name(std::string_view name)
{
    std::string lower = to_lower(name.substr(0, name.find_first_of(" {,")));
    return lower == "c" || lower == "cpp" || lower == "c++" || lower == "h" || lower == "hpp" ||
           lower == "cc" || lower == "cxx";
}

static int heading_level(std::string_view line)
{
    size_t level = std::min(line.find_first_not_of('#'), line.size());
    bool is_heading = level >= 1 && level <= 6 && (level == line.size() || line[level] == ' ');
    return is_heading ? (int)level : 0;
}

static bool is_rule(std::string_view line)
{
    line = trim(line);
    if (line.size() < 3 || (line[0] != '-' && line[0] != '*' && line[0] != '_'))
    {
        return false;
    }
    int count = 0;
    for (char c : line)
    {
        if (c != line[0] && c != ' ')
        {
            return false;
        }
        count += c == line[0] ? 1 : 0;
    }
    return count >= 3;
}

static bool read_list_mark(std::string_view line, ListMark& mark)
{
    constexpr size_t MAX_DIGITS = 9;
    size_t at = 0;
    mark.number = -1;
    if (!line.empty() && (line[0] == '-' || line[0] == '*' || line[0] == '+'))
    {
        at = 1;
    }
    else
    {
        int number = 0;
        while (at < line.size() && at < MAX_DIGITS && line[at] >= '0' && line[at] <= '9')
        {
            number = number * 10 + (line[at] - '0');
            at++;
        }
        if (at == 0 || at >= line.size() || (line[at] != '.' && line[at] != ')'))
        {
            return false;
        }
        mark.number = number;
        at++;
    }
    if (at < line.size() && line[at] != ' ' && line[at] != '\t')
    {
        return false;
    }
    while (at < line.size() && (line[at] == ' ' || line[at] == '\t'))
    {
        at++;
    }
    mark.content = (int)at;
    return true;
}

// The line of dashes below a table's heading.
static bool is_table_line(std::string_view line)
{
    return line.find('-') != std::string_view::npos && line.find('|') != std::string_view::npos &&
           line.find_first_not_of("|-: \t") == std::string_view::npos;
}

// Cut a table's line at its bars, except those in code or after a backslash.
static void split_cells(std::string_view line, std::vector<std::string_view>& cells)
{
    cells.clear();
    if (!line.empty() && line.front() == '|')
    {
        line.remove_prefix(1);
    }
    if (!line.empty() && line.back() == '|')
    {
        line.remove_suffix(1);
    }
    size_t start = 0;
    bool is_code = false;
    for (size_t i = 0; i <= line.size(); i++)
    {
        bool is_end = i == line.size();
        if (!is_end && line[i] == '\\')
        {
            i++;
            i = std::min(i, line.size() - 1);
            continue;
        }
        is_code = !is_end && line[i] == '`' ? !is_code : is_code;
        if (is_end || (line[i] == '|' && !is_code))
        {
            std::string_view cell = trim(line.substr(start, i - start));
            cells.push_back(cell.empty() ? std::string_view(" ") : cell);
            start = i + 1;
        }
    }
}

static std::string attribute(std::string_view tag, std::string_view name)
{
    std::string lower = to_lower(tag);
    size_t at = lower.find(std::string(name) + "=");
    if (at == std::string::npos)
    {
        return "";
    }
    at += name.size() + 1;
    if (at >= tag.size())
    {
        return "";
    }
    char quote = tag[at] == '"' || tag[at] == '\'' ? tag[at] : ' ';
    size_t start = quote == ' ' ? at : at + 1;
    return std::string(tag.substr(start, std::min(tag.find(quote, start), tag.size()) - start));
}

// Read &amp; and the like. Returns its length, or 0 if it isn't one.
static size_t read_entity(std::string_view text, size_t at, std::string& out)
{
    struct Entity
    {
        std::string_view name;
        const char* text;
    };
    constexpr Entity ENTITIES[] = { { "&amp;", "&" },
                                    { "&lt;", "<" },
                                    { "&gt;", ">" },
                                    { "&quot;", "\"" },
                                    { "&#39;", "'" },
                                    { "&nbsp;", " " },
                                    { "&copy;", "\xC2\xA9" },
                                    { "&mdash;", "\xE2\x80\x94" },
                                    { "&ndash;", "\xE2\x80\x93" },
                                    { "&hellip;", "\xE2\x80\xA6" } };
    for (const Entity& entity : ENTITIES)
    {
        if (text.substr(at, entity.name.size()) == entity.name)
        {
            out += entity.text;
            return entity.name.size();
        }
    }
    return 0;
}

static bool is_word(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || (unsigned char)c >= 0x80;
}

static std::string to_lower(std::string_view text)
{
    std::string lower(text);
    for (char& c : lower)
    {
        c = c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
    }
    return lower;
}
