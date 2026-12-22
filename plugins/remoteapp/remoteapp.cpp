#include "remoteapp.h"

#include <algorithm>
#include <condition_variable>
#include <set>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#endif

namespace seconddesk::remoteapp {
namespace {

std::string jsonEscape(const std::string& value) {
    std::ostringstream output;
    output << std::hex;
    for (const unsigned char c : value) {
        switch (c) {
        case '\"': output << "\\\""; break;
        case '\\': output << "\\\\"; break;
        case '\b': output << "\\b"; break;
        case '\f': output << "\\f"; break;
        case '\n': output << "\\n"; break;
        case '\r': output << "\\r"; break;
        case '\t': output << "\\t"; break;
        default:
            if (c < 0x20U) {
                const char* digits = "0123456789abcdef";
                output << "\\u00" << digits[c >> 4U] << digits[c & 0x0fU];
            } else {
                output << static_cast<char>(c);
            }
        }
    }
    return output.str();
}

std::string handleString(WindowHandle handle) {
    return std::to_string(static_cast<std::uint64_t>(handle));
}

std::string rectJson(const Rect& rect) {
    return "{\"left\":" + std::to_string(rect.left) +
           ",\"top\":" + std::to_string(rect.top) +
           ",\"right\":" + std::to_string(rect.right) +
           ",\"bottom\":" + std::to_string(rect.bottom) + "}";
}

} // namespace

bool Rect::valid() const { return right > left && bottom > top; }
std::int32_t Rect::width() const { return right - left; }
std::int32_t Rect::height() const { return bottom - top; }

WindowTracker::WindowTracker(WindowHandle root) : root_(root) {}

void WindowTracker::setRoot(WindowHandle root, const Rect& rectangle,
                            bool visible, const std::string& title) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (root_ != root) {
        windows_.clear();
    }
    root_ = root;
    windows_.erase(root);
    if (root != 0) {
        windows_[root] = {root, 0, rectangle, visible, 0, title};
    }
    ++revision_;
}

bool WindowTracker::upsert(const TrackedWindow& window) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (window.handle == 0 || root_ == 0 ||
        (window.handle != root_ && window.owner != root_)) {
        return false;
    }
    TrackedWindow normalized = window;
    if (window.handle == root_) {
        normalized.owner = 0;
    }
    windows_[window.handle] = std::move(normalized);
    ++revision_;
    return true;
}

bool WindowTracker::remove(WindowHandle handle) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = windows_.find(handle);
    if (found == windows_.end()) {
        return false;
    }
    if (handle == root_) {
        windows_.clear();
    } else {
        windows_.erase(found);
    }
    ++revision_;
    return true;
}

TrackerSnapshot WindowTracker::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    TrackerSnapshot result;
    result.revision = revision_;
    result.root = root_;
    bool hasVisible = false;
    Rect combined{};
    for (const auto& item : windows_) {
        result.windows.push_back(item.second);
        if (!item.second.visible || !item.second.rectangle.valid()) {
            continue;
        }
        if (!hasVisible) {
            combined = item.second.rectangle;
            hasVisible = true;
        } else {
            combined.left = std::min(combined.left, item.second.rectangle.left);
            combined.top = std::min(combined.top, item.second.rectangle.top);
            combined.right = std::max(combined.right, item.second.rectangle.right);
            combined.bottom = std::max(combined.bottom, item.second.rectangle.bottom);
        }
    }
    std::sort(result.windows.begin(), result.windows.end(),
              [](const TrackedWindow& left, const TrackedWindow& right) {
                  if (left.zOrder != right.zOrder) {
                      return left.zOrder < right.zOrder;
                  }
                  return left.handle < right.handle;
              });
    if (hasVisible) {
        result.composite = combined;
    }
    return result;
}

std::string WindowTracker::toJson() const {
    const TrackerSnapshot state = snapshot();
    std::string json = "{\"revision\":" + std::to_string(state.revision) +
        ",\"root\":\"" + handleString(state.root) + "\",\"composite\":";
    json += state.composite ? rectJson(*state.composite) : "null";
    json += ",\"windows\":[";
    for (std::size_t i = 0; i < state.windows.size(); ++i) {
        if (i != 0) {
            json.push_back(',');
        }
        const auto& window = state.windows[i];
        json += "{\"handle\":\"" + handleString(window.handle) + "\",\"owner\":\"" +
            handleString(window.owner) + "\",\"rect\":" + rectJson(window.rectangle) +
            ",\"visible\":" + (window.visible ? "true" : "false") +
            ",\"zOrder\":" + std::to_string(window.zOrder) +
            ",\"title\":\"" + jsonEscape(window.title) + "\"}";
    }
    json += "]}";
    return json;
}

std::uint64_t WindowTracker::revision() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return revision_;
}

const char* remoteAppIsolationLimits() {
    return "RemoteApp tracking provides geometry metadata only. It is not an RDS RAIL "
           "channel and provides no server-side policy or security isolation. Windows "
           "window stations and desktop session boundaries still apply.";
}

