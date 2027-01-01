#include "resolver.hpp"

#include "files.hpp"
#include "lexer.hpp"

#include <algorithm>
#include <array>
#include <unordered_map>

constexpr int MAX_DEPTH = 8; // typedefs, base classes and initializers followed
constexpr int MAX_SUGGESTIONS = 200;
constexpr size_t MAX_PARAMETER = 2; // letters in the name of a template parameter, like T
constexpr int MAX_SIGNATURES = 6;
constexpr int MAX_CONTEXT = 20000;   // bytes read before the cursor outside functions
constexpr int MAX_FUNCTION = 300000; // bytes
constexpr int SCORE_LOCAL = 400;
constexpr int SCORE_MEMBER = 300;
constexpr int SCORE_SAME_FILE = 200;
constexpr int SCORE_PROJECT = 100;
constexpr int SCORE_SYSTEM = 20;
constexpr int SCORE_KEYWORD = 150;
constexpr int SCORE_SAME_CASE = 50;
constexpr int MIN_KEYWORD_PREFIX = 2;

constexpr std::array SUGGESTED_KEYWORDS = {
    "auto",     "bool",    "break",    "case",   "char",   "class",  "const",     "constexpr",
    "continue", "default", "delete",   "double", "else",   "enum",   "extern",    "false",
    "float",    "for",     "if",       "inline", "int",    "long",   "namespace", "nullptr",
    "return",   "short",   "sizeof",   "static", "struct", "switch", "template",  "true",
    "typedef",  "union",   "unsigned", "using",  "void",   "while"
};

// The standard library isn't in the project, so the types used most are listed here.
struct StandardMember
{
    const char* types; // separated by spaces
    const char* name;
    const char* signature;
    const char* gives; // "T": what is in the container, "same": its own type, or iterator
};

constexpr StandardMember STANDARD_MEMBERS[] = {
    { "vector string wstring string_view array unordered_map map set unordered_set span deque",
      "size", "size_t size()", "" },
    { "vector string wstring string_view array unordered_map map set unordered_set span deque",
      "empty", "bool empty()", "" },
    { "vector string wstring string_view array unordered_map map set unordered_set span deque",
      "begin", "begin()", "iterator" },
    { "vector string wstring string_view array unordered_map map set unordered_set span deque",
      "end", "end()", "iterator" },
    { "vector string wstring string_view array unordered_map map set unordered_set span deque",
      "rbegin", "rbegin()", "iterator" },
    { "vector string wstring string_view array unordered_map map set unordered_set span deque",
      "rend", "rend()", "iterator" },
    { "vector string wstring string_view array span deque", "data", "T* data()", "T" },
    { "vector string wstring string_view array span deque", "front", "T& front()", "T" },
    { "vector string wstring string_view array span deque", "back", "T& back()", "T" },
    { "vector string wstring deque unordered_map map set unordered_set", "clear", "void clear()",
      "" },
    { "vector string wstring deque", "push_back", "void push_back(const T& value)", "" },
    { "vector string wstring deque", "pop_back", "void pop_back()", "" },
    { "vector string wstring deque", "resize", "void resize(size_t count)", "" },
    { "vector string wstring unordered_map unordered_set", "reserve", "void reserve(size_t count)",
      "" },
    { "vector string wstring deque", "assign", "assign(size_t count, const T& value)", "" },
    { "vector string wstring array unordered_map map set unordered_set deque", "swap",
      "void swap(other)", "" },
    { "vector string wstring", "capacity", "size_t capacity()", "" },
    { "vector string wstring deque", "shrink_to_fit", "void shrink_to_fit()", "" },
    { "vector deque", "emplace_back", "T& emplace_back(args...)", "T" },
    { "vector string wstring deque unordered_map map set unordered_set", "insert",
      "insert(position, value)", "iterator" },
    { "vector string wstring deque unordered_map map set unordered_set", "erase",
      "erase(position)", "iterator" },
    { "unordered_map map", "emplace", "emplace(key, value)", "" },
    { "unordered_map map", "try_emplace", "try_emplace(key, value)", "" },
    { "vector string wstring array deque", "at", "T& at(size_t index)", "T" },
    { "unordered_map map", "at", "V& at(const K& key)", "T" },
    { "unordered_map map set unordered_set", "find", "find(const K& key)", "iterator" },
    { "unordered_map map set unordered_set", "count", "size_t count(const K& key)", "" },
    { "unordered_map map set unordered_set", "contains", "bool contains(const K& key)", "" },
    { "array", "fill", "void fill(const T& value)", "" },
    { "string wstring", "c_str", "const char* c_str()", "" },
    { "string wstring", "append", "string& append(text)", "same" },
    { "string wstring", "replace", "string& replace(start, len, text)", "same" },
    { "string wstring string_view", "substr", "substr(size_t start, size_t len)", "same" },
    { "string wstring string_view", "find", "size_t find(text, size_t start)", "" },
    { "string wstring string_view", "rfind", "size_t rfind(text, size_t start)", "" },
    { "string wstring string_view", "find_first_of", "size_t find_first_of(text, size_t start)",
      "" },
    { "string wstring string_view", "find_last_of", "size_t find_last_of(text, size_t start)",
      "" },
    { "string wstring string_view", "find_first_not_of",
      "size_t find_first_not_of(text, size_t start)", "" },
    { "string wstring string_view", "find_last_not_of",
      "size_t find_last_not_of(text, size_t start)", "" },
    { "string wstring string_view", "starts_with", "bool starts_with(text)", "" },
    { "string wstring string_view", "ends_with", "bool ends_with(text)", "" },
    { "string wstring string_view", "compare", "int compare(text)", "" },
    { "string_view", "remove_prefix", "void remove_prefix(size_t count)", "" },
    { "string_view", "remove_suffix", "void remove_suffix(size_t count)", "" },
    { "unique_ptr shared_ptr", "get", "T* get()", "T" },
    { "unique_ptr shared_ptr", "reset", "void reset()", "" },
    { "unique_ptr", "release", "T* release()", "T" },
};

