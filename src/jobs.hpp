#pragma once

#include "document.hpp"
#include "files.hpp"
#include "parser.hpp"
#include "search.hpp"

#include <string>
#include <vector>

// Work done on background threads, so the window never waits for the disk. Jobs go in one
// queue; results come back in another, and a wake event tells the main loop.

enum class JobKind
{
    LIST_FILES, // find the project's files
    PARSE,      // read a file and find its symbols
    SEARCH,     // look for text in some files
};

struct Job
{
    JobKind kind = JobKind::PARSE;
    int generation = 0; // jobs of an older project or search are skipped

    std::vector<std::string> paths; // folders to list, or files to parse or search
    std::vector<std::string> extensions;

    bool has_text = false; // PARSE: use text, which isn't saved yet, not the file
    std::string text;
    int version = 0;
    size_t change_count = 0; // edits that are in it
    int document_id = 0;
    bool is_system = false; // PARSE: paths are places to look for one of Windows' headers

    std::string needle;
    SearchOptions options;
};

struct SearchFile
{
    std::string path;
    std::vector<SearchHit> hits;
};

struct JobResult
{
    JobKind kind = JobKind::PARSE;
    int generation = 0;
    std::vector<FileEntry> entries; // LIST_FILES

    std::string path; // PARSE
    FileSymbols symbols;
    uint64_t write_time = 0;
    bool has_text = false;
    int version = 0;
    size_t change_count = 0;
    int document_id = 0;
    bool is_system = false;
    std::vector<Fold> folds;
    std::vector<LexState> line_states;

    std::vector<SearchFile> files; // SEARCH
};

// Start the threads. Returns false if Windows won't.
bool jobs_start();

// Stop after the running jobs; the rest of the queue is dropped.
void jobs_stop();

void jobs_push(Job&& job);

// Put a job before the others, for what the user is waiting for.
void jobs_push_first(Job&& job);

// Skip queued jobs of this kind with an older generation.
void jobs_set_generation(JobKind kind, int generation);

// Take up to max_count results.
void jobs_take_results(std::vector<JobResult>& results, int max_count);

// Jobs queued or running.
int jobs_pending();

// The event (a Win32 HANDLE) set when there is a result, and for others to set.
void* jobs_wake_event();
