// Searches names and contents below a folder in small steps, so typing stays smooth without threads.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct FoundFile { std::string path; uint32_t hits = 0; }; // hits: 0 for name matches

class FolderSearch {
public:
    void start(const std::string &root, std::string query); // an empty query clears the results
    void step(int budget_ms); // continues where the last step stopped
    bool running() const { return !directories_.empty() || !files_.empty(); }

    const std::vector<FoundFile> &by_name() const { return by_name_; }
    const std::vector<FoundFile> &by_content() const { return by_content_; }

private:
    void list(const std::string &directory);
    void scan(const std::string &path);

    std::string query_;
    std::vector<std::string> directories_, files_; // still to do
    std::vector<FoundFile> by_name_, by_content_;
};
