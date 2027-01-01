#pragma once

#include <string>
#include <string_view>

// Reading what compilers print. This is all Hocho knows about them: lines that name a file and
// a line number, and the words error and warning.

enum class OutputKind
{
    PLAIN,
    WARNING,
    FAILURE, // an error; ERROR is a macro in windows.h
};

struct OutputLine
{
    std::string text;
    OutputKind kind = OutputKind::PLAIN;
    std::string path;         // as printed; empty if the line names no place
    int line = -1;            // from 0
    int column = -1;          // from 0, or -1
    std::string message;      // what comes after the place
    bool is_repeated = false; // the same as one before it
};

// Read one line of output. Colour codes are taken out.
OutputLine build_output_parse(std::string_view text);
