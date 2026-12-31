// Git and copying files: external programs that run one after the other while the window stays usable.
#include "app.h"
#include "file_store.h"
#include "paths.h"

#include <algorithm>
#include <filesystem>
#include <utility>

namespace {

constexpr size_t kMaxWatchedFolders = 500;

bool in_repository(const std::string &directory) { return !find_git_directory(directory).empty(); } // without one, git is never started

std::string first_line(std::string_view text) { return std::string(text.substr(0, text.find('\n'))); }

} // namespace

void App::queue_job(Job job) {
    const bool only_reads = reads_repository(job.kind), committing = process_.running() && job_.kind == Job::Kind::Commit;
    if (only_reads) std::erase_if(jobs_, [&](const Job &waiting) { return waiting.kind == job.kind; });
    const bool before_push = only_reads && !committing && push_waits(); // the network may be slow
    jobs_.insert(before_push ? jobs_.begin() : jobs_.end(), std::move(job));
    start_job();
}

void App::start_job() {
    while (!process_.running() && !jobs_.empty()) {
        job_ = std::move(jobs_.front());
        jobs_.erase(jobs_.begin());
        if (process_.start(job_.directory, job_.command)) return;
        notify("Cannot start another program");
        if (job_.kind == Job::Kind::Commit) drop_push();
    }
}

// A push is queued right behind its commit and is pointless without it.
void App::drop_push() {
    if (push_waits()) jobs_.erase(jobs_.begin());
}

bool App::job_ended() {
    if (!process_.finished()) return false;
    if (job_.kind == Job::Kind::Commit && process_.exit_code() != 0) drop_push();
    return true;
}

// While files are being changed, autosave has to wait.
bool App::changing_files() const {
    const auto changes = [](const Job &job) { return !reads_repository(job.kind) && job.kind != Job::Kind::Push && job.kind != Job::Kind::PushEarlier && job.kind != Job::Kind::Fetch; };
    return (process_.running() && changes(job_)) || std::ranges::any_of(jobs_, changes);
}

void App::finish_job() {
    if (!job_ended()) return;
    const bool succeeded = process_.exit_code() == 0;
    dirty_ = true;
    switch (job_.kind) {
        case Job::Kind::Status:
            git_ = succeeded ? parse_git_status(process_.output()) : GitStatus{};
            branch_ = succeeded ? parse_git_branch(process_.output()) : GitBranch{};
            watch_repository(succeeded ? parse_git_folders(process_.output(), job_.directory) : std::vector<std::string>{});
            break;
        case Job::Kind::Committed:
            if (TextFormat format; job_.path == editor_.path()) set_committed(succeeded ? std::optional(decode_text(process_.output(), format)) : std::nullopt);
            break;
        case Job::Kind::Commit:
            notify(!succeeded ? "Not committed: " + first_line(process_.output()) : push_waits() ? "Committed, pushing..." : "Committed");
            if (push_waits()) refresh_git();
            break;
        case Job::Kind::Push: notify(succeeded ? "Committed and pushed" : "Committed, but not pushed: " + git_push_error(process_.output())); break;
        case Job::Kind::PushEarlier: notify(succeeded ? "Pushed" : "Not pushed: " + git_push_error(process_.output())); break;
        case Job::Kind::Fetch:
            if (succeeded) merge_fetched();
            else notify("Not pulled: " + first_line(process_.output()));
            break;
        case Job::Kind::Merge: {
            const std::string result = first_line(process_.output());
            notify(!succeeded ? "Not pulled: " + result : result == "0" ? "Already up to date" : "Pulled " + result + (result == "1" ? " commit" : " commits"));
            folder_changed();
            break;
        }
        case Job::Kind::Revert: notify(succeeded ? "Changes reverted" : "Not reverted: " + first_line(process_.output())); break;
        case Job::Kind::Paste:
            if (!succeeded) notify("Not everything could be pasted: " + first_line(process_.output()));
            for (const Transfer &t : job_.transfers) if (t.move && !file_exists(t.source) && file_exists(t.target)) follow_move(t.source, t.target);
            folder_changed();
            break;
    }
    if (!reads_repository(job_.kind)) arm(Timer::GitStatus, 0);
    start_job();
}