// What an iterator, or the pair in a map, has of its own besides what it points to.
constexpr std::string_view ITERATOR = "iterator";

struct CodeToken
{
    std::string_view text;
    int start = 0; // in the text that was lexed
    TokenKind kind = TokenKind::PUNCTUATION;
};

// A suggestion before it is known to be one of the best: nothing is copied yet.
struct Candidate
{
    std::string_view text;
    std::string_view signature;
    SymbolKind kind = SymbolKind::VARIABLE;
    bool is_keyword = false;
    int score = 0;
};

struct TypeRef
{
    std::string name; // empty: not known
    std::string element;
    bool is_array = false; // the first [] gives this type itself
};

// Everything known about the place the cursor is at.
struct Scope
{
    const CodeContext* context = nullptr;
    int start = 0;    // of the function around the cursor, or some lines before it
    std::string text; // from there to the cursor
    std::vector<CodeToken> tokens;
    std::vector<Local> locals;
    std::string owner; // the struct whose function this is, or empty
};

static void read_scope(const CodeContext& context, Scope& scope);
static void lex(std::string_view text, std::vector<CodeToken>& tokens);
static bool is_in_text(const Scope& scope);
static TypeRef expression_type(const Scope& scope, const std::vector<CodeToken>& tokens, int begin,
                               int end, int depth);
static TypeRef name_type(const Scope& scope, std::string_view name, bool is_call, int depth);
static TypeRef member_type(const Scope& scope, const TypeRef& owner, std::string_view name,
                           int depth);
static TypeRef follow_typedefs(const Scope& scope, TypeRef type);
static void find_members(const Scope& scope, const std::string& type, std::string_view name,
                         std::vector<SymbolRef>& members, int depth);
static int match_back(const std::vector<CodeToken>& tokens, int begin, int close);
static int chain_start(const std::vector<CodeToken>& tokens, int begin, int last);
static bool has_type(const char* types, std::string_view type);
static bool starts_with(std::string_view text, std::string_view prefix, bool& is_same_case);
static void add_suggestion(std::vector<Candidate>& candidates, std::string_view text,
                           std::string_view signature, SymbolKind kind, int score,
                           std::string_view prefix);
static void take_best(std::vector<Candidate>& candidates, std::vector<Suggestion>& suggestions);
static bool is_better(const Candidate& a, const Candidate& b);
static void find_targets(const Scope& scope, int last, std::vector<SymbolRef>& targets,
                         const Local*& local);
static Place to_place(const SymbolIndex& index, SymbolRef ref);