#ifdef _WIN32
namespace {
std::mutex watchersMutex;
std::map<HWINEVENTHOOK, RemoteAppWatcher*> watchers;

std::string windowTitle(HWND window) {
    const int length = GetWindowTextLengthW(window);
    std::wstring title(static_cast<std::size_t>(length), L'\0');
    GetWindowTextW(window, title.data(), length + 1);
    int bytes = WideCharToMultiByte(CP_UTF8, 0, title.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string utf8(static_cast<std::size_t>(std::max(0, bytes - 1)), '\0');
    if (!utf8.empty()) {
        WideCharToMultiByte(CP_UTF8, 0, title.c_str(), -1, utf8.data(), bytes,
                            nullptr, nullptr);
    }
    return utf8;
}

Rect windowRectangle(HWND window) {
    RECT native{};
    GetWindowRect(window, &native);
    return {native.left, native.top, native.right, native.bottom};
}

void CALLBACK eventCallback(HWINEVENTHOOK hook, DWORD event, HWND window,
                            LONG objectId, LONG, DWORD, DWORD) {
    if (event == EVENT_OBJECT_LOCATIONCHANGE && objectId != OBJID_WINDOW) {
        return;
    }
    std::lock_guard<std::mutex> lock(watchersMutex);
    const auto found = watchers.find(hook);
    if (found != watchers.end()) {
        found->second->refresh();
    }
}
}

RemoteAppWatcher::RemoteAppWatcher(WindowHandle root, UpdateCallback callback)
    : tracker_(root), callback_(std::move(callback)), rootHandle_(root) {}
RemoteAppWatcher::~RemoteAppWatcher() { stop(); }

bool RemoteAppWatcher::start(std::string& error) {
    if (thread_.joinable()) {
        error = "The RemoteApp watcher is already running";
        return false;
    }
    HWND root = reinterpret_cast<HWND>(rootHandle_);
    if (root == nullptr || !IsWindow(root)) {
        error = "The selected window does not exist";
        return false;
    }
    ready_ = false;
    started_ = false;
    thread_ = std::thread(&RemoteAppWatcher::run, this);
    std::unique_lock<std::mutex> lock(stateMutex_);
    condition_.wait(lock, [&] { return ready_; });
    if (!started_) {
        error = "SetWinEventHook failed";
        return false;
    }
    return true;
}

void RemoteAppWatcher::stop() {
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        if (threadId_ != 0) {
            PostThreadMessageW(threadId_, WM_QUIT, 0, 0);
        }
    }
    if (thread_.joinable()) {
        thread_.join();
    }
}

void RemoteAppWatcher::refresh() {
    const HWND root = reinterpret_cast<HWND>(rootHandle_);
    if (!IsWindow(root)) {
        tracker_.remove(rootHandle_);
        callback_(tracker_.toJson());
        return;
    }
    const std::vector<TrackedWindow> previous = tracker_.snapshot().windows;
    std::set<WindowHandle> live{rootHandle_};
    std::map<HWND, int> zOrders;
    std::vector<HWND> owned;
    int zOrder = 0;
    for (HWND window = GetTopWindow(nullptr); window != nullptr;
         window = GetWindow(window, GW_HWNDNEXT)) {
        zOrders[window] = zOrder++;
        if (GetWindow(window, GW_OWNER) == root) {
            owned.push_back(window);
        }
    }
    tracker_.upsert({rootHandle_, 0, windowRectangle(root), IsWindowVisible(root) != 0,
                     zOrders.count(root) ? zOrders[root] : 0, windowTitle(root)});
    for (HWND window : owned) {
        const auto handle = reinterpret_cast<WindowHandle>(window);
        live.insert(handle);
        tracker_.upsert({handle, rootHandle_,
            windowRectangle(window), IsWindowVisible(window) != 0, zOrders[window],
            windowTitle(window)});
    }
    for (const TrackedWindow& window : previous) {
        if (live.count(window.handle) == 0) {
            tracker_.remove(window.handle);
        }
    }
    callback_(tracker_.toJson());
}

void RemoteAppWatcher::run() {
    threadId_ = GetCurrentThreadId();
    MSG message{};
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    HWINEVENTHOOK hook = SetWinEventHook(EVENT_OBJECT_CREATE,
        EVENT_OBJECT_LOCATIONCHANGE, nullptr, eventCallback, 0,
        GetWindowThreadProcessId(reinterpret_cast<HWND>(rootHandle_), nullptr),
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNTHREAD);
    {
        std::lock_guard<std::mutex> lock(watchersMutex);
        if (hook != nullptr) {
            watchers[hook] = this;
        }
    }
    refresh();
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        started_ = hook != nullptr;
        ready_ = true;
        condition_.notify_all();
    }
    if (hook == nullptr) {
        return;
    }
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    UnhookWinEvent(hook);
    {
        std::lock_guard<std::mutex> lock(watchersMutex);
        watchers.erase(hook);
    }
}

#endif

} // namespace seconddesk::remoteapp
