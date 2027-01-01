#include "parser.hpp"

#include "lexer.hpp"

#include <algorithm>

constexpr int MAX_DEPTH = 100;        // nested scopes followed; deeper ones are skipped
constexpr int MAX_SIGNATURE = 300;    // bytes kept
constexpr int MAX_ANGLE_TOKENS = 400; // how far to look for the '>' of a template argument

struct ParseToken
{
    int start = 0;
    int len = 0;
    int line = 0;
    int column = 0;
    TokenKind kind = TokenKind::PUNCTUATION;
};

// An #if being read: the brace balance of its first branch decides whether the others can be
// read too, or would leave braces that don't match.
struct Branch
{
    int token_count = 0; // when the current branch started
    int depth = 0;       // brace depth at #if
    int first_delta = 0;
    bool is_first = true;
    bool is_off = false; // #if 0
    bool is_cpp = false; // #ifdef __cplusplus: its #else is for C
};

struct Parser
{
    std::string_view text;
    std::vector<ParseToken> tokens;
    int i = 0;
    int depth = 0;
    FileSymbols* file = nullptr;
};

static void tokenize(Parser& parser, std::vector<LexState>* line_states);
static void find_bodies(FileSymbols& file);
static bool is_body_before(const Body& a, const Body& b);
static void handle_directive(Parser& parser, std::string_view line, int line_start,
                             int line_number, const std::vector<Token>& tokens, size_t first,
                             std::vector<Branch>& branches, int& depth);
static void end_branch(Parser& parser, Branch& branch, int& depth);
static std::string_view token_text(const Parser& parser, int i);
static bool is(const Parser& parser, int i, std::string_view text);
static bool is_word(const Parser& parser, int i);
static bool is_name(const Parser& parser, int i);
static int token_count(const Parser& parser);
static int skip_brackets(const Parser& parser, int i);
static int skip_body(const Parser& parser, int i);
static int skip_angles(const Parser& parser, int i);
static int skip_statement(const Parser& parser, int i);
static void parse_scope(Parser& parser, int parent, std::string_view type_name);
static void parse_declaration(Parser& parser, int parent, std::string_view type_name);
static void parse_namespace(Parser& parser, int parent);
static void parse_using(Parser& parser, int parent);
static bool parse_type(Parser& parser, int start, int keyword, int parent, bool is_typedef);
static void parse_enum_members(Parser& parser, int enum_index);
static void parse_declarators(Parser& parser, int start, int parent, PoolText type,
                              PoolText element, bool is_typedef);
static void parse_general(Parser& parser, int start, int parent, std::string_view type_name,
                          bool is_typedef);
static void parse_function(Parser& parser, int start, int name, int open, int parent);
static int add_symbol(Parser& parser, SymbolKind kind, int name, int start, int parent);
static PoolText add_text(Parser& parser, std::string_view text);
static std::string join_tokens(const Parser& parser, int start, int end);
static void read_type(const Parser& parser, int start, int end, std::string_view& type,
                      std::string_view& element);
static bool is_attribute(std::string_view word);
static int qualifier_start(const Parser& parser, int name);
static std::string_view qualifier(const Parser& parser, int name);
static void set_body(Parser& parser, int symbol, int open, int end);
static int parse_local(const Parser& parser, int start, std::vector<Local>& locals);
static void parse_parameters(const Parser& parser, int open, std::vector<Local>& locals);
static void add_local(const Parser& parser, int type_start, int type_end, int name,
                      std::vector<Local>& locals);

void parser_parse(std::string_view text, FileSymbols& file, std::vector<LexState>* line_states)
{
    file = FileSymbols{};
    Parser parser;
    parser.text = text;
    parser.file = &file;
    tokenize(parser, line_states);
    while (parser.i < token_count(parser))
    {
        parse_scope(parser, -1, {});
        parser.i++; // a '}' too many
    }
    for (Symbol& symbol : file.symbols)
    {
        symbol.name_hash = parser_hash(parser_text(file, symbol.name));
    }
    find_bodies(file);

    // Kept for as long as the project is open: give back what growing left over
    file.symbols.shrink_to_fit();
    file.bodies.shrink_to_fit();
    file.pool.shrink_to_fit();
}

int parser_body_at(const FileSymbols& file, int offset)
{
    // The last one that starts before, or one it is in
    int first = 0;
    int last = (int)file.bodies.size();
    while (first < last)
    {
        int middle = (first + last) / 2;
        if (file.bodies[(size_t)middle].start < offset)
        {
            first = middle + 1;
        }
        else
        {
            last = middle;
        }
    }
    int body = first - 1;
    while (body >= 0 && file.bodies[(size_t)body].body_end < offset)
    {
        body = file.bodies[(size_t)body].outer;
    }
    return body;
}

uint32_t parser_hash(std::string_view name)
{
    uint32_t hash = 2166136261u; // FNV-1a
    for (char c : name)
    {
        hash = (hash ^ (unsigned char)c) * 16777619u;
    }
    return hash;
}

