#pragma once

#include <string>

// Windows' own file dialogs. They block until the user is done.

// The window they belong to (an HWND). Without one, every dialog counts as cancelled.
void dialogs_set_parent(void* hwnd);

// Ask for a file to open. Returns false if cancelled.
bool dialogs_open_file(const std::string& directory, std::string& path);

// Ask where to put a new file. For a project, its name gets .hocho at the end. Returns false
// if cancelled.
bool dialogs_new_file(const std::string& directory, bool is_project, std::string& path);