void App::finish_all_jobs() {
    std::erase_if(jobs_, [](const Job &job) { return reads_repository(job.kind); });
    while (!jobs_.empty()) { // the last one goes on without us
        Waitable output{process_.handle()};
        if (process_.running()) wait_until_ready(output);
        if (process_.running() && !job_ended()) continue;
        start_job();
    }
}

// ---- Git ----

std::string App::repository_directory() const {
    const std::string directory = tree_.root().empty() ? std::string(parent_path(editor_.path())) : tree_.root();
    return in_repository(directory) ? directory : "";
}

void App::refresh_git() {
    refresh_committed();
    const std::string directory = repository_directory();
    if (directory.empty()) {
        if (!git_.empty() || branch_.tracked) dirty_ = true;
        git_.clear();
        branch_ = {};
        watch_repository({});
        return;
    }
    queue_job({.kind = Job::Kind::Status, .directory = directory, .command = git_status_command()});
}

// Closed folders show the state of what is in them, so changes there matter too. Those that git ignores are not among `folders`.
void App::watch_repository(std::vector<std::string> folders) {
    std::erase_if(folders, [](const std::string &path) { return path.contains("/."); });
    folders.resize(std::min(folders.size(), kMaxWatchedFolders));
    if (folders == repository_folders_) return;
    repository_folders_ = std::move(folders);
    update_watch();
}

// The document may lie in another repository than the folder in the sidebar.
void App::refresh_committed() {
    const std::string path = editor_.path(), directory(parent_path(path));
    std::error_code ec;
    const bool comparable = editing() && !std::filesystem::is_symlink(path, ec) && in_repository(directory); // of a link, git only knows where it leads
    if (!comparable) return set_committed({});
    queue_job({.kind = Job::Kind::Committed, .directory = directory, .command = git_committed_command(std::string(file_name(path))), .path = path});
}

GitState App::git_state(const std::string &path) const {
    const auto known = git_.find(path);
    return known == git_.end() ? GitState::None : known->second;
}

// Fetching may take long and changes no files, so it is a job of its own and editing goes on meanwhile.
void App::pull() {
    const std::string directory = repository_directory();
    if (directory.empty() || pulling()) return;
    queue_job({.kind = Job::Kind::Fetch, .directory = directory, .command = git_fetch_command()});
}

void App::merge_fetched() {
    if ((editor_.dirty() || card_changed()) && !save(false, false)) return notify("Not pulled: the open file could not be saved");
    jobs_.insert(jobs_.begin(), {.kind = Job::Kind::Merge, .directory = job_.directory, .command = git_merge_command()});
}

void App::push() {
    const std::string directory = repository_directory();
    if (directory.empty() || pushing()) return;
    queue_job({.kind = Job::Kind::PushEarlier, .directory = directory, .command = git_push_command()});
}

bool App::job_pending(std::initializer_list<Job::Kind> kinds) const {
    const auto wanted = [&](const Job &job) { return std::ranges::contains(kinds, job.kind); };
    return (process_.running() && wanted(job_)) || std::ranges::any_of(jobs_, wanted);
}

bool App::pulling() const { return job_pending({Job::Kind::Fetch, Job::Kind::Merge}); }
bool App::pushing() const { return job_pending({Job::Kind::Push, Job::Kind::PushEarlier}); }

void App::start_commit(bool and_push) {
    commit_pushes_ = and_push;
    field(Field::Commit).set("");
    focus(Field::Commit);
}

void App::commit(const std::string &message) {
    if (message.empty()) return notify("A commit needs a message");
    blur();
    if (!save(false, true)) return;
    const std::string path = editor_.path(), directory(parent_path(path));
    jobs_.push_back({.kind = Job::Kind::Commit, .directory = directory, .command = git_commit_command(path, message)});
    if (commit_pushes_) jobs_.push_back({.kind = Job::Kind::Push, .directory = directory, .command = git_push_command()});
    start_job();
}

void App::revert() {
    if (!save(false, true)) return; // the reload that follows must not find unsaved edits
    const std::string path = editor_.path();
    queue_job({.kind = Job::Kind::Revert, .directory = std::string(parent_path(path)), .command = git_revert_command(path)});
}