void parser_locals(std::string_view text, std::vector<Local>& locals)
{
    locals.clear();
    Parser parser;
    parser.text = text;
    FileSymbols unused; // macros defined inside the function
    parser.file = &unused;
    tokenize(parser, nullptr);

    // The first '(' with a name before it starts the parameters; the body is the next '{'
    int count = token_count(parser);
    int i = 0;
    while (i < count && !is(parser, i, "{"))
    {
        if (is(parser, i, "("))
        {
            bool is_operator = is(parser, i - 2, "operator") || is(parser, i - 3, "operator");
            if (i > 0 && (is_name(parser, i - 1) || is_operator) &&
                !is_attribute(token_text(parser, i - 1)) && locals.empty())
            {
                parse_parameters(parser, i, locals);
            }
            i = skip_brackets(parser, i);
            continue;
        }
        i++;
    }

    std::vector<size_t> scopes;
    std::vector<int> brackets; // open ones
    int last_open = -1;        // where the pair closed last began
    bool is_statement_start = false;
    while (i < count)
    {
        std::string_view token = token_text(parser, i);
        if (token == "{")
        {
            scopes.push_back(locals.size());
            bool is_function = is(parser, i - 1, ")") && last_open > 0 &&
                               (is(parser, last_open - 1, "]") || is_name(parser, last_open - 1));
            if (is_function)
            {
                parse_parameters(parser, last_open, locals); // of a lambda or a local struct
            }
            is_statement_start = true;
        }
        else if (token == "}")
        {
            if (!scopes.empty())
            {
                locals.resize(scopes.back());
                scopes.pop_back();
            }
            is_statement_start = true;
        }
        else if (token == ";" || token == ":")
        {
            is_statement_start = true;
        }
        else if (token == "(")
        {
            brackets.push_back(i);
            // for (int i = 0; ...) and if (Thing* thing = ...)
            is_statement_start =
                i > 0 && (is(parser, i - 1, "for") || is(parser, i - 1, "if") ||
                          is(parser, i - 1, "while") || is(parser, i - 1, "switch") ||
                          is(parser, i - 1, "catch"));
        }
        else if (token == ")")
        {
            is_statement_start = true;
            last_open = brackets.empty() ? -1 : brackets.back();
            if (!brackets.empty())
            {
                brackets.pop_back();
            }
        }
        else if (is_statement_start)
        {
            is_statement_start = false;
            int next = parse_local(parser, i, locals);
            if (next > i)
            {
                i = next;
                continue;
            }
        }
        i++;
    }
}

std::string_view parser_text(const FileSymbols& file, PoolText text)
{
    return std::string_view(file.pool).substr((size_t)text.start, (size_t)text.len);
}

// -------------------------------------------------------------------------
// Tokens of the whole file, without comments and # lines
// -------------------------------------------------------------------------

static void find_bodies(FileSymbols& file)
{
    for (int i = 0; i < (int)file.symbols.size(); i++)
    {
        const Symbol& symbol = file.symbols[(size_t)i];
        bool has_body = symbol.body_end > symbol.body_start &&
                        (symbol.kind == SymbolKind::FUNCTION || symbol.kind == SymbolKind::STRUCT);
        if (has_body)
        {
            file.bodies.push_back({ symbol.start, symbol.body_start, symbol.body_end, i, -1 });
        }
    }
    std::sort(file.bodies.begin(), file.bodies.end(), is_body_before);
    for (int i = 1; i < (int)file.bodies.size(); i++)
    {
        int outer = i - 1;
        while (outer >= 0 && file.bodies[(size_t)outer].body_end <= file.bodies[(size_t)i].start)
        {
            outer = file.bodies[(size_t)outer].outer;
        }
        file.bodies[(size_t)i].outer = outer;
    }
}

static bool is_body_before(const Body& a, const Body& b)
{
    return a.start != b.start ? a.start < b.start : a.body_end > b.body_end;
}

static void tokenize(Parser& parser, std::vector<LexState>* line_states)
{
    std::vector<Token> line_tokens;
    std::vector<Branch> branches;
    LexState state;
    int depth = 0;
    int line_number = 0;
    size_t position = 0;
    parser.tokens.reserve(parser.text.size() / 5);
    while (position <= parser.text.size())
    {
        size_t end = parser.text.find('\n', position);
        if (end == std::string_view::npos)
        {
            end = parser.text.size();
        }
        std::string_view line = parser.text.substr(position, end - position);
        line_tokens.clear();
        if (line_states != nullptr)
        {
            line_states->push_back(state);
        }
        state = lexer_line(line, state, line_tokens);
        for (size_t i = 0; i < line_tokens.size(); i++)
        {
            const Token& token = line_tokens[i];
            if (token.kind == TokenKind::DIRECTIVE)
            {
                handle_directive(parser, line, (int)position, line_number, line_tokens, i,
                                 branches, depth);
            }
            if (token.kind == TokenKind::COMMENT || token.is_in_directive)
            {
                continue;
            }
            if (token.kind == TokenKind::PUNCTUATION && token.len == 1)
            {
                char c = line[token.start];
                depth += c == '{' ? 1 : c == '}' ? -1 : 0;
            }
            parser.tokens.push_back(
                { (int)position + token.start, token.len, line_number, token.start, token.kind });
        }
        position = end + 1;
        line_number++;
    }
}

static void handle_directive(Parser& parser, std::string_view line, int line_start,
                             int line_number, const std::vector<Token>& tokens, size_t first,
                             std::vector<Branch>& branches, int& depth)
{
    std::string_view word = line.substr(tokens[first].start, (size_t)tokens[first].len);
    size_t letter = word.find_first_not_of("# \t");
    word = letter == std::string_view::npos ? std::string_view() : word.substr(letter);
    bool has_next = first + 1 < tokens.size();

    if (word == "define" && has_next && tokens[first + 1].kind != TokenKind::COMMENT)
    {
        const Token& name = tokens[first + 1];
        Symbol symbol;
        symbol.kind = SymbolKind::MACRO;
        symbol.name = add_text(parser, line.substr(name.start, (size_t)name.len));
        size_t last = line.find_last_not_of(" \t\r\\");
        size_t from = (size_t)tokens[first].start;
        symbol.signature =
            add_text(parser, line.substr(from, std::min(last + 1 - from, (size_t)MAX_SIGNATURE)));
        symbol.line = line_number;
        symbol.first_line = line_number;
        symbol.last_line = line_number;
        symbol.column = name.start;
        symbol.start = line_start;
        symbol.body_start = line_start;
        symbol.body_end = line_start;
        parser.file->symbols.push_back(symbol);
    }
    else if (word == "include" && has_next && tokens[first + 1].kind == TokenKind::STRING &&
             tokens[first + 1].len > 2)
    {
        const Token& name = tokens[first + 1];
        parser.file->includes.push_back(
            add_text(parser, line.substr((size_t)name.start + 1, (size_t)name.len - 2)));
    }
    else if (word == "if" || word == "ifdef" || word == "ifndef")
    {
        Branch branch;
        branch.token_count = token_count(parser);
        branch.depth = depth;
        branch.is_off = word == "if" && has_next && tokens.size() == first + 2 &&
                        line.substr(tokens[first + 1].start, (size_t)tokens[first + 1].len) == "0";
        bool is_about_cpp = line.find("__cplusplus") != std::string_view::npos;
        bool is_not = word == "ifndef" ||
                      line.find("!defined(__cplusplus") != std::string_view::npos ||
                      line.find("!defined (__cplusplus") != std::string_view::npos;
        branch.is_cpp = is_about_cpp && !is_not && line.find("||") == std::string_view::npos;
        branch.is_off = branch.is_off || (is_about_cpp && is_not);
        branches.push_back(branch);
    }
    else if (!branches.empty() &&
             (word == "else" || word == "elif" || word == "elifdef" || word == "elifndef"))
    {
        end_branch(parser, branches.back(), depth);
    }
    else if (!branches.empty() && word == "endif")
    {
        Branch branch = branches.back();
        branches.pop_back();
        end_branch(parser, branch, depth);
    }
}

