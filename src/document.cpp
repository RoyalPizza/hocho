#include "document.hpp"

#include "files.hpp"

#include <algorithm>

constexpr int MAX_RELEX_LINES = 5000; // after an edit; the rest is done when it's looked at
constexpr int INDENT_SAMPLE_LINES = 2000;

static void find_indent(Document& document);
static void relex(Document& document, int line, int last_changed);
static int move_offset(int offset, const TextChange& change);
static int move_line(int line, const TextChange& change);
static bool is_before(const Fold& a, const Fold& b);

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
    std::string extension = files_extension(path);
    document.is_code = extension == "c" || extension == "cpp" || extension == "cc" ||
                       extension == "cxx" || extension == "h" || extension == "hpp" ||
                       extension == "hh" || extension == "hxx" || extension == "inl";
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

        for (Symbol& symbol : document.symbols.symbols)
        {
            symbol.start = move_offset(symbol.start, change);
            symbol.body_start = move_offset(symbol.body_start, change);
            symbol.body_end = move_offset(symbol.body_end, change);
            symbol.line = move_line(symbol.line, change);
        }
        for (Fold& fold : document.folds)
        {
            fold.first_line = move_line(fold.first_line, change);
            fold.last_line = std::max(fold.first_line, move_line(fold.last_line, change));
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
    std::vector<Token> tokens;
    std::string scratch;
    while (document.valid_states <= line)
    {
        int before = document.valid_states - 1;
        tokens.clear();
        document.line_states[(size_t)before + 1] =
            lexer_line(text_buffer_line(document.buffer, before, scratch),
                       document.line_states[(size_t)before], tokens);
        document.valid_states++;
    }
    return document.line_states[(size_t)line];
}

void document_set_symbols(Document& document, const FileSymbols& symbols, int version)
{
    if (version != document.buffer.version)
    {
        return;
    }
    document.symbols = symbols;
    document.parsed_version = version;

    std::vector<Fold> folds;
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
}

void document_fold_all(Document& document, bool is_folded)
{
    for (Fold& fold : document.folds)
    {
        fold.is_folded = is_folded;
    }
}

void document_reveal_line(Document& document, int line)
{
    for (Fold& fold : document.folds)
    {
        if (line > fold.first_line && line <= fold.last_line)
        {
            fold.is_folded = false;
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
        tokens.clear();
        LexState state = lexer_line(text_buffer_line(document.buffer, i, scratch),
                                    document.line_states[(size_t)i], tokens);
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

static int move_offset(int offset, const TextChange& change)
{
    if (offset >= change.position + change.removed)
    {
        return offset + change.inserted - change.removed;
    }
    return std::min(offset, change.position);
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
