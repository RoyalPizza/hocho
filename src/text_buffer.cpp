#include "text_buffer.hpp"

#include <algorithm>
#include <cassert>
#include <cstring>

constexpr int MIN_GAP = 1024;
constexpr std::string_view BOM = "\xEF\xBB\xBF";

static void move_gap(TextBuffer& buffer, int position);
static void reserve_gap(TextBuffer& buffer, int len);
static void apply(TextBuffer& buffer, int start, int end, std::string_view text);
static bool join_typing(TextBuffer& buffer, int start, int end, std::string_view text);
static bool is_word(char c);

void text_buffer_load(TextBuffer& buffer, std::string_view file)
{
    int version = buffer.version + 1;
    buffer = TextBuffer{};
    buffer.version = version;
    buffer.has_bom = file.substr(0, BOM.size()) == BOM;
    if (buffer.has_bom)
    {
        file.remove_prefix(BOM.size());
    }

    // Only when every line ends in \r\n can it be left out here and put back when saving.
    // In a file with both, \r stays in the text, so saving changes nothing by itself.
    int newlines = 0;
    int pairs = 0;
    for (size_t i = 0; i < file.size(); i++)
    {
        if (file[i] == '\n')
        {
            newlines++;
            pairs += i > 0 && file[i - 1] == '\r' ? 1 : 0;
        }
    }
    buffer.is_crlf = newlines > 0 && newlines == pairs;

    buffer.data.resize(file.size() + MIN_GAP);
    buffer.line_starts.reserve((size_t)newlines + 1);
    int len = 0;
    for (size_t i = 0; i < file.size(); i++)
    {
        if (buffer.is_crlf && file[i] == '\r' && i + 1 < file.size() && file[i + 1] == '\n')
        {
            continue;
        }
        buffer.data[len++] = file[i];
        if (file[i] == '\n')
        {
            buffer.line_starts.push_back(len);
        }
    }
    buffer.gap_start = len;
    buffer.gap_end = (int)buffer.data.size();
}

std::string text_buffer_file(const TextBuffer& buffer)
{
    std::string file(buffer.has_bom ? BOM : std::string_view());
    int size = text_buffer_size(buffer);
    file.reserve(file.size() + size + (buffer.is_crlf ? buffer.line_starts.size() : 0));
    if (!buffer.is_crlf)
    {
        file += text_buffer_text(buffer);
        return file;
    }
    for (int i = 0; i < size; i++)
    {
        char c = text_buffer_at(buffer, i);
        if (c == '\n')
        {
            file += '\r';
        }
        file += c;
    }
    return file;
}

int text_buffer_size(const TextBuffer& buffer)
{
    return (int)buffer.data.size() - (buffer.gap_end - buffer.gap_start);
}

int text_buffer_line_count(const TextBuffer& buffer)
{
    return (int)buffer.line_starts.size();
}

char text_buffer_at(const TextBuffer& buffer, int position)
{
    if (position >= buffer.gap_start)
    {
        position += buffer.gap_end - buffer.gap_start;
    }
    return buffer.data[position];
}

std::string text_buffer_range(const TextBuffer& buffer, int start, int end)
{
    std::string text;
    text.reserve((size_t)(end - start));
    int before = std::min(end, buffer.gap_start);
    if (start < before)
    {
        text.append(buffer.data.data() + start, (size_t)(before - start));
    }
    int after = std::max(start, buffer.gap_start);
    if (after < end)
    {
        int gap = buffer.gap_end - buffer.gap_start;
        text.append(buffer.data.data() + after + gap, (size_t)(end - after));
    }
    return text;
}

std::string text_buffer_text(const TextBuffer& buffer)
{
    return text_buffer_range(buffer, 0, text_buffer_size(buffer));
}

int text_buffer_line_of(const TextBuffer& buffer, int position)
{
    auto next = std::upper_bound(buffer.line_starts.begin(), buffer.line_starts.end(), position);
    return (int)(next - buffer.line_starts.begin()) - 1;
}

int text_buffer_line_start(const TextBuffer& buffer, int line)
{
    return buffer.line_starts[line];
}

int text_buffer_line_end(const TextBuffer& buffer, int line)
{
    return line + 1 < (int)buffer.line_starts.size() ? buffer.line_starts[line + 1] - 1
                                                     : text_buffer_size(buffer);
}

std::string_view text_buffer_line(const TextBuffer& buffer, int line, std::string& scratch)
{
    int start = text_buffer_line_start(buffer, line);
    int end = text_buffer_line_end(buffer, line);
    if (end <= buffer.gap_start)
    {
        return std::string_view(buffer.data.data() + start, (size_t)(end - start));
    }
    if (start >= buffer.gap_start)
    {
        int gap = buffer.gap_end - buffer.gap_start;
        return std::string_view(buffer.data.data() + start + gap, (size_t)(end - start));
    }
    scratch = text_buffer_range(buffer, start, end);
    return scratch;
}

void text_buffer_replace(TextBuffer& buffer, int start, int end, std::string_view text,
                         bool is_typing)
{
    assert(start >= 0 && start <= end && end <= text_buffer_size(buffer));
    if (start == end && text.empty())
    {
        return;
    }

    // A new edit ends the chance to redo
    buffer.undo.resize((size_t)buffer.undo_count);
    if (buffer.saved_undo_count > buffer.undo_count)
    {
        buffer.saved_undo_count = -1;
    }
    if (!is_typing || !join_typing(buffer, start, end, text))
    {
        UndoEdit edit;
        edit.position = start;
        edit.removed = text_buffer_range(buffer, start, end);
        edit.inserted = text;
        edit.group = buffer.open_group != 0 ? buffer.open_group : buffer.next_group++;
        buffer.undo.push_back(std::move(edit));
        buffer.undo_count++;
    }
    apply(buffer, start, end, text);
}