// Keep or drop the branch just read, and get ready for the next one.
static void end_branch(Parser& parser, Branch& branch, int& depth)
{
    int delta = depth - branch.depth;
    bool is_kept = !branch.is_off && (branch.is_first || !branch.is_cpp) &&
                   (branch.is_first || (delta == 0 && branch.first_delta == 0));
    if (!is_kept)
    {
        parser.tokens.resize((size_t)branch.token_count);
        depth = branch.depth + branch.first_delta;
    }
    else if (branch.is_first)
    {
        branch.first_delta = delta;
    }
    branch.is_first = branch.is_off; // after #if 0, the #else branch counts as the first
    branch.is_off = false;
    branch.token_count = token_count(parser);
}

static std::string_view token_text(const Parser& parser, int i)
{
    if (i < 0 || i >= token_count(parser))
    {
        return {};
    }
    const ParseToken& token = parser.tokens[i];
    return parser.text.substr((size_t)token.start, (size_t)token.len);
}

static bool is(const Parser& parser, int i, std::string_view text)
{
    return token_text(parser, i) == text;
}

// A name or a type like int.
static bool is_word(const Parser& parser, int i)
{
    return i >= 0 && i < token_count(parser) &&
           (parser.tokens[i].kind == TokenKind::IDENTIFIER ||
            parser.tokens[i].kind == TokenKind::TYPE_KEYWORD);
}

static bool is_name(const Parser& parser, int i)
{
    return i >= 0 && i < token_count(parser) && parser.tokens[i].kind == TokenKind::IDENTIFIER;
}

static int token_count(const Parser& parser)
{
    return (int)parser.tokens.size();
}

// From a '(' or '[' to just past its partner. Gives up at a stray '}' or the end.
static int skip_brackets(const Parser& parser, int i)
{
    int round = 0;
    int curly = 0;
    int count = token_count(parser);
    while (i < count)
    {
        if (parser.tokens[i].kind == TokenKind::PUNCTUATION && parser.tokens[i].len == 1)
        {
            char c = parser.text[parser.tokens[i].start];
            round += c == '(' || c == '[' ? 1 : c == ')' || c == ']' ? -1 : 0;
            curly += c == '{' ? 1 : c == '}' ? -1 : 0;
            if (curly < 0)
            {
                return i;
            }
            if (round == 0 && curly == 0)
            {
                return i + 1;
            }
        }
        i++;
    }
    return count;
}

// From a '{' to just past its '}'. Half typed code often lacks a '}', and then everything
// below would vanish into this body. Another '{' in the first column, where this body has its
// own, means that happened: the body then ends before the declaration that '{' belongs to.
static int skip_body(const Parser& parser, int i)
{
    bool is_in_first_column = parser.tokens[i].column == 0;
    int last_start = -1;
    int depth = 0;
    int count = token_count(parser);
    for (int j = i; j < count; j++)
    {
        const ParseToken& token = parser.tokens[j];
        if (token.kind != TokenKind::PUNCTUATION)
        {
            if (token.column == 0)
            {
                last_start = j;
            }
            continue;
        }
        if (token.len != 1)
        {
            continue;
        }
        char c = parser.text[token.start];
        if (c == '{')
        {
            if (is_in_first_column && j > i && token.column == 0 && last_start > i)
            {
                return last_start;
            }
            depth++;
        }
        else if (c == '}')
        {
            depth--;
            if (depth == 0)
            {
                return j + 1;
            }
        }
    }
    return count;
}

// From a '<' to just past its '>', or i itself if this '<' doesn't open template arguments.
static int skip_angles(const Parser& parser, int i)
{
    int depth = 0;
    int end = std::min(token_count(parser), i + MAX_ANGLE_TOKENS);
    for (int j = i; j < end; j++)
    {
        std::string_view token = token_text(parser, j);
        if (token == "(" || token == "[")
        {
            j = skip_brackets(parser, j) - 1;
        }
        else if (token == "<")
        {
            depth++;
        }
        else if (token == ">")
        {
            depth--;
            if (depth == 0)
            {
                return j + 1;
            }
        }
        else if (token == ";" || token == "{" || token == "}" || token == ")")
        {
            return i;
        }
    }
    return i;
}

// To just past the next ';' outside brackets, or to a '}' that ends the scope.
static int skip_statement(const Parser& parser, int i)
{
    int count = token_count(parser);
    while (i < count)
    {
        std::string_view token = token_text(parser, i);
        if (token == ";")
        {
            return i + 1;
        }
        if (token == "}")
        {
            return i;
        }
        if (token == "{")
        {
            i = skip_body(parser, i);
        }
        else if (token == "(" || token == "[")
        {
            i = std::max(i + 1, skip_brackets(parser, i));
        }
        else
        {
            i++;
        }
    }
    return count;
}

// -------------------------------------------------------------------------
// Declarations
// -------------------------------------------------------------------------

// Read declarations up to the '}' of this scope, or the end. type_name is the struct this is
// the inside of, to know its constructors by.
static void parse_scope(Parser& parser, int parent, std::string_view type_name)
{
    parser.depth++;
    while (parser.i < token_count(parser) && !is(parser, parser.i, "}"))
    {
        int before = parser.i;
        parse_declaration(parser, parent, type_name);
        parser.i = std::max(parser.i, before + 1);
    }
    parser.depth--;
}

