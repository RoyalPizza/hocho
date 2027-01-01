#pragma once

#include <string>

// Log to hocho.log in directory, overwriting the previous one. Without this call, or if the
// file can't be opened, messages go to stderr.
void log_init(const std::string& directory);

// Close the log file.
void log_shutdown();

// Write one line. Safe to call from any thread.
void log_info(const char* format, ...);
void log_error(const char* format, ...);

// Write a command-line program's result to stdout.
void log_output(const char* format, ...);
