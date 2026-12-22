#include "remoteapp.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {
#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "CHECK failed at line " << __LINE__ << ": " #condition "\n"; \
        std::exit(1); \
    } \
} while (false)
}

int main() {
    using namespace seconddesk::remoteapp;
    WindowTracker tracker(100);
    CHECK(tracker.upsert({100, 0, {10, 20, 510, 420}, true, 2, "Main"}));
    CHECK(tracker.upsert({200, 100, {500, 350, 850, 650}, true, 1, "Popup \"A\""}));
    CHECK(tracker.upsert({201, 100, {0, 0, 90, 70}, false, 3, "Hidden"}));
    CHECK(!tracker.upsert({300, 999, {0, 0, 10, 10}, true, 0, "Unrelated"}));
    TrackerSnapshot state = tracker.snapshot();
    CHECK(state.windows.size() == 3);
    CHECK(state.composite);
    CHECK(state.composite->left == 10);
    CHECK(state.composite->top == 20);
    CHECK(state.composite->right == 850);
    CHECK(state.composite->bottom == 650);
    CHECK(state.windows[0].handle == 200);
    CHECK(state.windows[1].handle == 100);
    CHECK(state.revision == 3);

    const std::string json = tracker.toJson();
    CHECK(json.find("\"revision\":3") != std::string::npos);
    CHECK(json.find("\"right\":850") != std::string::npos);
    CHECK(json.find("Popup \\\"A\\\"") != std::string::npos);
    CHECK(json.find("\"visible\":false") != std::string::npos);
    CHECK(json.find("\"zOrder\":1") != std::string::npos);

    CHECK(tracker.upsert({200, 100, {450, 10, 700, 300}, true, 0, "Moved"}));
    state = tracker.snapshot();
    CHECK(state.composite->left == 10);
    CHECK(state.composite->top == 10);
    CHECK(state.composite->right == 700);
    CHECK(state.windows[0].handle == 200);
    CHECK(tracker.upsert({100, 0, {10, 20, 510, 420}, false, 4, "Main"}));
    state = tracker.snapshot();
    CHECK(state.composite->left == 450);
    CHECK(state.composite->bottom == 300);

    CHECK(tracker.remove(200));
    CHECK(!tracker.remove(200));
    state = tracker.snapshot();
    CHECK(!state.composite);
    CHECK(state.windows.size() == 2);
    CHECK(tracker.toJson().find("\"composite\":null") != std::string::npos);
    CHECK(tracker.remove(201));
    CHECK(tracker.snapshot().windows.size() == 1);

    CHECK(tracker.upsert({100, 0, {1, 2, 3, 4}, true, 0, "Restored"}));
    CHECK(tracker.upsert({201, 100, {4, 5, 6, 7}, true, 1, "Child"}));
    CHECK(tracker.remove(100));
    state = tracker.snapshot();
    CHECK(state.windows.empty());
    CHECK(!state.composite);

    WindowTracker second(0);
    CHECK(!second.upsert({1, 0, {0, 0, 1, 1}, true, 0, "No root"}));
    second.setRoot(1, {0, 0, 1, 1}, true, "Root");
    CHECK(tracker.revision() != second.revision());
    CHECK(std::string(remoteAppIsolationLimits()).find("not an RDS RAIL") !=
          std::string::npos);
    std::cout << "RemoteApp tests passed\n";
    return 0;
}
