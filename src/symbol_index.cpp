#include "symbol_index.hpp"

#include "files.hpp"

#include <algorithm>

constexpr size_t MIN_SLOTS = 1024;

static unsigned char to_lower(char c);
static int find_name(const SymbolIndex& index, std::string_view name, uint32_t hash);
static int add_name(SymbolIndex& index, std::string_view name, uint32_t hash);
static void grow_slots(SymbolIndex& index);
static void remove_ref(SymbolIndex& index, int name, SymbolRef ref);

void symbol_index_clear(SymbolIndex& index)
{
    index = SymbolIndex{};
}

void symbol_index_set_file(SymbolIndex& index, const std::string& path, uint64_t write_time,
                           FileSymbols&& symbols, bool is_system)
{
    int file = symbol_index_file(index, path);
    if (file < 0)
    {
        file = (int)index.files.size();
        index.files.push_back({});
        index.file_ids[files_key(path)] = file;
    }
    IndexFile& entry = index.files[(size_t)file];
    entry.path = path;
    entry.write_time = write_time;

    // Most edits are inside a function and change no names at all: leave those as they are
    int old_count = (int)entry.names.size();
    int count = (int)symbols.symbols.size();
    entry.names.resize((size_t)std::max(old_count, count), -1);
    for (int i = 0; i < (int)entry.names.size(); i++)
    {
        int old_name = i < old_count ? entry.names[(size_t)i] : -1;
        std::string_view name =
            i < count ? parser_text(symbols, symbols.symbols[(size_t)i].name) : std::string_view();
        if (old_name >= 0 && index.names[(size_t)old_name].text == name)
        {
            continue;
        }
        if (old_name >= 0)
        {
            remove_ref(index, old_name, { file, i });
        }
        entry.names[(size_t)i] = -1;
        if (!name.empty())
        {
            int id = add_name(index, name, symbols.symbols[(size_t)i].name_hash);
            index.names[(size_t)id].refs.push_back({ file, i });
            entry.names[(size_t)i] = id;
        }
    }
    entry.names.resize((size_t)count);
    entry.is_system = is_system;
    index.symbol_count += is_system ? 0 : count - (int)entry.symbols.symbols.size();
    entry.symbols = std::move(symbols);
}

void symbol_index_remove_file(SymbolIndex& index, const std::string& path)
{
    if (symbol_index_file(index, path) >= 0)
    {
        // Its number stays taken, in case the file comes back
        symbol_index_set_file(index, std::string(path), 0, FileSymbols{});
    }
}

int symbol_index_file(const SymbolIndex& index, const std::string& path)
{
    auto found = index.file_ids.find(files_key(path));
    return found == index.file_ids.end() ? -1 : found->second;
}

const std::vector<SymbolRef>* symbol_index_find(const SymbolIndex& index, std::string_view name)
{
    int id = find_name(index, name, parser_hash(name));
    if (id < 0 || index.names[(size_t)id].refs.empty())
    {
        return nullptr;
    }
    return &index.names[(size_t)id].refs;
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
        const IndexName& name = index.names[(size_t)id];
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

SymbolRef symbol_index_best(const SymbolIndex& index, const std::vector<SymbolRef>& refs)
{
    for (SymbolRef ref : refs)
    {
        if (!index.files[(size_t)ref.file].is_system)
        {
            return ref;
        }
    }
    return refs.front();
}

const Symbol& symbol_index_symbol(const SymbolIndex& index, SymbolRef ref)
{
    return index.files[(size_t)ref.file].symbols.symbols[(size_t)ref.symbol];
}

std::string_view symbol_index_text(const SymbolIndex& index, SymbolRef ref, PoolText text)
{
    return parser_text(index.files[(size_t)ref.file].symbols, text);
}

static unsigned char to_lower(char c)
{
    return (unsigned char)(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
}

// The number of a name, or -1.
static int find_name(const SymbolIndex& index, std::string_view name, uint32_t hash)
{
    if (index.slots.empty())
    {
        return -1;
    }
    size_t mask = index.slots.size() - 1;
    for (size_t slot = hash & mask; index.slots[slot] >= 0; slot = (slot + 1) & mask)
    {
        const IndexName& candidate = index.names[(size_t)index.slots[slot]];
        if (candidate.hash == hash && candidate.text == name)
        {
            return index.slots[slot];
        }
    }
    return -1;
}

// The number of a name, new if needed.
static int add_name(SymbolIndex& index, std::string_view name, uint32_t hash)
{
    int id = find_name(index, name, hash);
    if (id >= 0)
    {
        return id;
    }
    if ((index.names.size() + 1) * 2 > index.slots.size())
    {
        grow_slots(index);
    }
    id = (int)index.names.size();
    index.names.push_back({ std::string(name), {}, hash });
    index.names_by_letter[to_lower(name[0])].push_back(id);
    size_t mask = index.slots.size() - 1;
    size_t slot = hash & mask;
    while (index.slots[slot] >= 0)
    {
        slot = (slot + 1) & mask;
    }
    index.slots[slot] = id;
    return id;
}

static void grow_slots(SymbolIndex& index)
{
    index.slots.assign(std::max(MIN_SLOTS, index.slots.size() * 2), -1);
    size_t mask = index.slots.size() - 1;
    for (int id = 0; id < (int)index.names.size(); id++)
    {
        size_t slot = index.names[(size_t)id].hash & mask;
        while (index.slots[slot] >= 0)
        {
            slot = (slot + 1) & mask;
        }
        index.slots[slot] = id;
    }
}

static void remove_ref(SymbolIndex& index, int name, SymbolRef ref)
{
    std::vector<SymbolRef>& refs = index.names[(size_t)name].refs;
    for (size_t i = 0; i < refs.size(); i++)
    {
        if (refs[i].file == ref.file && refs[i].symbol == ref.symbol)
        {
            refs.erase(refs.begin() + (long long)i);
            return;
        }
    }
}
