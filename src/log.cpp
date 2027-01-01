#include "log.hpp"

#include "files.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdarg>
#include <cstdio>

static FILE* log_file = nullptr;
static SRWLOCK log_lock = SRWLOCK_INIT; // the worker threads log too

static void write_line(const char* level, const char* format, va_list args);

void log_init(const std::string& directory)
{
    std::string path = directory + "\\hocho.log";
    if (_wfopen_s(&log_file, files_to_wide(path).c_str(), L"w") != 0)
    {
        log_file = nullptr;
    }
}

void log_shutdown()
{
    if (log_file != nullptr)
    {
        fclose(log_file);
        log_file = nullptr;
    }
}

void log_info(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    write_line("info", format, args);
    va_end(args);
}

void log_error(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    write_line("error", format, args);
    va_end(args);
}

void log_output(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
}

static void write_line(const char* level, const char* format, va_list args)
{
    SYSTEMTIME time;
    GetLocalTime(&time);
    AcquireSRWLockExclusive(&log_lock);
    FILE* out = log_file != nullptr ? log_file : stderr;
    fprintf(out, "%02d:%02d:%02d.%03d %s: ", time.wHour, time.wMinute, time.wSecond,
            time.wMilliseconds, level);
    vfprintf(out, format, args);
    fprintf(out, "\n");
    fflush(out);
    ReleaseSRWLockExclusive(&log_lock);
}
