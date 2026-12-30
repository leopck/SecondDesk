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

struct UiTextFitCheck {
    std::string kind;   // e.g. "button" or "label"
    std::string text;
    int measuredWidth = 0;
    int measuredHeight = 0;
    int availableWidth = 0;
    int availableHeight = 0;
};

bool rectsOverlap(const UiRect& a, const UiRect& b);

// Verifies that every visible control has positive size, fits inside container
// bounds (not cut off), and does not overlap any other visible control.
std::vector<UiLayoutIssue> checkControlLayout(const UiRect& container,
                                              const std::vector<UiControlBox>& controls);

// Verifies that measured text fits inside its available rectangle.
std::vector<UiLayoutIssue> checkTextFit(const std::vector<UiTextFitCheck>& items);

}  // namespace seconddesk::core
