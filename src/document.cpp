#include "document.hpp"

#include "files.hpp"
#include "markdown.hpp"

#include <algorithm>

constexpr int MAX_RELEX_LINES = 2000;     // after an edit; the rest is done when it's looked at
constexpr int MAX_STATES_AT_ONCE = 20000; // lines, while drawing
constexpr int INDENT_SAMPLE_LINES = 2000;

static void find_indent(Document& document);
static void relex(Document& document, int line, int last_changed);
static void add_edit(EditedRange& edited, const TextChange& change);
static LexState state_after(const Document& document, int line, LexState state,
                            std::vector<Token>& tokens, std::string& scratch);
static int move_line(int line, const TextChange& change);
static bool is_before(const Fold& a, const Fold& b);

bool document_is_code(const std::string& path)
{
    std::string extension = files_extension(path);
    return extension == "c" || extension == "cpp" || extension == "cc" || extension == "cxx" ||
           extension == "h" || extension == "hpp" || extension == "hh" || extension == "hxx" ||
           extension == "inl";
}

bool document_has_colors(const Document& document)
{
    return document.is_code || document.is_markdown;
}

LexState document_lex(const Document& document, std::string_view line, LexState state,
                      std::vector<Token>& tokens)
{
    return document.is_markdown ? markdown_line(line, state, tokens)
                                : lexer_line(line, state, tokens);
}

Document* document_create(int id)
{
    Document* document = new Document();
    document->id = id;
    return document;
}

void document_destroy(Document* document)
{
    delete document;
}

bool document_load(Document& document, const std::string& path, std::string& error)
{
    std::string content;
    uint64_t write_time = files_write_time(path);
    if (!files_read(path, content))
    {
        error = "Can't open " + path;
        return false;
    }
    bool is_utf16 = content.size() >= 2 && (content.compare(0, 2, "\xFF\xFE") == 0 ||
                                            content.compare(0, 2, "\xFE\xFF") == 0);
    if (is_utf16)
    {
        error = files_name(path) + " is UTF-16. Hocho only edits UTF-8 files.";
        return false;
    }

    document.path = path;
    document.name = files_name(path);
    document.write_time = write_time;
    document.is_code = document_is_code(path);
    std::string extension = files_extension(path);
    document.is_markdown = extension == "md" || extension == "markdown";
    text_buffer_load(document.buffer, content);
    document.line_states.assign((size_t)text_buffer_line_count(document.buffer), LexState{});
    document.valid_states = 1;
    document.changes_applied = 0;
    find_indent(document);
    return true;
}

bool document_reload(Document& document)
{
    std::string content;
    uint64_t write_time = files_write_time(document.path);
    if (!files_read(document.path, content))
    {
        return false;
    }
    TextBuffer fresh;
    text_buffer_load(fresh, content);
    std::string text = text_buffer_text(fresh);
    std::string old = text_buffer_text(document.buffer);

    // Replace only the part that differs, so cursors and folds elsewhere stay where they are
    size_t start = 0;
    size_t shortest = std::min(text.size(), old.size());
    while (start < shortest && text[start] == old[start])
    {
        start++;
    }
    size_t tail = 0;
    while (tail < shortest - start && text[text.size() - 1 - tail] == old[old.size() - 1 - tail])
    {
        tail++;
    }
    text_buffer_replace(document.buffer, (int)start, (int)(old.size() - tail),
                        std::string_view(text).substr(start, text.size() - tail - start));
    document.buffer.is_crlf = fresh.is_crlf;
    document.buffer.has_bom = fresh.has_bom;
    text_buffer_mark_saved(document.buffer);
    document.write_time = write_time;
    document.is_changed_on_disk = false;
    document_update(document);
    return true;
}

bool document_save(Document& document)
{
    if (!files_write(document.path, text_buffer_file(document.buffer)))
    {
        return false;
    }
    text_buffer_mark_saved(document.buffer);
    document.write_time = files_write_time(document.path);
    document.is_changed_on_disk = false;
    return true;
}

