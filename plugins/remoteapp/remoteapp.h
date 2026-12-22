#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace seconddesk::remoteapp {

using WindowHandle = std::uintptr_t;

struct Rect {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;

    bool valid() const;
    std::int32_t width() const;
    std::int32_t height() const;
};

struct TrackedWindow {
    WindowHandle handle = 0;
    WindowHandle owner = 0;
    Rect rectangle;
    bool visible = true;
    std::int32_t zOrder = 0;
    std::string title;
};

struct TrackerSnapshot {
    std::uint64_t revision = 0;
    WindowHandle root = 0;
    std::optional<Rect> composite;
    std::vector<TrackedWindow> windows;
};

class WindowTracker {
public:
    explicit WindowTracker(WindowHandle root = 0);

    void setRoot(WindowHandle root, const Rect& rectangle = {},
                 bool visible = true, const std::string& title = {});
    bool upsert(const TrackedWindow& window);
    bool remove(WindowHandle handle);
    TrackerSnapshot snapshot() const;
    std::string toJson() const;
    std::uint64_t revision() const;

private:
    mutable std::mutex mutex_;
    WindowHandle root_ = 0;
    std::uint64_t revision_ = 0;
    std::map<WindowHandle, TrackedWindow> windows_;
};

const char* remoteAppIsolationLimits();

#ifdef _WIN32
class RemoteAppWatcher {
public:
    using UpdateCallback = std::function<void(const std::string&)>;
    RemoteAppWatcher(WindowHandle root, UpdateCallback callback);
    ~RemoteAppWatcher();
    RemoteAppWatcher(const RemoteAppWatcher&) = delete;
    RemoteAppWatcher& operator=(const RemoteAppWatcher&) = delete;

    bool start(std::string& error);
    void stop();
    void refresh();

private:
    void run();
    WindowTracker tracker_;
    UpdateCallback callback_;
    std::thread thread_;
    std::mutex stateMutex_;
    std::condition_variable condition_;
    bool ready_ = false;
    bool started_ = false;
    WindowHandle rootHandle_ = 0;
    std::uint32_t threadId_ = 0;
};
#endif

} // namespace seconddesk::remoteapp
