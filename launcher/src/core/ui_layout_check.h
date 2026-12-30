#pragma once

#include <string>
#include <vector>

namespace seconddesk::core {

struct UiRect {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    int width() const { return right - left; }
    int height() const { return bottom - top; }
};

struct UiControlBox {
    int id = 0;
    std::string name;
    UiRect rect;
    bool visible = true;
};

struct UiLayoutIssue {
    std::string description;
};

bool rectsOverlap(const UiRect& a, const UiRect& b);

// Verifies that every visible control has positive size, fits inside container
// bounds (not cut off), and does not overlap any other visible control.
std::vector<UiLayoutIssue> checkControlLayout(const UiRect& container,
                                              const std::vector<UiControlBox>& controls);

}  // namespace seconddesk::core