void document_update(Document& document)
{
    size_t first_new = document.changes_applied;
    for (; document.changes_applied < document.buffer.changes.size(); document.changes_applied++)
    {
        const TextChange change = document.buffer.changes[document.changes_applied];
        int added = change.lines_added - change.lines_removed;
        std::vector<LexState>& states = document.line_states;
        if (added > 0)
        {
            states.insert(states.begin() + change.line + 1, (size_t)added, LexState{});
        }
        else if (added < 0)
        {
            states.erase(states.begin() + change.line + 1,
                         states.begin() + change.line + 1 - added);
        }
        if (change.line + 1 < document.valid_states)
        {
            document.valid_states = std::max(change.line + 1, document.valid_states + added);
        }

        add_edit(document.edited, change);
        if (added != 0 || change.lines_removed != 0)
        {
            for (Fold& fold : document.folds)
            {
                fold.first_line = move_line(fold.first_line, change);
                fold.last_line = std::max(fold.first_line, move_line(fold.last_line, change));
            }
            document.is_hidden_old = true;
        }

        // An error is gone once its line is edited
        size_t kept = 0;
        for (size_t i = 0; i < document.diagnostics.size(); i++)
        {
            Diagnostic& diagnostic = document.diagnostics[i];
            int last = change.line + change.lines_removed;
            bool is_edited = diagnostic.line >= change.line && diagnostic.line <= last;
            bool is_pushed_down = change.is_at_line_start && change.lines_added > 0 &&
                                  change.removed == 0 && diagnostic.line == change.line;
            if (is_edited && !is_pushed_down)
            {
                continue;
            }
            diagnostic.line += is_pushed_down || diagnostic.line > last ? added : 0;
            if (kept != i)
            {
                document.diagnostics[kept] = std::move(diagnostic);
            }
            kept++;
        }
        document.diagnostics.resize(kept);
    }

    // All edits are in: read again from the first line they touched
    if (first_new < document.buffer.changes.size())
    {
        int first = INT32_MAX;
        int last = 0;
        int count = text_buffer_line_count(document.buffer);
        for (size_t i = first_new; i < document.buffer.changes.size(); i++)
        {
            const TextChange& change = document.buffer.changes[i];
            first = std::min(first, change.line);
            last = std::max(last + change.lines_added - change.lines_removed,
                            change.line + change.lines_added);
        }
        relex(document, std::min(first, count - 1), std::clamp(last, 0, count - 1));
    }
}

LexState document_line_state(Document& document, int line)
{
    if (document.is_code && line - document.valid_states > MAX_STATES_AT_ONCE)
    {
        return LexState{}; // the parser is reading the whole file, and brings them all
    }
    std::vector<Token> tokens;
    std::string scratch;
    while (document.valid_states <= line)
    {
        int before = document.valid_states - 1;
        document.line_states[(size_t)before + 1] =
            state_after(document, before, document.line_states[(size_t)before], tokens, scratch);
        document.valid_states++;
    }
    return document.line_states[(size_t)line];
}

void document_find_folds(const FileSymbols& symbols, std::vector<Fold>& folds)
{
    for (const Symbol& symbol : symbols.symbols)
    {
        bool can_fold = symbol.kind == SymbolKind::FUNCTION || symbol.kind == SymbolKind::STRUCT ||
                        symbol.kind == SymbolKind::ENUM;
        if (can_fold && symbol.last_line > symbol.line)
        {
            folds.push_back({ symbol.line, symbol.last_line, false });
        }
    }
    std::sort(folds.begin(), folds.end(), is_before);
}

void document_set_parsed(Document& document, std::vector<Fold>&& folds,
                         std::vector<LexState>&& line_states, int version, size_t change_count)
{
    // Catch up with the edits made while it was being read
    const std::vector<TextChange>& changes = document.buffer.changes;
    document.edited = EditedRange{};
    for (size_t i = change_count; i < changes.size(); i++)
    {
        add_edit(document.edited, changes[i]);
        for (Fold& fold : folds)
        {
            fold.first_line = move_line(fold.first_line, changes[i]);
            fold.last_line = std::max(fold.first_line, move_line(fold.last_line, changes[i]));
        }
    }
    if (change_count == changes.size() &&
        (int)line_states.size() == text_buffer_line_count(document.buffer))
    {
        document.line_states = std::move(line_states);
        document.valid_states = (int)document.line_states.size();
    }

    // What was folded stays folded
    size_t i = 0;
    for (const Fold& old : document.folds)
    {
        while (i < folds.size() && folds[i].first_line < old.first_line)
        {
            i++;
        }
        if (i < folds.size() && folds[i].first_line == old.first_line)
        {
            folds[i].is_folded = old.is_folded;
        }
    }
    document.folds = std::move(folds);
    document.is_hidden_old = true;
    document.parsed_version = version;
}

const std::vector<HiddenLines>& document_hidden(Document& document)
{
    if (!document.is_hidden_old)
    {
        return document.hidden;
    }
    document.is_hidden_old = false;
    std::vector<HiddenLines>& hidden = document.hidden;
    hidden.clear();
    int last_line = text_buffer_line_count(document.buffer) - 1;
    for (const Fold& fold : document.folds)
    {
        int first = fold.first_line + 1;
        int last = std::min(fold.last_line, last_line);
        if (!fold.is_folded || last < first)
        {
            continue;
        }
        if (!hidden.empty() && first <= hidden.back().last + 1)
        {
            hidden.back().last = std::max(hidden.back().last, last);
            continue;
        }
        hidden.push_back({ first, last, 0 });
    }
    int count = 0;
    for (HiddenLines& lines : hidden)
    {
        lines.count_before = count;
        count += lines.last - lines.first + 1;
    }
    return hidden;
}