static void parse_declaration(Parser& parser, int parent, std::string_view type_name)
{
    int start = parser.i;
    std::string_view token = token_text(parser, start);
    if (token == ";")
    {
        parser.i++;
        return;
    }
    if (token == "{")
    {
        parser.i = skip_body(parser, start);
        return;
    }
    if (token == "[")
    {
        parser.i = skip_brackets(parser, start);
        return;
    }
    if (token == "namespace" || (token == "inline" && is(parser, start + 1, "namespace")))
    {
        parse_namespace(parser, parent);
        return;
    }
    if (token == "extern" && start + 1 < token_count(parser) &&
        parser.tokens[start + 1].kind == TokenKind::STRING)
    {
        parser.i = start + 2;
        if (is(parser, parser.i, "{") && parser.depth < MAX_DEPTH)
        {
            parser.i++;
            parse_scope(parser, parent, type_name);
            parser.i++;
        }
        return;
    }
    if (token == "template")
    {
        parser.i++;
        if (is(parser, parser.i, "<"))
        {
            parser.i = std::max(parser.i + 1, skip_angles(parser, parser.i));
        }
        return; // the declaration itself is next
    }
    if (token == "using")
    {
        parse_using(parser, parent);
        return;
    }
    if (token == "friend" || token == "static_assert" || token == "asm")
    {
        parser.i = skip_statement(parser, start);
        return;
    }
    if (token == "public" || token == "private" || token == "protected")
    {
        while (parser.i < token_count(parser) && !is(parser, parser.i, ":") &&
               parser.i < start + 3)
        {
            parser.i++;
        }
        parser.i++;
        return;
    }

    // A macro on a line of its own, above something that starts with a word like struct
    bool is_lone_macro = is_name(parser, start) && start + 1 < token_count(parser) &&
                         parser.tokens[start + 1].line > parser.tokens[start].line &&
                         parser.tokens[start + 1].kind == TokenKind::KEYWORD &&
                         !is(parser, start + 1, "operator");
    if (is_lone_macro)
    {
        parser.i++;
        return;
    }

    // Name : public Base {, where a macro before it stood for struct, as in Windows' headers
    bool is_interface = is_name(parser, start) && is(parser, start + 1, ":") &&
                        is(parser, start + 2, "public") && start > 0;
    if (is_interface && parse_type(parser, start, start - 1, parent, false))
    {
        return;
    }

    bool is_typedef = token == "typedef";
    int first = is_typedef ? start + 1 : start;

    // A struct or enum with a body, maybe after words like static
    for (int i = first; i < token_count(parser); i++)
    {
        std::string_view word = token_text(parser, i);
        if (word == "struct" || word == "class" || word == "union" || word == "enum")
        {
            if (parse_type(parser, start, i, parent, is_typedef))
            {
                return;
            }
            break;
        }
        bool is_macro = is_name(parser, i) &&
                        word.find_first_of("abcdefghijklmnopqrstuvwxyz") == std::string_view::npos;
        if (parser.tokens[i].kind != TokenKind::KEYWORD && !is_macro)
        {
            break;
        }
    }
    parser.i = first;
    parse_general(parser, first, parent, type_name, is_typedef);
}

static void parse_namespace(Parser& parser, int parent)
{
    int start = parser.i;
    parser.i += is(parser, start, "inline") ? 2 : 1;
    int scope = parent;
    while (is_name(parser, parser.i) || is(parser, parser.i, "::") ||
           is(parser, parser.i, "inline"))
    {
        if (is_name(parser, parser.i) && !is(parser, parser.i + 1, "="))
        {
            scope = add_symbol(parser, SymbolKind::NAMESPACE, parser.i, start, scope);
        }
        parser.i++;
    }
    if (!is(parser, parser.i, "{") || parser.depth >= MAX_DEPTH)
    {
        parser.i = skip_statement(parser, parser.i);
        return;
    }
    parser.i++;
    parse_scope(parser, scope, {});
    parser.i++;
}

static void parse_using(Parser& parser, int parent)
{
    int start = parser.i;
    int end = skip_statement(parser, start);
    if (is_name(parser, start + 1) && is(parser, start + 2, "="))
    {
        int index = add_symbol(parser, SymbolKind::TYPEDEF, start + 1, start, parent);
        std::string_view type;
        std::string_view element;
        read_type(parser, start + 3, end - 1, type, element);
        parser.file->symbols[index].type = add_text(parser, type);
        parser.file->symbols[index].element = add_text(parser, element);
        parser.file->symbols[index].signature =
            add_text(parser, join_tokens(parser, start, end - 1));
    }
    parser.i = end;
}

