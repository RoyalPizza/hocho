#include "symbol_index.hpp"

#include "files.hpp"

static unsigned char to_lower(char c);
static void remove_refs(SymbolIndex& index, int file);

void symbol_index_clear(SymbolIndex& index)
{
    index = SymbolIndex{};
}

void symbol_index_set_file(SymbolIndex& index, const std::string& path, uint64_t write_time,
                           FileSymbols&& symbols)
{
    std::string key = files_key(path);
    int file = symbol_index_file(index, path);
    if (file < 0)
    {
        file = (int)index.files.size();
        index.files.push_back({});
        index.file_ids[key] = file;
    }
    remove_refs(index, file);

    IndexFile& entry = index.files[file];
    entry.path = path;
    entry.write_time = write_time;
    entry.symbols = std::move(symbols);
    for (int i = 0; i < (int)entry.symbols.symbols.size(); i++)
    {
        std::string name(parser_text(entry.symbols, entry.symbols.symbols[i].name));
        if (name.empty())
        {
            continue;
        }
        auto found = index.name_ids.find(name);
        int id = 0;
        if (found != index.name_ids.end())
        {
            id = found->second;
        }
        else
        {
            id = (int)index.names.size();
            index.names.push_back({ name, {} });
            index.names_by_letter[to_lower(name[0])].push_back(id);
            index.name_ids[name] = id;
        }
        index.names[id].refs.push_back({ file, i });
    }
    index.symbol_count += (int)entry.symbols.symbols.size();
}

void symbol_index_remove_file(SymbolIndex& index, const std::string& path)
{
    int file = symbol_index_file(index, path);
    if (file >= 0)
    {
        remove_refs(index, file); // its number stays taken, in case the file comes back
        index.files[file].write_time = 0;
    }
}

int symbol_index_file(const SymbolIndex& index, const std::string& path)
{
    auto found = index.file_ids.find(files_key(path));
    return found == index.file_ids.end() ? -1 : found->second;
}

const std::vector<SymbolRef>* symbol_index_find(const SymbolIndex& index, std::string_view name)
{
    auto found = index.name_ids.find(std::string(name));
    if (found == index.name_ids.end() || index.names[found->second].refs.empty())
    {
        return nullptr;
    }
    return &index.names[found->second].refs;
}

void symbol_index_with_prefix(const SymbolIndex& index, std::string_view prefix,
                              std::vector<int>& names)
{
    names.clear();
    if (prefix.empty())
    {
        return;
    }
    for (int id : index.names_by_letter[to_lower(prefix[0])])
    {
        const IndexName& name = index.names[id];
        if (name.refs.empty() || name.text.size() < prefix.size())
        {
            continue;
        }
        size_t i = 1;
        while (i < prefix.size() && to_lower(name.text[i]) == to_lower(prefix[i]))
        {
            i++;
        }
        if (i == prefix.size())
        {
            names.push_back(id);
        }
    }
}

const Symbol& symbol_index_symbol(const SymbolIndex& index, SymbolRef ref)
{
    return index.files[ref.file].symbols.symbols[ref.symbol];
}

std::string_view symbol_index_text(const SymbolIndex& index, SymbolRef ref, PoolText text)
{
    return parser_text(index.files[ref.file].symbols, text);
}

static unsigned char to_lower(char c)
{
    return (unsigned char)(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
}

static void remove_refs(SymbolIndex& index, int file)
{
    FileSymbols& old = index.files[file].symbols;
    for (const Symbol& symbol : old.symbols)
    {
        auto found = index.name_ids.find(std::string(parser_text(old, symbol.name)));
        if (found == index.name_ids.end())
        {
            continue;
        }
        std::vector<SymbolRef>& refs = index.names[found->second].refs;
        size_t kept = 0;
        for (size_t i = 0; i < refs.size(); i++)
        {
            if (refs[i].file != file)
            {
                refs[kept++] = refs[i];
            }
        }
        refs.resize(kept);
    }
    index.symbol_count -= (int)old.symbols.size();
    old = FileSymbols{};
}
