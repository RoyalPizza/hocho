#include "dialogs.hpp"

#include "files.hpp"
#include "log.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>

static HWND parent = nullptr;

constexpr COMDLG_FILTERSPEC OPEN_FILTERS[] = {
    { L"Code and projects", L"*.hocho;*.c;*.cpp;*.cc;*.cxx;*.h;*.hpp;*.hh;*.hxx;*.inl" },
    { L"Hocho projects", L"*.hocho" },
    { L"All files", L"*.*" },
};
constexpr COMDLG_FILTERSPEC PROJECT_FILTER[] = { { L"Hocho project", L"*.hocho" } };

static bool show(IFileDialog* dialog, const std::string& directory, std::string& path);

void dialogs_set_parent(void* hwnd)
{
    parent = (HWND)hwnd;
}

bool dialogs_open_file(const std::string& directory, std::string& path)
{
    if (parent == nullptr)
    {
        return false;
    }
    IFileDialog* dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&dialog));
    if (FAILED(hr))
    {
        log_error("open dialog: 0x%08lX", (unsigned long)hr);
        return false;
    }
    dialog->SetFileTypes(ARRAYSIZE(OPEN_FILTERS), OPEN_FILTERS);
    bool is_picked = show(dialog, directory, path);
    dialog->Release();
    return is_picked;
}

bool dialogs_new_file(const std::string& directory, bool is_project, std::string& path)
{
    if (parent == nullptr)
    {
        return false;
    }
    IFileDialog* dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&dialog));
    if (FAILED(hr))
    {
        log_error("save dialog: 0x%08lX", (unsigned long)hr);
        return false;
    }
    dialog->SetTitle(is_project ? L"New project" : L"New file");
    if (is_project)
    {
        dialog->SetFileTypes(ARRAYSIZE(PROJECT_FILTER), PROJECT_FILTER);
        dialog->SetDefaultExtension(L"hocho");
    }
    bool is_picked = show(dialog, directory, path);
    dialog->Release();
    return is_picked;
}

static bool show(IFileDialog* dialog, const std::string& directory, std::string& path)
{
    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options)))
    {
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM);
    }
    IShellItem* folder = nullptr;
    if (!directory.empty() &&
        SUCCEEDED(SHCreateItemFromParsingName(files_to_wide(directory).c_str(), nullptr,
                                              IID_PPV_ARGS(&folder))))
    {
        dialog->SetFolder(folder);
        folder->Release();
    }

    bool is_picked = false;
    IShellItem* item = nullptr;
    if (SUCCEEDED(dialog->Show(parent)) && SUCCEEDED(dialog->GetResult(&item)))
    {
        PWSTR name = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &name)))
        {
            path = files_to_utf8(name);
            is_picked = true;
            CoTaskMemFree(name);
        }
        item->Release();
    }
    return is_picked;
}