// Read struct, class, union or enum at keyword. Returns false if it has no body and isn't a
// forward declaration either, so it's only the start of a type, as in struct Foo* foo.
static bool parse_type(Parser& parser, int start, int keyword, int parent, bool is_typedef)
{
    bool is_enum = is(parser, keyword, "enum");
    int i = keyword + 1;
    if (is_enum && (is(parser, i, "class") || is(parser, i, "struct")))
    {
        i++;
    }
    int name = -1;
    int base = -1;
    int count = token_count(parser);
    while (i < count && !is(parser, i, "{"))
    {
        std::string_view token = token_text(parser, i);
        if (token == "[" || (token == "(" && is_attribute(token_text(parser, i - 1))))
        {
            i = std::max(i + 1, skip_brackets(parser, i));
        }
        else if (token == "<")
        {
            i = std::max(i + 1, skip_angles(parser, i));
        }
        else if (token == ":")
        {
            // Base classes, or what an enum is stored as
            int base_end = i + 1;
            while (base_end < count && !is(parser, base_end, "{") && !is(parser, base_end, ";") &&
                   !is(parser, base_end, "}"))
            {
                if (base < 0 && is_name(parser, base_end) && !is(parser, base_end + 1, "::"))
                {
                    base = base_end;
                }
                base_end++;
            }
            i = base_end;
            break;
        }
        else if (is_name(parser, i))
        {
            name = token == "final" ? name : i;
            i++;
        }
        else if (token == "::" || token == "alignas" || token == "const")
        {
            i++;
        }
        else
        {
            break;
        }
    }

    SymbolKind kind = is_enum ? SymbolKind::ENUM : SymbolKind::STRUCT;
    if (is(parser, i, ";") && name == i - 1 && name > keyword && !is_typedef &&
        !is(parser, name - 1, "*") && name <= keyword + 3)
    {
        // struct Foo; but not struct Foo foo; (one name more, and no macro in capitals)
        bool is_variable =
            name > keyword + 1 && is_name(parser, name - 1) && !is(parser, keyword + 1, "class") &&
            std::any_of(token_text(parser, name - 1).begin(), token_text(parser, name - 1).end(),
                        lexer_is_name) &&
            token_text(parser, name - 1).find_first_of("abcdefghijklmnopqrstuvwxyz") !=
                std::string_view::npos;
        if (is_variable)
        {
            return false;
        }
        int index = add_symbol(parser, kind, name, start, parent);
        parser.file->symbols[index].is_definition = false;
        parser.i = i + 1;
        return true;
    }
    if (!is(parser, i, "{"))
    {
        return false;
    }

    int open = i;
    int end = skip_body(parser, open);
    if (name < 0)
    {
        // typedef struct { ... } Name; takes the name after it. struct { ... } name; has no
        // type name at all. Either way the name after the body is the one people use.
        int after = end;
        while (is(parser, after, "*") || is(parser, after, "&"))
        {
            after++;
        }
        name = is_name(parser, after) ? after : -1;
    }

    int index = parent;
    PoolText type;
    if (name >= 0)
    {
        index = add_symbol(parser, kind, name, start, parent);
        Symbol& symbol = parser.file->symbols[index];
        type = symbol.name;
        set_body(parser, index, open, end);
        if (base >= 0 && !is_enum)
        {
            parser.file->symbols[index].type = add_text(parser, token_text(parser, base));
        }
        parser.file->symbols[index].signature =
            add_text(parser, std::string(parser.tokens[keyword].kind == TokenKind::KEYWORD
                                             ? token_text(parser, keyword)
                                             : std::string_view("struct")) +
                                 " " + std::string(token_text(parser, name)));
    }

    parser.i = open + 1;
    if (is_enum)
    {
        parse_enum_members(parser, index);
        parser.i = end;
    }
    else if (parser.depth < MAX_DEPTH)
    {
        parse_scope(parser, index, name >= 0 ? token_text(parser, name) : std::string_view());
        parser.i++;
    }
    else
    {
        parser.i = end;
    }
    parser.i = std::min(parser.i, token_count(parser));

    if (is_word(parser, parser.i) || is(parser, parser.i, "*") || is(parser, parser.i, "&"))
    {
        // Without a ';' the next line would be taken for a variable: it must be on this one
        bool is_same_line =
            parser.i > 0 && parser.tokens[parser.i].line == parser.tokens[parser.i - 1].line;
        if (is_same_line)
        {
            parse_declarators(parser, start, parent, type, PoolText{}, is_typedef);
        }
    }
    return true;
}

static void parse_enum_members(Parser& parser, int enum_index)
{
    int parent = enum_index;
    bool is_expected = true;
    while (parser.i < token_count(parser) && !is(parser, parser.i, "}"))
    {
        int i = parser.i;
        if (is_expected && is_name(parser, i))
        {
            int index = add_symbol(parser, SymbolKind::ENUM_MEMBER, i, i, parent);
            if (parent >= 0)
            {
                parser.file->symbols[index].type = parser.file->symbols[parent].name;
            }
            int end = i + 1;
            while (end < token_count(parser) && !is(parser, end, ",") && !is(parser, end, "}") &&
                   parser.tokens[end].line == parser.tokens[i].line)
            {
                end++;
            }
            parser.file->symbols[index].signature = add_text(parser, join_tokens(parser, i, end));
            is_expected = false;
        }
        else if (is(parser, i, ","))
        {
            is_expected = true;
        }
        bool is_bracket = is(parser, i, "(") || is(parser, i, "[");
        parser.i = is_bracket ? std::max(i + 1, skip_brackets(parser, i)) : i + 1;
    }
}

// Read the names of variables or typedefs up to the ';', when their type is already known.
static void parse_declarators(Parser& parser, int start, int parent, PoolText type,
                              PoolText element, bool is_typedef)
{
    bool is_in_struct = parent >= 0 && parser.file->symbols[parent].kind == SymbolKind::STRUCT;
    SymbolKind kind = is_typedef     ? SymbolKind::TYPEDEF
                      : is_in_struct ? SymbolKind::MEMBER
                                     : SymbolKind::VARIABLE;
    bool is_expected = true;
    int count = token_count(parser);
    while (parser.i < count)
    {
        int i = parser.i;
        std::string_view token = token_text(parser, i);
        if (token == ";")
        {
            parser.i++;
            return;
        }
        if (token == "}")
        {
            return;
        }
        bool is_macro =
            is_name(parser, i) && (is(parser, i + 1, "*") || is_name(parser, i + 1)) &&
            token.find_first_of("abcdefghijklmnopqrstuvwxyz") == std::string_view::npos;
        if (is_macro)
        {
            parser.i++; // as in NEAR *NPRECT
        }
        else if (is_expected && is_name(parser, i))
        {
            bool is_own_name = is_typedef && token == parser_text(*parser.file, type);
            if (!is_own_name)
            {
                int index = add_symbol(parser, kind, i, start, parent);
                Symbol& symbol = parser.file->symbols[index];
                symbol.type = type;
                symbol.element = element;
                symbol.is_array = is(parser, i + 1, "[");
                std::string signature = is_typedef ? "typedef " : "";
                signature += parser_text(*parser.file, type);
                signature += " ";
                signature += token;
                PoolText text = add_text(parser, signature);
                parser.file->symbols[index].signature = text;
            }
            is_expected = false;
            parser.i++;
        }
        else if (token == ",")
        {
            is_expected = true;
            parser.i++;
        }
        else if (token == "(" || token == "[")
        {
            parser.i = std::max(i + 1, skip_brackets(parser, i));
        }
        else if (token == "{")
        {
            parser.i = skip_body(parser, i);
        }
        else
        {
            parser.i++;
        }
    }
}