void text_buffer_begin_group(TextBuffer& buffer)
{
    buffer.open_group = buffer.next_group++;
}

void text_buffer_end_group(TextBuffer& buffer)
{
    buffer.open_group = 0;
}

bool text_buffer_undo(TextBuffer& buffer, int& position)
{
    if (buffer.undo_count == 0)
    {
        return false;
    }
    int group = buffer.undo[buffer.undo_count - 1].group;
    while (buffer.undo_count > 0 && buffer.undo[buffer.undo_count - 1].group == group)
    {
        const UndoEdit& edit = buffer.undo[--buffer.undo_count];
        apply(buffer, edit.position, edit.position + (int)edit.inserted.size(), edit.removed);
        position = edit.position + (int)edit.removed.size();
    }
    return true;
}

bool text_buffer_redo(TextBuffer& buffer, int& position)
{
    if (buffer.undo_count == (int)buffer.undo.size())
    {
        return false;
    }
    int group = buffer.undo[buffer.undo_count].group;
    while (buffer.undo_count < (int)buffer.undo.size() &&
           buffer.undo[buffer.undo_count].group == group)
    {
        const UndoEdit& edit = buffer.undo[buffer.undo_count++];
        apply(buffer, edit.position, edit.position + (int)edit.removed.size(), edit.inserted);
        position = edit.position + (int)edit.inserted.size();
    }
    return true;
}

bool text_buffer_is_modified(const TextBuffer& buffer)
{
    return buffer.undo_count != buffer.saved_undo_count;
}

void text_buffer_mark_saved(TextBuffer& buffer)
{
    buffer.saved_undo_count = buffer.undo_count;
}

static void move_gap(TextBuffer& buffer, int position)
{
    char* data = buffer.data.data();
    if (position < buffer.gap_start)
    {
        int len = buffer.gap_start - position;
        memmove(data + buffer.gap_end - len, data + position, (size_t)len);
        buffer.gap_start -= len;
        buffer.gap_end -= len;
    }
    else if (position > buffer.gap_start)
    {
        int len = position - buffer.gap_start;
        memmove(data + buffer.gap_start, data + buffer.gap_end, (size_t)len);
        buffer.gap_start += len;
        buffer.gap_end += len;
    }
}

static void reserve_gap(TextBuffer& buffer, int len)
{
    int gap = buffer.gap_end - buffer.gap_start;
    if (gap >= len)
    {
        return;
    }
    int old_size = (int)buffer.data.size();
    int grow = std::max(len - gap + MIN_GAP, old_size / 8);
    buffer.data.resize((size_t)old_size + grow);
    int tail = old_size - buffer.gap_end;
    memmove(buffer.data.data() + buffer.gap_end + grow, buffer.data.data() + buffer.gap_end,
            (size_t)tail);
    buffer.gap_end += grow;
}

// Change the text and the line table, and note the change. Undo goes through here too.
static void apply(TextBuffer& buffer, int start, int end, std::string_view text)
{
    TextChange change;
    change.position = start;
    change.removed = end - start;
    change.inserted = (int)text.size();
    change.line = text_buffer_line_of(buffer, start);
    change.lines_removed = text_buffer_line_of(buffer, end) - change.line;
    change.lines_added = (int)std::count(text.begin(), text.end(), '\n');
    change.is_at_line_start = start == buffer.line_starts[change.line];

    move_gap(buffer, start);
    buffer.gap_end += end - start;
    reserve_gap(buffer, (int)text.size());
    memcpy(buffer.data.data() + buffer.gap_start, text.data(), text.size());
    buffer.gap_start += (int)text.size();

    std::vector<int>& starts = buffer.line_starts;
    int delta = change.inserted - change.removed;
    int first = change.line + 1;
    int common = std::min(change.lines_removed, change.lines_added);
    if (change.lines_added > change.lines_removed)
    {
        starts.insert(starts.begin() + first + common,
                      (size_t)(change.lines_added - change.lines_removed), 0);
    }
    else if (change.lines_removed > change.lines_added)
    {
        starts.erase(starts.begin() + first + common,
                     starts.begin() + first + change.lines_removed);
    }
    int line = first;
    for (size_t i = 0; i < text.size(); i++)
    {
        if (text[i] == '\n')
        {
            starts[line++] = start + (int)i + 1;
        }
    }
    for (size_t i = (size_t)line; i < starts.size(); i++)
    {
        starts[i] += delta;
    }

    buffer.version++;
    buffer.changes.push_back(change);
}

// Extend the last edit with this one if it types or erases on from it. Returns false if not.
static bool join_typing(TextBuffer& buffer, int start, int end, std::string_view text)
{
    if (buffer.undo_count == 0 || buffer.undo_count == buffer.saved_undo_count ||
        buffer.open_group != 0)
    {
        return false;
    }
    UndoEdit& last = buffer.undo[buffer.undo_count - 1];
    int last_end = last.position + (int)last.inserted.size();

    if (start == end && start == last_end && !last.inserted.empty() && text != "\n" &&
        last.inserted.back() != '\n' && !(is_word(text[0]) && !is_word(last.inserted.back())))
    {
        last.inserted += text;
        return true;
    }
    if (text.empty() && end == last_end && start >= last.position && !last.inserted.empty())
    {
        last.inserted.resize((size_t)(start - last.position));
        return true;
    }
    if (text.empty() && last.inserted.empty() && end == last.position)
    {
        last.removed.insert(0, text_buffer_range(buffer, start, end));
        last.position = start;
        return true;
    }
    return false;
}

static bool is_word(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || (unsigned char)c >= 0x80;
}