void resolver_complete(const CodeContext& context, std::vector<Suggestion>& suggestions,
                       int& replace_start)
{
    suggestions.clear();
    replace_start = context.cursor;
    std::vector<Candidate> candidates;
    Scope scope;
    read_scope(context, scope);
    if (is_in_text(scope) || scope.tokens.empty())
    {
        return;
    }

    // The word being typed, if any, and what is before it
    const std::vector<CodeToken>& tokens = scope.tokens;
    int last = (int)tokens.size() - 1;
    std::string_view prefix;
    const CodeToken& typed = tokens[last];
    bool is_touching = scope.start + typed.start + (int)typed.text.size() == context.cursor;
    bool is_word = typed.kind == TokenKind::IDENTIFIER || typed.kind == TokenKind::KEYWORD ||
                   typed.kind == TokenKind::TYPE_KEYWORD;
    if (is_touching && is_word)
    {
        prefix = typed.text;
        replace_start -= (int)prefix.size();
        last--;
    }
    else if (is_touching && typed.kind == TokenKind::NUMBER)
    {
        return;
    }

    const SymbolIndex& index = *context.index;
    std::string_view before = last >= 0 ? tokens[last].text : std::string_view();
    if (before == "." || before == "->" || before == "::")
    {
        TypeRef type = follow_typedefs(scope, expression_type(scope, tokens, 0, last, 0));
        if (before == "->" && has_type("unique_ptr shared_ptr", type.name))
        {
            type = follow_typedefs(scope, TypeRef{ type.element, "" });
        }
        if (type.name == ITERATOR)
        {
            add_suggestion(candidates, "first", "first", SymbolKind::MEMBER, SCORE_MEMBER, prefix);
            add_suggestion(candidates, "second", type.element + " second", SymbolKind::MEMBER,
                           SCORE_MEMBER, prefix);
            type = follow_typedefs(scope, TypeRef{ type.element, "" });
        }
        std::vector<SymbolRef> members;
        find_members(scope, type.name, {}, members, 0);
        for (SymbolRef ref : members)
        {
            const Symbol& symbol = symbol_index_symbol(index, ref);
            std::string_view name = symbol_index_text(index, ref, symbol.name);
            if (name[0] != '~' && name.substr(0, 8) != "operator")
            {
                add_suggestion(candidates, name, symbol_index_text(index, ref, symbol.signature),
                               symbol.kind, SCORE_MEMBER, prefix);
            }
        }
        for (const StandardMember& member : STANDARD_MEMBERS)
        {
            if (members.empty() && before != "::" && has_type(member.types, type.name))
            {
                add_suggestion(candidates, member.name, member.signature, SymbolKind::FUNCTION,
                               SCORE_MEMBER, prefix);
            }
        }
        if (type.name.empty() && !prefix.empty() && before != "::")
        {
            // No idea what it is: any member in the project that starts like this
            std::vector<int> names;
            symbol_index_with_prefix(index, prefix, names);
            for (int id : names)
            {
                SymbolRef ref = index.names[id].refs[0];
                const Symbol& symbol = symbol_index_symbol(index, ref);
                if (symbol.kind == SymbolKind::MEMBER)
                {
                    add_suggestion(candidates, index.names[id].text,
                                   symbol_index_text(index, ref, symbol.signature), symbol.kind,
                                   SCORE_PROJECT, prefix);
                }
            }
        }
        take_best(candidates, suggestions);
        return;
    }

    // After a type comes a new name, which nothing here can know
    bool is_new_name = last >= 0 && (tokens[last].kind == TokenKind::IDENTIFIER ||
                                     tokens[last].kind == TokenKind::TYPE_KEYWORD);
    if (prefix.empty() || is_new_name)
    {
        return;
    }

    for (size_t i = scope.locals.size(); i-- > 0;)
    {
        const Local& local = scope.locals[i];
        add_suggestion(candidates, local.name, local.signature, SymbolKind::VARIABLE, SCORE_LOCAL,
                       prefix);
    }
    if (!scope.owner.empty())
    {
        std::vector<SymbolRef> members;
        find_members(scope, scope.owner, {}, members, 0);
        for (SymbolRef ref : members)
        {
            const Symbol& symbol = symbol_index_symbol(index, ref);
            add_suggestion(candidates, symbol_index_text(index, ref, symbol.name),
                           symbol_index_text(index, ref, symbol.signature), symbol.kind,
                           SCORE_MEMBER, prefix);
        }
    }

    int own_file = symbol_index_file(index, context.path);
    std::vector<int> names;
    symbol_index_with_prefix(index, prefix, names);
    for (int id : names)
    {
        // One line per name: the one from this file, else the first that isn't a member
        const IndexName& name = index.names[id];
        SymbolRef best;
        for (SymbolRef ref : name.refs)
        {
            SymbolKind kind = symbol_index_symbol(index, ref).kind;
            bool is_method = kind == SymbolKind::FUNCTION &&
                             symbol_index_symbol(index, ref).container.len > 0 &&
                             symbol_index_symbol(index, ref).parent >= 0;
            bool is_better_place = best.file < 0 || ref.file == own_file ||
                                   (index.files[(size_t)best.file].is_system &&
                                    !index.files[(size_t)ref.file].is_system);
            if (kind != SymbolKind::MEMBER && !is_method && is_better_place)
            {
                best = ref;
            }
        }
        if (best.file >= 0)
        {
            const Symbol& symbol = symbol_index_symbol(index, best);
            add_suggestion(candidates, name.text, symbol_index_text(index, best, symbol.signature),
                           symbol.kind,
                           best.file == own_file                      ? SCORE_SAME_FILE
                           : index.files[(size_t)best.file].is_system ? SCORE_SYSTEM
                                                                      : SCORE_PROJECT,
                           prefix);
        }
    }
    if ((int)prefix.size() >= MIN_KEYWORD_PREFIX)
    {
        for (const char* keyword : SUGGESTED_KEYWORDS)
        {
            size_t count = candidates.size();
            add_suggestion(candidates, keyword, "", SymbolKind::MACRO, SCORE_KEYWORD, prefix);
            if (candidates.size() > count)
            {
                candidates.back().is_keyword = true;
            }
        }
    }
    take_best(candidates, suggestions);
}

