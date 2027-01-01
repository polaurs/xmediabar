#pragma once
#include "common.hpp"
#include <unordered_map>

namespace mb {
// Shared by the artwork and lyrics workers. The UI swaps the entire object
// when the user changes the source list and never waits on a directory walk.
class FolderIndex {
    vector<fs::path> roots, directories;
    std::unordered_multimap<wstring,size_t> files;
    std::mutex mutex;
    Tick expires=0;
    bool scan(std::atomic<bool> const& cancelled);
public:
    std::atomic<int> count{-1}; // -1 idle, -2 building
    std::atomic<bool> incomplete{false};
    explicit FolderIndex(vector<wstring> const& locations);
    vector<fs::path> find(vector<wstring> const& stems,std::atomic<bool> const& cancelled);
};
bool local_path(wstring_view path);
bool available_file(fs::path const& path);
} // namespace mb