// Read a function or variables: everything that isn't clear from its first word.
static void parse_general(Parser& parser, int start, int parent, std::string_view type_name,
                          bool is_typedef)
{
    int count = token_count(parser);
    int i = start;
    int name = -1;
    while (i < count)
    {
        std::string_view token = token_text(parser, i);
        if (token == "operator")
        {
            // operator+ and operator() and operator bool: the name runs up to the parameters
            int open = i + 1;
            if (is(parser, open, "("))
            {
                open += 2;
            }
            while (open < count && !is(parser, open, "(") && !is(parser, open, ";") &&
                   !is(parser, open, "}"))
            {
                open++;
            }
            if (!is(parser, open, "("))
            {
                parser.i = open;
                return;
            }
            parse_function(parser, start, i, open, parent);
            return;
        }
        if (token == "(")
        {
            if (i > start && is_attribute(token_text(parser, i - 1)))
            {
                i = std::max(i + 1, skip_brackets(parser, i));
                continue;
            }
            int end = skip_brackets(parser, i);
            if (is(parser, end, "(") && !is(parser, end - 1, "("))
            {
                // void (*name)(int): the name is the last one in the first brackets
                int pointer = -1;
                for (int j = i + 1; j < end - 1; j++)
                {
                    if (is_name(parser, j) && !is(parser, j + 1, "*") && !is(parser, j + 1, "::"))
                    {
                        pointer = j;
                        break;
                    }
                }
                bool is_pointer = pointer > i + 1 || is_typedef;
                if (pointer >= 0 && is_pointer)
                {
                    bool is_member =
                        parent >= 0 && parser.file->symbols[parent].kind == SymbolKind::STRUCT;
                    SymbolKind kind = is_typedef  ? SymbolKind::TYPEDEF
                                      : is_member ? SymbolKind::MEMBER
                                                  : SymbolKind::VARIABLE;
                    int index = add_symbol(parser, kind, pointer, start, parent);
                    std::string_view type;
                    std::string_view element;
                    read_type(parser, start, i, type, element);
                    parser.file->symbols[index].type = add_text(parser, type);
                    parser.file->symbols[index].signature =
                        add_text(parser, join_tokens(parser, start, skip_brackets(parser, end)));
                    parser.i = skip_statement(parser, end);
                    return;
                }
            }
            if (name < 0 || name != i - 1)
            {
                parser.i = skip_statement(parser, i);
                return;
            }

            std::string_view first = token_text(parser, i + 1);
            bool is_value = i + 1 < count && end > i + 2 &&
                            (parser.tokens[i + 1].kind == TokenKind::NUMBER ||
                             parser.tokens[i + 1].kind == TokenKind::STRING ||
                             parser.tokens[i + 1].kind == TokenKind::CHARACTER || first == "&" ||
                             first == "-");
            bool has_type = qualifier_start(parser, name) > start;
            bool is_constructor = token_text(parser, name) == type_name ||
                                  is(parser, name - 1, "~") ||
                                  token_text(parser, name) == qualifier(parser, name);
            if (is_typedef && has_type)
            {
                break; // typedef int Function(int);
            }
            if (!has_type && !is_constructor)
            {
                // A macro used on its own, like TEST(name) or Q_PROPERTY(...)
                parser.i = end;
                if (is(parser, parser.i, "{"))
                {
                    parser.i = skip_body(parser, parser.i);
                }
                return;
            }
            if (is_value && !is_constructor)
            {
                break; // Thing thing(1, 2);
            }
            parse_function(parser, start, name, i, parent);
            return;
        }
        if (token == ";" || token == "=" || token == "," || token == "[" || token == "{" ||
            token == ":")
        {
            break;
        }
        if (token == "}")
        {
            parser.i = i;
            return;
        }
        if (token == "<")
        {
            i = std::max(i + 1, skip_angles(parser, i));
            continue;
        }
        if (is_name(parser, i))
        {
            name = i;
        }
        i++;
    }

    if (name <= start || i >= count)
    {
        parser.i = i >= count ? count : skip_statement(parser, i);
        return;
    }

    std::string_view type;
    std::string_view element;
    read_type(parser, start, qualifier_start(parser, name), type, element);
    if (type.empty())
    {
        parser.i = skip_statement(parser, i);
        return;
    }
    PoolText type_text = add_text(parser, type);
    PoolText element_text = add_text(parser, element);

    int first_symbol = (int)parser.file->symbols.size();
    parser.i = name;
    std::string_view owner = qualifier(parser, name);
    parse_declarators(parser, start, parent, type_text, element_text, is_typedef);
    if (first_symbol < (int)parser.file->symbols.size())
    {
        // The first one can show its whole declaration, and belong to Struct::
        PoolText signature = add_text(parser, join_tokens(parser, start, i));
        parser.file->symbols[first_symbol].signature = signature;
        bool is_extern = is(parser, start, "extern");
        parser.file->symbols[first_symbol].is_definition = !is_extern;
        if (!owner.empty())
        {
            PoolText container = add_text(parser, owner);
            parser.file->symbols[first_symbol].container = container;
        }
    }
}

// Read a function from its parameters at open, to just past its body or ';'.
static void parse_function(Parser& parser, int start, int name, int open, int parent)
{
    int index = add_symbol(parser, SymbolKind::FUNCTION, name, start, parent);
    int type_end = qualifier_start(parser, name);
    std::string_view type;
    std::string_view element;
    read_type(parser, start, type_end, type, element);
    std::string_view owner = qualifier(parser, name);
    int i = skip_brackets(parser, open);

    PoolText type_text = add_text(parser, type);
    PoolText element_text = add_text(parser, element);
    PoolText signature = add_text(parser, join_tokens(parser, start, i));
    parser.file->symbols[index].type = type_text;
    parser.file->symbols[index].element = element_text;
    parser.file->symbols[index].signature = signature;
    if (!owner.empty())
    {
        PoolText container = add_text(parser, owner);
        parser.file->symbols[index].container = container;
    }
    if (is(parser, name, "operator") || is(parser, name - 1, "~"))
    {
        int from = is(parser, name, "operator") ? name : name - 1;
        PoolText full = add_text(parser, join_tokens(parser, from, open));
        parser.file->symbols[index].name = full;
    }

    int count = token_count(parser);
    while (i < count)
    {
        std::string_view token = token_text(parser, i);
        if (token == "{")
        {
            int end = skip_body(parser, i);
            set_body(parser, index, i, end);
            parser.i = end;
            return;
        }
        if (token == ";" || token == "=" || token == ",")
        {
            bool is_defaulted = token == "=" && is(parser, i + 1, "default");
            parser.file->symbols[index].is_definition = is_defaulted;
            parser.i = skip_statement(parser, i);
            return;
        }
        if (token == "}")
        {
            break;
        }
        if (token == ":")
        {
            // Constructor initializers: name(...) or name{...}, separated by commas
            i++;
            while (i < count && !is(parser, i, ";") && !is(parser, i, "}"))
            {
                while (i < count && !is(parser, i, "(") && !is(parser, i, "{") &&
                       !is(parser, i, ";") && !is(parser, i, "}"))
                {
                    i = is(parser, i, "<") ? std::max(i + 1, skip_angles(parser, i)) : i + 1;
                }
                i = is(parser, i, "(")   ? std::max(i + 1, skip_brackets(parser, i))
                    : is(parser, i, "{") ? skip_body(parser, i)
                                         : i;
                if (!is(parser, i, ","))
                {
                    break;
                }
                i++;
            }
            continue;
        }
        i = token == "(" || token == "[" ? std::max(i + 1, skip_brackets(parser, i)) : i + 1;
    }
    parser.file->symbols[index].is_definition = false;
    parser.i = i;
}