void resolver_definitions(const CodeContext& context, int line, std::vector<Place>& places)
{
    places.clear();
    Scope scope;
    read_scope(context, scope);
    if (scope.tokens.empty() || is_in_text(scope) ||
        scope.tokens.back().kind != TokenKind::IDENTIFIER)
    {
        return;
    }

    std::vector<SymbolRef> targets;
    const Local* local = nullptr;
    find_targets(scope, (int)scope.tokens.size() - 1, targets, local);
    if (local != nullptr)
    {
        Place place;
        place.offset = scope.start + local->position;
        place.signature = local->signature;
        places.push_back(place);
        return;
    }

    // Definitions, unless this is the definition: then where it is declared
    const SymbolIndex& index = *context.index;
    int own_file = symbol_index_file(index, context.path);
    bool is_at_definition = false;
    bool has_definition = false;
    bool has_own = false;
    for (SymbolRef ref : targets)
    {
        const Symbol& symbol = symbol_index_symbol(index, ref);
        bool is_here = ref.file == own_file && symbol.line == line;
        is_at_definition = is_at_definition || (is_here && symbol.is_definition);
        has_definition = has_definition || symbol.is_definition;
        has_own = has_own || (ref.file == own_file && symbol.is_definition && !is_here);
    }
    for (SymbolRef ref : targets)
    {
        const Symbol& symbol = symbol_index_symbol(index, ref);
        bool is_here = ref.file == own_file && symbol.line == line;
        if (is_here)
        {
            continue;
        }
        bool is_wanted = is_at_definition ? !symbol.is_definition
                         : has_own        ? ref.file == own_file && symbol.is_definition
                                          : symbol.is_definition || !has_definition;
        if (is_wanted)
        {
            places.push_back(to_place(index, ref));
        }
    }
}

bool resolver_call(const CodeContext& context, std::vector<std::string>& signatures, int& argument)
{
    signatures.clear();
    argument = 0;
    Scope scope;
    read_scope(context, scope);
    if (!scope.tokens.empty() && scope.tokens.back().kind == TokenKind::COMMENT &&
        is_in_text(scope))
    {
        return false;
    }

    const std::vector<CodeToken>& tokens = scope.tokens;
    int i = (int)tokens.size() - 1;
    while (i >= 0)
    {
        std::string_view token = tokens[i].text;
        if (tokens[i].kind == TokenKind::PUNCTUATION)
        {
            if (token == ")" || token == "]" || token == "}")
            {
                i = match_back(tokens, 0, i) - 1;
                continue;
            }
            if (token == ";" || token == "{")
            {
                return false;
            }
            if (token == ",")
            {
                argument++;
            }
            if (token == "(")
            {
                break;
            }
        }
        i--;
    }
    if (i < 1 || tokens[i - 1].kind != TokenKind::IDENTIFIER)
    {
        return false;
    }

    std::vector<SymbolRef> targets;
    const Local* local = nullptr;
    find_targets(scope, i - 1, targets, local);
    if (local != nullptr)
    {
        return false;
    }
    for (SymbolRef ref : targets)
    {
        const Symbol& symbol = symbol_index_symbol(*context.index, ref);
        if (symbol.kind != SymbolKind::FUNCTION && symbol.kind != SymbolKind::MACRO)
        {
            continue;
        }
        std::string signature(symbol_index_text(*context.index, ref, symbol.signature));
        bool is_known =
            std::find(signatures.begin(), signatures.end(), signature) != signatures.end();
        if (!is_known && (int)signatures.size() < MAX_SIGNATURES)
        {
            signatures.push_back(signature);
        }
    }

    // The prototype and the definition of one function often differ only in a word like static
    if (signatures.size() == 2)
    {
        const std::string& a = signatures[0];
        const std::string& b = signatures[1];
        size_t open_a = a.find('(');
        size_t open_b = b.find('(');
        if (open_a != std::string::npos && open_b != std::string::npos &&
            std::count(a.begin(), a.end(), ',') == std::count(b.begin(), b.end(), ','))
        {
            signatures.erase(signatures.begin() + (a.size() >= b.size() ? 1 : 0));
        }
    }
    if (signatures.empty() && i >= 2 && (tokens[i - 2].text == "." || tokens[i - 2].text == "->"))
    {
        TypeRef type = follow_typedefs(scope, expression_type(scope, tokens, 0, i - 2, 0));
        for (const StandardMember& member : STANDARD_MEMBERS)
        {
            if (tokens[i - 1].text == member.name && has_type(member.types, type.name))
            {
                signatures.push_back(member.signature);
                break;
            }
        }
    }
    return !signatures.empty();
}

// -------------------------------------------------------------------------
// Where the cursor is
// -------------------------------------------------------------------------

static void read_scope(const CodeContext& context, Scope& scope)
{
    scope.context = &context;
    const SymbolIndex& index = *context.index;
    int number = symbol_index_file(index, context.path);
    int function = -1;
    if (number >= 0)
    {
        // From the innermost body outward, up to a function or else a struct
        const FileSymbols& file = index.files[(size_t)number].symbols;
        int cursor = document_to_parsed(context.edited, context.cursor);
        int body = parser_body_at(file, cursor);
        while (body >= 0 && function < 0)
        {
            const Body& around = file.bodies[(size_t)body];
            const Symbol& symbol = file.symbols[(size_t)around.symbol];
            bool is_inside = cursor > around.body_start;
            if (symbol.kind == SymbolKind::FUNCTION)
            {
                function = around.symbol;
                scope.owner = symbol.container.len > 0 ? parser_text(file, symbol.container)
                                                       : std::string_view(scope.owner);
                scope.start = document_from_parsed(context.edited, symbol.start);
            }
            else if (is_inside && scope.owner.empty())
            {
                scope.owner = parser_text(file, symbol.name);
            }
            body = around.outer;
        }
    }

    // Far apart edits since the last parse can make this the wrong function, a long way up
    if (function >= 0 && context.cursor - scope.start > MAX_FUNCTION)
    {
        function = -1;
        scope.owner.clear();
    }
    if (function < 0)
    {
        scope.start = std::max(0, context.cursor - MAX_CONTEXT);
        scope.start = text_buffer_line_start(*context.buffer,
                                             text_buffer_line_of(*context.buffer, scope.start));
        scope.start = std::max(scope.start, context.cursor - MAX_CONTEXT * 2);
    }
    scope.start = std::min(scope.start, context.cursor);
    scope.text = text_buffer_range(*context.buffer, scope.start, context.cursor);
    if (function >= 0)
    {
        parser_locals(scope.text, scope.locals);
    }
    lex(scope.text, scope.tokens);
}

