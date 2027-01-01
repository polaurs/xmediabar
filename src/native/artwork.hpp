#pragma once
#include "folders.hpp"

namespace mb {
struct ArtQuery {
    Track track;
    fs::path file,folder;
    shared_ptr<FolderIndex> library;
    bool online=false,embedded=false;
};
struct Artwork {
    wstring identity,source;
    shared_ptr<const Picture> image;
};
Artwork find_artwork(ArtQuery const& query,std::atomic<bool> const& cancel);
shared_ptr<const Picture> data_art(wstring_view value);
class ArtService {
    std::thread thread;
    std::mutex mutex;
    std::condition_variable wake;
    bool stopping=false;
    std::atomic<bool> cancel=false;
    std::optional<ArtQuery> pending;
    shared_ptr<const Artwork> result;
    void run();
public:
    ~ArtService();
    void submit(ArtQuery query);
    shared_ptr<const Artwork> read();
    void close();
};
} // namespace mb