static int add_symbol(Parser& parser, SymbolKind kind, int name, int start, int parent)
{
    const ParseToken& token = parser.tokens[name];
    Symbol symbol;
    symbol.kind = kind;
    symbol.parent = parent;
    symbol.name = add_text(parser, token_text(parser, name));
    symbol.signature = symbol.name;
    if (parent >= 0)
    {
        symbol.container = parser.file->symbols[parent].name;
    }
    symbol.line = token.line;
    symbol.first_line = token.line;
    symbol.last_line = token.line;
    symbol.column = token.column;
    symbol.start = parser.tokens[start].start;
    symbol.body_start = token.start;
    symbol.body_end = token.start;
    parser.file->symbols.push_back(symbol);
    return (int)parser.file->symbols.size() - 1;
}

static PoolText add_text(Parser& parser, std::string_view text)
{
    PoolText result = { (int)parser.file->pool.size(), (int)text.size() };
    parser.file->pool += text;
    return result;
}

// The tokens as one line of text: comments gone, and one space wherever there was any.
static std::string join_tokens(const Parser& parser, int start, int end)
{
    std::string text;
    end = std::min(end, token_count(parser));
    for (int i = start; i < end && text.size() < (size_t)MAX_SIGNATURE; i++)
    {
        const ParseToken& token = parser.tokens[i];
        bool has_space =
            i > start && parser.tokens[i - 1].start + parser.tokens[i - 1].len < token.start;
        bool is_after_bracket = !text.empty() && text.back() == '(';
        if (has_space && !is_after_bracket && !is(parser, i, ")"))
        {
            text += ' ';
        }
        text += token_text(parser, i);
    }
    return text;
}

// Find the name of a type among the words before a variable: the last one outside <>, and the
// last one inside.
static void read_type(const Parser& parser, int start, int end, std::string_view& type,
                      std::string_view& element)
{
    int depth = 0;
    for (int i = start; i < end; i++)
    {
        std::string_view token = token_text(parser, i);
        if (token == "<")
        {
            depth++;
        }
        else if (token == ">")
        {
            depth--;
        }
        else if (token == "(")
        {
            i = std::max(i, skip_brackets(parser, i) - 1);
        }
        else if (is_word(parser, i) && depth == 0 && !is_attribute(token))
        {
            type = token;
            element = {};
        }
        else if (is_word(parser, i) && depth > 0)
        {
            element = token;
        }
    }
}

static bool is_attribute(std::string_view word)
{
    return word == "__declspec" || word == "__attribute__" || word == "alignas" ||
           word == "decltype" || word == "explicit" || word == "noexcept" || word == "requires" ||
           word == "CALLBACK" || word == "WINAPI" || word == "APIENTRY" || word == "__stdcall" ||
           word == "__cdecl" || word == "STDMETHODCALLTYPE" || word == "FAR" || word == "NEAR" ||
           word == "CONST";
}

// Where a name with its Struct:: before it starts.
static int qualifier_start(const Parser& parser, int name)
{
    int i = name;
    if (is(parser, i - 1, "~"))
    {
        i--;
    }
    while (is(parser, i - 1, "::"))
    {
        int before = i - 2;
        if (is(parser, before, ">"))
        {
            int depth = 0;
            while (before >= 0)
            {
                depth += is(parser, before, ">") ? 1 : is(parser, before, "<") ? -1 : 0;
                before--;
                if (depth == 0)
                {
                    break;
                }
            }
        }
        if (!is_name(parser, before))
        {
            return i - 1; // ::name
        }
        i = before;
    }
    return i;
}

// The Struct of Struct::name, or empty.
static std::string_view qualifier(const Parser& parser, int name)
{
    int start = qualifier_start(parser, name);
    int end = is(parser, name - 1, "~") ? name - 1 : name;
    std::string_view last;
    int depth = 0;
    for (int i = start; i < end; i++)
    {
        depth += is(parser, i, "<") ? 1 : is(parser, i, ">") ? -1 : 0;
        if (depth == 0 && is_name(parser, i))
        {
            last = token_text(parser, i);
        }
    }
    return last;
}

static void set_body(Parser& parser, int symbol, int open, int end)
{
    Symbol& target = parser.file->symbols[symbol];
    const ParseToken& last = parser.tokens[std::max(open, end - 1)];
    target.body_start = parser.tokens[open].start;
    target.body_end = last.start + last.len;
    target.last_line = last.line;
    target.first_line = std::min(target.line, parser.tokens[open].line);
    if (!is(parser, end - 1, "}"))
    {
        // Not closed yet: what is being typed below still belongs to it
        target.body_end =
            end < token_count(parser) ? parser.tokens[end].start : (int)parser.text.size();
    }
}

// -------------------------------------------------------------------------
// Inside a function
// -------------------------------------------------------------------------