static void lex(std::string_view text, std::vector<CodeToken>& tokens)
{
    std::vector<Token> line_tokens;
    LexState state;
    size_t position = 0;
    while (position <= text.size())
    {
        size_t end = std::min(text.find('\n', position), text.size());
        std::string_view line = text.substr(position, end - position);
        line_tokens.clear();
        state = lexer_line(line, state, line_tokens);
        for (const Token& token : line_tokens)
        {
            bool is_last = position + (size_t)(token.start + token.len) == text.size();
            if (token.kind != TokenKind::COMMENT || is_last)
            {
                tokens.push_back({ line.substr((size_t)token.start, (size_t)token.len),
                                   (int)position + token.start, token.kind });
            }
        }
        position = end + 1;
    }
}

// Whether the cursor is inside a comment, a string or a # word.
static bool is_in_text(const Scope& scope)
{
    if (scope.tokens.empty())
    {
        return false;
    }
    const CodeToken& last = scope.tokens.back();
    int end = scope.start + last.start + (int)last.text.size();
    if (end != scope.context->cursor)
    {
        return false;
    }
    switch (last.kind)
    {
        case TokenKind::COMMENT:
            return last.text.substr(0, 2) == "//" || last.text.size() < 4 ||
                   last.text.substr(last.text.size() - 2) != "*/";
        case TokenKind::STRING:
        case TokenKind::CHARACTER:
        {
            size_t quote = last.text.find_first_of("\"'<");
            return quote == std::string_view::npos || quote + 1 >= last.text.size() ||
                   last.text.find_last_of("\"'>") != last.text.size() - 1;
        }
        case TokenKind::DIRECTIVE:
            return true;
        case TokenKind::IDENTIFIER:
        case TokenKind::KEYWORD:
        case TokenKind::TYPE_KEYWORD:
        case TokenKind::NUMBER:
        case TokenKind::PUNCTUATION:
        case TokenKind::PLAIN:
        case TokenKind::HEADING:
        case TokenKind::BOLD:
        case TokenKind::ITALIC:
        case TokenKind::LINK:
        case TokenKind::CODE_TEXT:
        case TokenKind::QUOTE:
        case TokenKind::LIST_MARK:
        case TokenKind::MARK:
            return false;
    }
    return false;
}

// -------------------------------------------------------------------------
// Types
// -------------------------------------------------------------------------

