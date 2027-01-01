#pragma once

#include <string>
#include <vector>

// Runs one build command at a time and collects what it prints.

// Start a command line in a folder, as if typed in a terminal. Returns false if it can't be
// started, or one is still running.
bool build_process_start(const std::string& command, const std::string& directory);

// End the command and everything it started.
void build_process_stop();

// The lines printed since the last call. The one still being printed comes once it's complete.
void build_process_take_lines(std::vector<std::string>& lines);

bool build_process_is_running();

// Whether the command ended since the last call, and with which exit code.
bool build_process_take_finished(int& exit_code);

// Stop, and wait for the thread to end. Call before jobs_stop.
void build_process_shutdown();