int document_to_parsed(const EditedRange& edited, int offset)
{
    if (!edited.is_any || offset < edited.start)
    {
        return offset;
    }
    return offset >= edited.new_end ? offset - edited.new_end + edited.old_end : edited.start;
}

int document_from_parsed(const EditedRange& edited, int offset)
{
    if (!edited.is_any || offset <= edited.start)
    {
        return offset;
    }
    return offset >= edited.old_end ? offset - edited.old_end + edited.new_end : edited.start;
}

void document_fold_all(Document& document, bool is_folded)
{
    for (Fold& fold : document.folds)
    {
        fold.is_folded = is_folded;
    }
    document.is_hidden_old = true;
}

void document_reveal_line(Document& document, int line)
{
    for (Fold& fold : document.folds)
    {
        if (fold.first_line >= line)
        {
            break;
        }
        if (fold.is_folded && line <= fold.last_line)
        {
            fold.is_folded = false;
            document.is_hidden_old = true;
        }
    }
}

void document_toggle_fold(Document& document, int line)
{
    for (Fold& fold : document.folds)
    {
        if (fold.first_line == line)
        {
            fold.is_folded = !fold.is_folded;
            document.is_hidden_old = true;
            return;
        }
    }
}

// What the file itself uses: a tab, or the number of spaces of its first indented line.
static void find_indent(Document& document)
{
    document.indent = "    ";
    std::string scratch;
    int count = std::min(text_buffer_line_count(document.buffer), INDENT_SAMPLE_LINES);
    for (int line = 0; line < count; line++)
    {
        std::string_view text = text_buffer_line(document.buffer, line, scratch);
        size_t spaces = text.find_first_not_of(' ');
        if (!text.empty() && text[0] == '\t')
        {
            document.indent = "\t";
            return;
        }
        if (spaces == 2 || spaces == 4 || spaces == 8)
        {
            document.indent = std::string(spaces, ' ');
            return;
        }
    }
}

// Work out line states from line on, until they are the same as before.
static void relex(Document& document, int line, int last_changed)
{
    if (line >= document.valid_states)
    {
        return;
    }
    std::vector<Token> tokens;
    std::string scratch;
    int count = text_buffer_line_count(document.buffer);
    int limit = last_changed + MAX_RELEX_LINES;
    for (int i = line; i + 1 < count; i++)
    {
        LexState state =
            state_after(document, i, document.line_states[(size_t)i], tokens, scratch);
        bool is_known = i + 1 < document.valid_states;
        bool is_same = is_known && document.line_states[(size_t)i + 1].value == state.value;
        document.line_states[(size_t)i + 1] = state;
        if (!is_known)
        {
            document.valid_states = i + 2;
        }
        if (i >= last_changed && is_same)
        {
            return;
        }
        if (i >= limit)
        {
            document.valid_states = i + 2;
            return;
        }
    }
}

// Widen the range so that it covers this edit too.
static void add_edit(EditedRange& edited, const TextChange& change)
{
    int end = change.position + change.removed;
    if (!edited.is_any)
    {
        edited = { true, change.position, end, change.position + change.inserted };
        return;
    }
    edited.start = std::min(edited.start, change.position);
    if (end > edited.new_end)
    {
        edited.old_end += end - edited.new_end;
        edited.new_end = end;
    }
    edited.new_end += change.inserted - change.removed;
}

// The state after a line. Very long ones aren't read: they are data, not comments.
static LexState state_after(const Document& document, int line, LexState state,
                            std::vector<Token>& tokens, std::string& scratch)
{
    int len = text_buffer_line_end(document.buffer, line) -
              text_buffer_line_start(document.buffer, line);
    if (len > MAX_LEXED_LINE)
    {
        return state;
    }
    tokens.clear();
    return document_lex(document, text_buffer_line(document.buffer, line, scratch), state, tokens);
}

static int move_line(int line, const TextChange& change)
{
    bool is_pushed_down = change.is_at_line_start && change.removed == 0 && line == change.line;
    if (line > change.line + change.lines_removed || is_pushed_down)
    {
        return line + change.lines_added - change.lines_removed;
    }
    return std::min(line, change.line);
}

static bool is_before(const Fold& a, const Fold& b)
{
    return a.first_line < b.first_line;
}