// The type of the expression that ends just before end, as in a.b[2]->c(). Anything before it,
// like x + in x + a.b, is left alone. Empty if it can't be told.
static TypeRef expression_type(const Scope& scope, const std::vector<CodeToken>& tokens, int begin,
                               int end, int depth)
{
    if (depth > MAX_DEPTH || end <= begin)
    {
        return {};
    }

    // Brackets behind a name, from right to left
    int i = end - 1;
    bool is_call = false;
    int index_count = 0;
    while (i >= begin && (tokens[i].text == ")" || tokens[i].text == "]"))
    {
        int open = match_back(tokens, begin, i);
        if (open <= begin && tokens[i].text == "]")
        {
            return {};
        }
        bool is_after_name =
            open > begin &&
            (tokens[open - 1].kind == TokenKind::IDENTIFIER || tokens[open - 1].text == "]" ||
             tokens[open - 1].text == ")" || tokens[open - 1].text == ">");
        if (tokens[i].text == ")" && !is_after_name)
        {
            // (expression) or ((Type*)expression)
            int first = open + 1;
            if (first < i && tokens[first].text == "(")
            {
                int close = first;
                while (close < i && tokens[close].text != ")")
                {
                    close++;
                }
                int type = first + 1;
                while (type < close &&
                       (tokens[type].kind == TokenKind::KEYWORD || tokens[type + 1].text == "::" ||
                        tokens[type].text == "::"))
                {
                    type++;
                }
                if (close < i - 1 && tokens[type].kind == TokenKind::IDENTIFIER &&
                    (tokens[close - 1].text == "*" || tokens[close - 1].text == "&"))
                {
                    return { std::string(tokens[type].text), "" };
                }
            }
            return expression_type(scope, tokens, first, i, depth + 1);
        }
        is_call = tokens[i].text == ")";
        index_count += tokens[i].text == "]" ? 1 : 0;
        i = open - 1;
    }
    if (i < begin)
    {
        return {};
    }
    if (tokens[i].text == ">")
    {
        // static_cast<Type*>(x), or function<Type>(x)
        int open = i;
        int angle_depth = 0;
        std::string_view inside;
        while (open >= begin)
        {
            angle_depth += tokens[open].text == ">" ? 1 : tokens[open].text == "<" ? -1 : 0;
            if (angle_depth == 0)
            {
                break;
            }
            if (inside.empty() && tokens[open].kind == TokenKind::IDENTIFIER)
            {
                inside = tokens[open].text;
            }
            open--;
        }
        bool is_cast = open > begin && tokens[open - 1].text.find("_cast") != std::string::npos;
        if (is_cast)
        {
            return { std::string(inside), "" };
        }
        i = open - 1;
        if (i < begin)
        {
            return {};
        }
    }

    std::string_view name = tokens[i].text;
    TypeRef type;
    bool has_owner = i - 1 > begin && (tokens[i - 1].text == "." || tokens[i - 1].text == "->" ||
                                       tokens[i - 1].text == "::");
    if (name == "this")
    {
        return { scope.owner, "" };
    }
    if (tokens[i].kind != TokenKind::IDENTIFIER)
    {
        return {};
    }
    if (has_owner)
    {
        TypeRef owner =
            follow_typedefs(scope, expression_type(scope, tokens, begin, i - 1, depth + 1));
        if (tokens[i - 1].text == "->" && has_type("unique_ptr shared_ptr", owner.name))
        {
            owner = { owner.element, "" };
        }
        type = member_type(scope, owner, name, depth);
        if (type.name.empty() && tokens[i - 1].text == "::")
        {
            type = name_type(scope, name, is_call, depth);
        }
    }
    else
    {
        type = name_type(scope, name, is_call, depth);
    }

    // vector<Player> players: players[0] is a Player. Player players[4]: also.
    index_count -= type.is_array ? 1 : 0;
    type.is_array = type.is_array && index_count < 0;
    if (index_count > 0)
    {
        type = follow_typedefs(scope, type);
        if (!type.element.empty())
        {
            type = { type.element, "" };
        }
    }
    return type;
}

static TypeRef name_type(const Scope& scope, std::string_view name, bool is_call, int depth)
{
    for (size_t i = scope.locals.size(); i-- > 0;)
    {
        const Local& local = scope.locals[i];
        if (local.name != name)
        {
            continue;
        }
        if (local.type != "auto")
        {
            return { local.type, local.element, local.is_array };
        }
        if (depth > MAX_DEPTH || local.initializer.empty())
        {
            return {};
        }
        std::vector<CodeToken> tokens;
        lex(local.initializer, tokens);
        int begin = 0;
        if (tokens.size() > 1 && tokens[0].text == "new")
        {
            return { std::string(tokens[1].text), "" };
        }
        TypeRef type = expression_type(scope, tokens, begin, (int)tokens.size(), depth + 1);
        if (local.is_range)
        {
            type = follow_typedefs(scope, type);
            bool is_map = has_type("unordered_map map", type.name);
            if (is_map && local.binding != 1)
            {
                // Each round gives a pair, and the first of auto [a, b] is the key
                return local.binding == 0 ? TypeRef{}
                                          : TypeRef{ std::string(ITERATOR), type.element };
            }
            if (type.is_array)
            {
                type.is_array = false;
            }
            else if (!type.element.empty())
            {
                type = { type.element, "" };
            }
        }
        return type;
    }

    const SymbolIndex& index = *scope.context->index;
    if (!scope.owner.empty())
    {
        TypeRef type = member_type(scope, { scope.owner, "" }, name, depth);
        if (!type.name.empty())
        {
            return type;
        }
    }
    const std::vector<SymbolRef>* refs = symbol_index_find(index, name);
    if (refs == nullptr)
    {
        return {};
    }
    int own_file = symbol_index_file(index, scope.context->path);
    TypeRef best;
    for (SymbolRef ref : *refs)
    {
        const Symbol& symbol = symbol_index_symbol(index, ref);
        bool is_value = symbol.kind == SymbolKind::VARIABLE ||
                        (symbol.kind == SymbolKind::FUNCTION && is_call);
        bool is_type = symbol.kind == SymbolKind::STRUCT || symbol.kind == SymbolKind::ENUM ||
                       symbol.kind == SymbolKind::NAMESPACE || symbol.kind == SymbolKind::TYPEDEF;
        if (!is_value && !is_type)
        {
            continue;
        }
        if (is_type && best.name.empty())
        {
            best = { std::string(name), "" };
        }
        else if (is_value && (best.name.empty() || ref.file == own_file))
        {
            best = { std::string(symbol_index_text(index, ref, symbol.type)),
                     std::string(symbol_index_text(index, ref, symbol.element)), symbol.is_array };
        }
    }
    return best;
}

