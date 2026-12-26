// Git and copying files: external programs that run one after the other while the window stays usable.
#include "app.h"
#include "file_store.h"
#include "paths.h"

#include <algorithm>
#include <utility>

namespace {

// The nearest repository above `directory`; without one, git is never started.
bool in_repository(std::string directory) {
    while (!directory.empty()) {
        if (file_exists(join_path(directory, ".git"))) return true;
        if (is_root(directory)) return false;
        directory = std::string(parent_path(directory));
    }
    return false;
}

std::string first_line(std::string_view text) { return std::string(text.substr(0, text.find('\n'))); }

} // namespace

void App::queue_job(Job job) {
    if (job.kind == Job::Kind::Status) std::erase_if(jobs_, [](const Job &waiting) { return waiting.kind == Job::Kind::Status; });
    jobs_.push_back(std::move(job));
    start_job();
}

void App::start_job() {
    while (!process_.running() && !jobs_.empty()) {
        job_ = std::move(jobs_.front());
        jobs_.erase(jobs_.begin());
        if (process_.start(job_.directory, job_.command)) return;
        notify("Cannot start another program");
    }
}

// While files are being changed, autosave has to wait.
bool App::changing_files() const {
    const auto changes = [](const Job &job) { return job.kind != Job::Kind::Status; };
    return (process_.running() && changes(job_)) || std::ranges::any_of(jobs_, changes);
}

void App::finish_job() {
    if (!process_.finished()) return;
    const bool succeeded = process_.exit_code() == 0;
    dirty_ = true;
    switch (job_.kind) {
        case Job::Kind::Status: git_ = succeeded ? parse_git_status(process_.output()) : GitStatus{}; break;
        case Job::Kind::Commit: notify(succeeded ? "Committed" : "Not committed: " + first_line(process_.output())); break;
        case Job::Kind::Revert: notify(succeeded ? "Changes reverted" : "Not reverted: " + first_line(process_.output())); break;
        case Job::Kind::Paste:
            if (!succeeded) notify("Not everything could be pasted: " + first_line(process_.output()));
            for (const Transfer &t : job_.transfers) if (t.move && !file_exists(t.source) && file_exists(t.target)) follow_move(t.source, t.target);
            folder_changed();
            break;
    }
    if (job_.kind != Job::Kind::Status) arm(Timer::GitStatus, 0);
    start_job();
}

void App::finish_all_jobs() {
    std::erase_if(jobs_, [](const Job &job) { return job.kind == Job::Kind::Status; });
    while (!jobs_.empty()) { // the last one goes on without us
        Waitable output{process_.handle()};
        if (process_.running()) wait_until_ready(output);
        if (process_.running() && !process_.finished()) continue;
        start_job();
    }
}

// ---- Git ----

void App::refresh_git() {
    const std::string directory = tree_.root().empty() ? std::string(parent_path(editor_.path())) : tree_.root();
    if (directory.empty() || !in_repository(directory)) {
        if (!git_.empty()) dirty_ = true;
        git_.clear();
        return;
    }
    queue_job({.kind = Job::Kind::Status, .directory = directory, .command = git_status_command()});
}

GitState App::git_state(const std::string &path) const {
    const auto known = git_.find(path);
    return known == git_.end() ? GitState::None : known->second;
}

void App::start_commit() {
    field(Field::Commit).set("");
    focus(Field::Commit);
}

void App::commit(const std::string &message) {
    if (message.empty()) return notify("A commit needs a message");
    blur();
    if (!save(false, true)) return;
    const std::string path = editor_.path();
    queue_job({.kind = Job::Kind::Commit, .directory = std::string(parent_path(path)), .command = git_commit_command(path, message)});
}

void App::revert() {
    if (!save(false, true)) return; // the reload that follows must not find unsaved edits
    const std::string path = editor_.path();
    queue_job({.kind = Job::Kind::Revert, .directory = std::string(parent_path(path)), .command = git_revert_command(path)});
}
