#include "jobs.hpp"

#include "log.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <array>

constexpr int MAX_THREADS = 8;
constexpr int KIND_COUNT = 3;
constexpr int MAX_HITS_PER_FILE = 1000;

struct Queue
{
    std::vector<Job> jobs; // from next on
    size_t next = 0;
    std::vector<Job> first_jobs; // taken before the others, last in first out
    std::vector<JobResult> results;
    std::array<int, KIND_COUNT> generations = {};
    int running = 0;
    bool is_stopping = false;
};

static Queue queue;
static SRWLOCK queue_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE queue_changed = CONDITION_VARIABLE_INIT;
static HANDLE wake_event = nullptr;
static std::vector<HANDLE> threads;

static DWORD WINAPI run_thread(void*);
static bool take_job(Job& job);
static bool is_current(const Job& job);
static void run_job(const Job& job, JobResult& result);

bool jobs_start()
{
    queue = Queue{};
    wake_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (wake_event == nullptr)
    {
        return false;
    }
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    int count = std::clamp((int)info.dwNumberOfProcessors - 1, 1, MAX_THREADS);
    for (int i = 0; i < count; i++)
    {
        HANDLE thread = CreateThread(nullptr, 0, run_thread, nullptr, 0, nullptr);
        if (thread != nullptr)
        {
            SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL); // typing comes first
            threads.push_back(thread);
        }
    }
    return !threads.empty();
}

void jobs_stop()
{
    AcquireSRWLockExclusive(&queue_lock);
    queue.is_stopping = true;
    ReleaseSRWLockExclusive(&queue_lock);
    WakeAllConditionVariable(&queue_changed);
    for (HANDLE thread : threads)
    {
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
    }
    threads.clear();
    if (wake_event != nullptr)
    {
        CloseHandle(wake_event);
        wake_event = nullptr;
    }
}

void jobs_push(Job&& job)
{
    AcquireSRWLockExclusive(&queue_lock);
    queue.jobs.push_back(std::move(job));
    ReleaseSRWLockExclusive(&queue_lock);
    WakeConditionVariable(&queue_changed);
}

void jobs_push_first(Job&& job)
{
    AcquireSRWLockExclusive(&queue_lock);
    queue.first_jobs.push_back(std::move(job));
    ReleaseSRWLockExclusive(&queue_lock);
    WakeConditionVariable(&queue_changed);
}

void jobs_set_generation(JobKind kind, int generation)
{
    AcquireSRWLockExclusive(&queue_lock);
    queue.generations[(size_t)kind] = generation;
    ReleaseSRWLockExclusive(&queue_lock);
}

void jobs_take_results(std::vector<JobResult>& results, int max_count)
{
    results.clear();
    AcquireSRWLockExclusive(&queue_lock);
    size_t count = std::min(queue.results.size(), (size_t)max_count);
    for (size_t i = 0; i < count; i++)
    {
        results.push_back(std::move(queue.results[i]));
    }
    queue.results.erase(queue.results.begin(), queue.results.begin() + (long long)count);
    if (!queue.results.empty())
    {
        SetEvent(wake_event); // come back for the rest
    }
    ReleaseSRWLockExclusive(&queue_lock);
}

int jobs_pending()
{
    AcquireSRWLockExclusive(&queue_lock);
    int count = (int)(queue.jobs.size() - queue.next + queue.first_jobs.size()) + queue.running;
    ReleaseSRWLockExclusive(&queue_lock);
    return count;
}

void* jobs_wake_event()
{
    return wake_event;
}

static DWORD WINAPI run_thread(void*)
{
    Job job;
    while (take_job(job))
    {
        JobResult result;
        result.kind = job.kind;
        result.generation = job.generation;
        bool is_wanted = is_current(job);
        if (is_wanted)
        {
            run_job(job, result);
        }
        job = Job{}; // it can hold a whole file; don't keep that until the next one
        AcquireSRWLockExclusive(&queue_lock);
        queue.running--;
        if (is_wanted)
        {
            queue.results.push_back(std::move(result));
        }
        ReleaseSRWLockExclusive(&queue_lock);
        SetEvent(wake_event);
    }
    return 0;
}

// Wait for a job. Returns false when it's time to stop.
static bool take_job(Job& job)
{
    AcquireSRWLockExclusive(&queue_lock);
    while (!queue.is_stopping && queue.next == queue.jobs.size() && queue.first_jobs.empty())
    {
        SleepConditionVariableSRW(&queue_changed, &queue_lock, INFINITE, 0);
    }
    bool has_job = !queue.is_stopping;
    if (has_job && !queue.first_jobs.empty())
    {
        job = std::move(queue.first_jobs.back());
        queue.first_jobs.pop_back();
        queue.running++;
    }
    else if (has_job)
    {
        job = std::move(queue.jobs[queue.next++]);
        queue.running++;
        if (queue.next == queue.jobs.size())
        {
            queue.jobs = std::vector<Job>(); // give the memory back
            queue.next = 0;
        }
    }
    ReleaseSRWLockExclusive(&queue_lock);
    return has_job;
}

static bool is_current(const Job& job)
{
    AcquireSRWLockShared(&queue_lock);
    bool is_wanted =
        job.has_text || job.is_system || job.generation >= queue.generations[(size_t)job.kind];
    ReleaseSRWLockShared(&queue_lock);
    return is_wanted;
}

static void run_job(const Job& job, JobResult& result)
{
    switch (job.kind)
    {
        case JobKind::LIST_FILES:
            for (const std::string& folder : job.paths)
            {
                if (!files_list(folder, job.extensions, result.entries))
                {
                    log_error("can't list %s", folder.c_str());
                }
            }
            return;

        case JobKind::PARSE:
        {
            result.path = job.paths[0];
            result.is_system = job.is_system;
            for (size_t i = 1; i < job.paths.size() && files_write_time(result.path) == 0; i++)
            {
                result.path = job.paths[i];
            }
            result.has_text = job.has_text;
            result.version = job.version;
            result.write_time = files_write_time(result.path);
            if (job.has_text)
            {
                result.change_count = job.change_count;
                result.document_id = job.document_id;
                parser_parse(job.text, result.symbols, &result.line_states);
                document_find_folds(result.symbols, result.folds);
                return;
            }
            std::string text;
            if (files_read(result.path, text))
            {
                parser_parse(text, result.symbols);
            }
            return;
        }

        case JobKind::SEARCH:
        {
            std::string text;
            std::vector<int> positions;
            for (const std::string& path : job.paths)
            {
                if (!is_current(job))
                {
                    return;
                }
                if (!files_read(path, text))
                {
                    continue;
                }
                search_find(text, job.needle, job.options, MAX_HITS_PER_FILE, positions);
                if (!positions.empty())
                {
                    SearchFile file;
                    file.path = path;
                    search_hits(text, positions, (int)job.needle.size(), file.hits);
                    result.files.push_back(std::move(file));
                }
            }
            return;
        }
    }
}