static TypeRef member_type(const Scope& scope, const TypeRef& owner, std::string_view name,
                           int depth)
{
    if (owner.name.empty() || depth > MAX_DEPTH)
    {
        return {};
    }
    if (owner.name == ITERATOR)
    {
        return name == "second" ? TypeRef{ owner.element, "" }
                                : member_type(scope, { owner.element, "" }, name, depth + 1);
    }
    const SymbolIndex& index = *scope.context->index;
    std::vector<SymbolRef> members;
    find_members(scope, owner.name, name, members, depth);
    for (SymbolRef ref : members)
    {
        const Symbol& symbol = symbol_index_symbol(index, ref);
        if (symbol.kind == SymbolKind::STRUCT || symbol.kind == SymbolKind::ENUM ||
            symbol.kind == SymbolKind::NAMESPACE)
        {
            return { std::string(name), "" };
        }
        if (symbol.type.len > 0)
        {
            // In a container of our own, T stands for what is in it
            std::string type(symbol_index_text(index, ref, symbol.type));
            bool is_parameter = !owner.element.empty() && type.size() <= MAX_PARAMETER &&
                                symbol_index_find(index, type) == nullptr;
            return { is_parameter ? owner.element : type,
                     std::string(symbol_index_text(index, ref, symbol.element)), symbol.is_array };
        }
    }
    for (const StandardMember& member : STANDARD_MEMBERS)
    {
        if (name == member.name && has_type(member.types, owner.name))
        {
            std::string_view gives = member.gives;
            return gives == "T"        ? TypeRef{ owner.element, "" }
                   : gives == "same"   ? owner
                   : gives == ITERATOR ? TypeRef{ std::string(ITERATOR), owner.element }
                                       : TypeRef{};
        }
    }
    return {};
}

static TypeRef follow_typedefs(const Scope& scope, TypeRef type)
{
    const SymbolIndex& index = *scope.context->index;
    for (int i = 0; i < MAX_DEPTH && !type.name.empty(); i++)
    {
        const std::vector<SymbolRef>* refs = symbol_index_find(index, type.name);
        if (refs == nullptr)
        {
            return type;
        }
        TypeRef next;
        for (SymbolRef ref : *refs)
        {
            const Symbol& symbol = symbol_index_symbol(index, ref);
            if (symbol.kind == SymbolKind::STRUCT || symbol.kind == SymbolKind::ENUM)
            {
                return type;
            }
            if (symbol.kind == SymbolKind::TYPEDEF)
            {
                next = { std::string(symbol_index_text(index, ref, symbol.type)),
                         std::string(symbol_index_text(index, ref, symbol.element)) };
            }
        }
        if (next.name.empty() || next.name == type.name)
        {
            return type;
        }
        type = next;
    }
    return type;
}

// What is declared inside a struct, enum or namespace: everything, or only one name.
static void find_members(const Scope& scope, const std::string& type, std::string_view name,
                         std::vector<SymbolRef>& members, int depth)
{
    const SymbolIndex& index = *scope.context->index;
    const std::vector<SymbolRef>* refs =
        type.empty() || depth > MAX_DEPTH ? nullptr : symbol_index_find(index, type);
    if (refs == nullptr)
    {
        return;
    }
    for (SymbolRef ref : *refs)
    {
        const Symbol& owner = symbol_index_symbol(index, ref);
        bool is_namespace = owner.kind == SymbolKind::NAMESPACE;
        if (owner.kind != SymbolKind::STRUCT && owner.kind != SymbolKind::ENUM && !is_namespace)
        {
            continue;
        }
        const FileSymbols& file = index.files[ref.file].symbols;
        for (int i = ref.symbol + 1; i < (int)file.symbols.size(); i++)
        {
            const Symbol& symbol = file.symbols[i];
            if (!is_namespace && symbol.start >= owner.body_end)
            {
                break;
            }
            if (symbol.parent == ref.symbol &&
                (name.empty() || parser_text(file, symbol.name) == name))
            {
                members.push_back({ ref.file, i });
            }
        }
        std::string base(symbol_index_text(index, ref, owner.type));
        if (owner.kind == SymbolKind::STRUCT && !base.empty() && base != type)
        {
            find_members(scope, base, name, members, depth + 1);
        }
    }
}

// -------------------------------------------------------------------------
// Helpers
// -------------------------------------------------------------------------

// From a closing bracket back to its partner, or begin if there is none.
static int match_back(const std::vector<CodeToken>& tokens, int begin, int close)
{
    int depth = 0;
    for (int i = close; i >= begin; i--)
    {
        if (tokens[i].kind != TokenKind::PUNCTUATION || tokens[i].text.size() != 1)
        {
            continue;
        }
        char c = tokens[i].text[0];
        depth += c == ')' || c == ']' || c == '}' ? 1 : 0;
        depth -= c == '(' || c == '[' || c == '{' ? 1 : 0;
        if (depth == 0)
        {
            return i;
        }
    }
    return begin;
}

// Whether the name at last belongs to something before it: where the '.', '->' or '::' is,
// or -1.
static int chain_start(const std::vector<CodeToken>& tokens, int begin, int last)
{
    if (last - 1 < begin)
    {
        return -1;
    }
    std::string_view before = tokens[last - 1].text;
    return before == "." || before == "->" || before == "::" ? last - 1 : -1;
}