// If a declaration starts here, add its variables and return where to go on, else start.
static int parse_local(const Parser& parser, int start, std::vector<Local>& locals)
{
    int i = start;
    while (is(parser, i, "const") || is(parser, i, "static") || is(parser, i, "constexpr") ||
           is(parser, i, "volatile") || is(parser, i, "struct") || is(parser, i, "enum") ||
           is(parser, i, "class") || is(parser, i, "typename") || is(parser, i, "register") ||
           is(parser, i, "thread_local"))
    {
        i++;
    }
    if (is(parser, i, "::"))
    {
        i++;
    }
    if (!is_word(parser, i))
    {
        return start;
    }

    // The type: words like unsigned int, or one name, maybe with :: and <>
    while (i < token_count(parser))
    {
        bool is_keyword = parser.tokens[i].kind == TokenKind::TYPE_KEYWORD;
        i++;
        if (is(parser, i, "<"))
        {
            int end = skip_angles(parser, i);
            if (end == i)
            {
                return start;
            }
            i = end;
        }
        if (is(parser, i, "::") && is_name(parser, i + 1))
        {
            i++;
            continue;
        }
        if (is_keyword && i < token_count(parser) &&
            parser.tokens[i].kind == TokenKind::TYPE_KEYWORD)
        {
            continue;
        }
        break;
    }
    int type_end = i;

    bool is_any = false;
    while (true)
    {
        while (is(parser, i, "*") || is(parser, i, "&") || is(parser, i, "const"))
        {
            i++;
        }
        if (is(parser, i, "[") && !is_any && is(parser, type_end - 1, "auto"))
        {
            // auto [a, b] = ...: names without a known type
            int end = skip_brackets(parser, i);
            int binding = 0;
            for (int j = i + 1; j < end - 1; j++)
            {
                if (is_name(parser, j))
                {
                    add_local(parser, start, type_end, j, locals);
                    locals.back().binding = binding++;
                    is_any = true;
                }
            }
            if (is_any && is(parser, end, ":"))
            {
                int range_end = end + 1;
                int depth = 0;
                while (range_end < token_count(parser) &&
                       !(is(parser, range_end, ")") && depth == 0))
                {
                    depth += is(parser, range_end, "(") ? 1 : is(parser, range_end, ")") ? -1 : 0;
                    range_end++;
                }
                for (Local& local : locals)
                {
                    bool is_from_here =
                        local.binding >= 0 && local.position > parser.tokens[start].start;
                    local.is_range = local.is_range || is_from_here;
                    local.initializer =
                        is_from_here ? join_tokens(parser, end + 1, range_end) : local.initializer;
                }
                return range_end;
            }
            return is_any ? end : start;
        }
        if (is(parser, i, "(") && is(parser, i + 1, "*") && is_name(parser, i + 2) &&
            is(parser, i + 3, ")") && is(parser, i + 4, "(") && !is_any)
        {
            add_local(parser, start, type_end, i + 2, locals); // void (*callback)(int)
            return i + 3;
        }
        if (!is_name(parser, i))
        {
            return is_any ? i : start;
        }
        int name = i;
        i++;
        std::string_view next = token_text(parser, i);
        bool is_declaration = next == "=" || next == ";" || next == "," || next == "[" ||
                              next == "{" || next == "(" || next == ":" || next == ")" ||
                              next.empty();
        if (!is_declaration || (next.empty() && name == token_count(parser) - 1 && !is_any))
        {
            return is_any ? name : start;
        }
        add_local(parser, start, type_end, name, locals);
        is_any = true;
        if (next == ":")
        {
            int end = i + 1;
            int depth = 0;
            while (end < token_count(parser) && !(is(parser, end, ")") && depth == 0))
            {
                depth += is(parser, end, "(") ? 1 : is(parser, end, ")") ? -1 : 0;
                end++;
            }
            locals.back().is_range = true;
            locals.back().initializer = join_tokens(parser, i + 1, end);
            return end;
        }

        // To the ',' before the next name, or the end
        int value = i;
        while (i < token_count(parser) && !is(parser, i, ",") && !is(parser, i, ";") &&
               !is(parser, i, ")") && !is(parser, i, "}"))
        {
            if (is(parser, i, "(") || is(parser, i, "["))
            {
                i = std::max(i + 1, skip_brackets(parser, i));
            }
            else if (is(parser, i, "{"))
            {
                // Might be a lambda the cursor is in: its inside is read as statements
                int end = skip_body(parser, i);
                if (end >= token_count(parser))
                {
                    return i;
                }
                i = end;
            }
            else
            {
                i++;
            }
        }
        if (next == "=")
        {
            locals.back().initializer = join_tokens(parser, value + 1, i);
        }
        if (!is(parser, i, ","))
        {
            return i;
        }
        i++;
    }
}

static void parse_parameters(const Parser& parser, int open, std::vector<Local>& locals)
{
    int end = skip_brackets(parser, open);
    int start = open + 1;
    int name = -1;
    bool has_value = false;
    for (int i = start; i < end; i++)
    {
        bool is_last = i == end - 1;
        if (is(parser, i, ",") || is_last)
        {
            if (name > start)
            {
                add_local(parser, start, name, name, locals);
            }
            start = i + 1;
            name = -1;
            has_value = false;
        }
        else if (is(parser, i, "="))
        {
            has_value = true;
        }
        else if (is(parser, i, "<"))
        {
            i = std::max(i, skip_angles(parser, i) - 1);
        }
        else if (is(parser, i, "(") || is(parser, i, "["))
        {
            if (is(parser, i + 1, "*") && is_name(parser, i + 2))
            {
                name = i + 2;
                has_value = true;
            }
            i = std::max(i, skip_brackets(parser, i) - 1);
        }
        else if (is_name(parser, i) && !has_value)
        {
            name = i;
        }
    }
}

static void add_local(const Parser& parser, int type_start, int type_end, int name,
                      std::vector<Local>& locals)
{
    std::string_view type;
    std::string_view element;
    read_type(parser, type_start, type_end, type, element);
    Local local;
    local.name = token_text(parser, name);
    local.type = type;
    local.element = element;
    local.signature = join_tokens(parser, type_start, type_end) + " " + local.name;
    local.is_array = is(parser, name + 1, "[");
    local.position = parser.tokens[name].start;
    locals.push_back(std::move(local));
}
