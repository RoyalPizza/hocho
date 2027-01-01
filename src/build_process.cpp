#include "build_process.hpp"

#include "files.hpp"
#include "jobs.hpp"
#include "log.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

constexpr int READ_SIZE = 16 * 1024;
constexpr DWORD EXIT_STOPPED = 1;
constexpr DWORD DRAIN_MILLISECONDS = 200; // for output still in the pipe after the end

struct BuildProcess
{
    HANDLE thread = nullptr;
    HANDLE process = nullptr;
    HANDLE job = nullptr; // holds every process the command starts
    HANDLE pipe = nullptr;

    // Shared with the thread, under lock
    std::vector<std::string> lines;
    bool is_running = false;
    bool is_finished = false;
    int exit_code = 0;
};

static BuildProcess build;
static SRWLOCK build_lock = SRWLOCK_INIT;

static DWORD WINAPI read_output(void*);
static DWORD WINAPI wait_for_end(void*);
static std::string to_utf8(const std::string& line);
static void close_handles();

bool build_process_start(const std::string& command, const std::string& directory)
{
    if (build_process_is_running())
    {
        return false;
    }
    close_handles();

    SECURITY_ATTRIBUTES inherited = { sizeof(inherited), nullptr, TRUE };
    HANDLE write_end = nullptr;
    if (!CreatePipe(&build.pipe, &write_end, &inherited, 0))
    {
        build.pipe = nullptr;
        return false;
    }
    SetHandleInformation(build.pipe, HANDLE_FLAG_INHERIT, 0);
    HANDLE null_input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    &inherited, OPEN_EXISTING, 0, nullptr);

    build.job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(build.job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));

    // Where this is set, cmd doesn't look for build.bat in the project's own folder
    SetEnvironmentVariableW(L"NoDefaultCurrentDirectoryInExePath", nullptr);

    // /s with quotes around everything: cmd takes the command exactly as written
    std::wstring line = files_to_wide("cmd.exe /d /s /c \"" + command + "\"");
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = null_input;
    startup.hStdOutput = write_end;
    startup.hStdError = write_end;
    PROCESS_INFORMATION process = {};
    BOOL is_started = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE,
                                     CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
                                     files_to_wide(directory).c_str(), &startup, &process);
    DWORD error = GetLastError();
    CloseHandle(write_end);
    if (null_input != INVALID_HANDLE_VALUE)
    {
        CloseHandle(null_input);
    }
    if (!is_started)
    {
        log_error("can't run '%s' in '%s': %lu", command.c_str(), directory.c_str(), error);
        close_handles();
        return false;
    }

    AssignProcessToJobObject(build.job, process.hProcess);
    build.process = process.hProcess;
    build.lines.clear();
    build.is_running = true;
    build.is_finished = false;
    ResumeThread(process.hThread);
    CloseHandle(process.hThread);
    build.thread = CreateThread(nullptr, 0, wait_for_end, nullptr, 0, nullptr);
    if (build.thread == nullptr)
    {
        build.is_running = false;
        close_handles();
        return false;
    }
    return true;
}

void build_process_stop()
{
    if (build_process_is_running() && build.job != nullptr)
    {
        TerminateJobObject(build.job, EXIT_STOPPED);
    }
}

void build_process_take_lines(std::vector<std::string>& lines)
{
    lines.clear();
    AcquireSRWLockExclusive(&build_lock);
    lines.swap(build.lines);
    ReleaseSRWLockExclusive(&build_lock);
}

bool build_process_is_running()
{
    AcquireSRWLockShared(&build_lock);
    bool is_running = build.is_running;
    ReleaseSRWLockShared(&build_lock);
    return is_running;
}

bool build_process_take_finished(int& exit_code)
{
    AcquireSRWLockExclusive(&build_lock);
    bool is_finished = build.is_finished;
    build.is_finished = false;
    exit_code = build.exit_code;
    ReleaseSRWLockExclusive(&build_lock);
    return is_finished;
}

void build_process_shutdown()
{
    build_process_stop();
    close_handles();
}

static DWORD WINAPI read_output(void*)
{
    std::string line;
    std::vector<char> data(READ_SIZE);
    DWORD read = 0;
    while (ReadFile(build.pipe, data.data(), (DWORD)data.size(), &read, nullptr) && read > 0)
    {
        std::vector<std::string> lines;
        for (DWORD i = 0; i < read; i++)
        {
            if (data[i] == '\n')
            {
                lines.push_back(to_utf8(line));
                line.clear();
            }
            else if (data[i] != '\0')
            {
                line += data[i];
            }
        }
        AcquireSRWLockExclusive(&build_lock);
        for (std::string& text : lines)
        {
            build.lines.push_back(std::move(text));
        }
        ReleaseSRWLockExclusive(&build_lock);
        SetEvent((HANDLE)jobs_wake_event());
    }
    if (!line.empty())
    {
        AcquireSRWLockExclusive(&build_lock);
        build.lines.push_back(to_utf8(line));
        ReleaseSRWLockExclusive(&build_lock);
    }
    return 0;
}

// The command has ended when its own process has, even if something it left behind (like
// MSVC's mspdbsrv) still holds the pipe open.
static DWORD WINAPI wait_for_end(void*)
{
    HANDLE reader = CreateThread(nullptr, 0, read_output, nullptr, 0, nullptr);
    WaitForSingleObject(build.process, INFINITE);
    if (reader != nullptr)
    {
        while (WaitForSingleObject(reader, DRAIN_MILLISECONDS) == WAIT_TIMEOUT)
        {
            CancelSynchronousIo(reader);
        }
        CloseHandle(reader);
    }
    DWORD exit_code = 0;
    GetExitCodeProcess(build.process, &exit_code);
    AcquireSRWLockExclusive(&build_lock);
    build.is_running = false;
    build.is_finished = true;
    build.exit_code = (int)exit_code;
    ReleaseSRWLockExclusive(&build_lock);
    SetEvent((HANDLE)jobs_wake_event());
    return 0;
}

// Compilers print UTF-8 or the console's code page; whatever isn't the first is the second.
static std::string to_utf8(const std::string& line)
{
    int len = (int)line.size();
    bool is_utf8 = len == 0 || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, line.data(), len,
                                                   nullptr, 0) > 0;
    if (is_utf8)
    {
        return line;
    }
    int size = MultiByteToWideChar(CP_OEMCP, 0, line.data(), len, nullptr, 0);
    std::wstring wide((size_t)size, L'\0');
    MultiByteToWideChar(CP_OEMCP, 0, line.data(), len, wide.data(), size);
    return files_to_utf8(wide.c_str(), size);
}

static void close_handles()
{
    if (build.thread != nullptr)
    {
        WaitForSingleObject(build.thread, INFINITE);
        CloseHandle(build.thread);
        build.thread = nullptr;
    }
    HANDLE* handles[] = { &build.process, &build.job, &build.pipe };
    for (HANDLE* handle : handles)
    {
        if (*handle != nullptr)
        {
            CloseHandle(*handle);
            *handle = nullptr;
        }
    }
}