static bool has_type(const char* types, std::string_view type)
{
    if (type.empty())
    {
        return false;
    }
    std::string_view list = types;
    size_t start = 0;
    while (start < list.size())
    {
        size_t end = std::min(list.find(' ', start), list.size());
        if (list.substr(start, end - start) == type)
        {
            return true;
        }
        start = end + 1;
    }
    return false;
}

static bool starts_with(std::string_view text, std::string_view prefix, bool& is_same_case)
{
    is_same_case = true;
    if (text.size() < prefix.size())
    {
        return false;
    }
    for (size_t i = 0; i < prefix.size(); i++)
    {
        if (text[i] == prefix[i])
        {
            continue;
        }
        char a = text[i] >= 'A' && text[i] <= 'Z' ? (char)(text[i] + 32) : text[i];
        char b = prefix[i] >= 'A' && prefix[i] <= 'Z' ? (char)(prefix[i] + 32) : prefix[i];
        is_same_case = false;
        if (a != b)
        {
            return false;
        }
    }
    return true;
}

static void add_suggestion(std::vector<Candidate>& candidates, std::string_view text,
                           std::string_view signature, SymbolKind kind, int score,
                           std::string_view prefix)
{
    bool is_same_case = false;
    if (!starts_with(text, prefix, is_same_case))
    {
        return;
    }
    candidates.push_back(
        { text, signature, kind, false, score + (is_same_case ? SCORE_SAME_CASE : 0) });
}

// Best first, each name once.
static void take_best(std::vector<Candidate>& candidates, std::vector<Suggestion>& suggestions)
{
    // Twice as many as are shown, as some names come more than once
    size_t count = std::min(candidates.size(), (size_t)MAX_SUGGESTIONS * 2);
    std::partial_sort(candidates.begin(), candidates.begin() + (long long)count, candidates.end(),
                      is_better);
    for (size_t i = 0; i < count && suggestions.size() < (size_t)MAX_SUGGESTIONS; i++)
    {
        const Candidate& candidate = candidates[i];
        bool is_known = false;
        for (const Suggestion& suggestion : suggestions)
        {
            is_known = is_known || suggestion.text == candidate.text;
        }
        if (!is_known)
        {
            suggestions.push_back({ std::string(candidate.text), std::string(candidate.signature),
                                    candidate.kind, candidate.is_keyword, candidate.score });
        }
    }
}

static bool is_better(const Candidate& a, const Candidate& b)
{
    if (a.score != b.score)
    {
        return a.score > b.score;
    }
    if (a.text.size() != b.text.size())
    {
        return a.text.size() < b.text.size();
    }
    return a.text < b.text;
}

// What the name at tokens[last] can refer to: a local, or symbols from the index.
static void find_targets(const Scope& scope, int last, std::vector<SymbolRef>& targets,
                         const Local*& local)
{
    const SymbolIndex& index = *scope.context->index;
    std::string_view name = scope.tokens[last].text;
    int separator = chain_start(scope.tokens, 0, last);
    std::string owner;
    if (separator > 0)
    {
        TypeRef type =
            follow_typedefs(scope, expression_type(scope, scope.tokens, 0, separator, 0));
        if (scope.tokens[separator].text == "->" && has_type("unique_ptr shared_ptr", type.name))
        {
            type = follow_typedefs(scope, TypeRef{ type.element, "" });
        }
        owner = type.name == ITERATOR ? type.element : type.name;
    }
    else if (separator < 0)
    {
        for (size_t i = scope.locals.size(); i-- > 0;)
        {
            if (scope.locals[i].name == name)
            {
                local = &scope.locals[i];
                return;
            }
        }
        owner = scope.owner;
    }

    if (!owner.empty())
    {
        find_members(scope, owner, name, targets, 0);
    }
    const std::vector<SymbolRef>* refs = symbol_index_find(index, name);
    if (refs == nullptr)
    {
        return;
    }
    if (!targets.empty())
    {
        // A function declared in the struct is usually defined elsewhere, as Struct::name
        for (SymbolRef ref : *refs)
        {
            const Symbol& symbol = symbol_index_symbol(index, ref);
            if (symbol.kind == SymbolKind::FUNCTION && symbol.parent < 0 &&
                symbol_index_text(index, ref, symbol.container) == owner)
            {
                targets.push_back(ref);
            }
        }
        return;
    }

    // Plain names are rarely members: those only if there is nothing else
    bool has_other = false;
    for (SymbolRef ref : *refs)
    {
        has_other = has_other || symbol_index_symbol(index, ref).kind != SymbolKind::MEMBER;
    }
    for (SymbolRef ref : *refs)
    {
        bool is_member = symbol_index_symbol(index, ref).kind == SymbolKind::MEMBER;
        if (separator >= 0 || !is_member || !has_other)
        {
            targets.push_back(ref);
        }
    }
}

static Place to_place(const SymbolIndex& index, SymbolRef ref)
{
    const Symbol& symbol = symbol_index_symbol(index, ref);
    Place place;
    place.path = index.files[ref.file].path;
    place.line = symbol.line;
    place.column = symbol.column;
    place.signature = symbol_index_text(index, ref, symbol.signature);
    return place;
}
