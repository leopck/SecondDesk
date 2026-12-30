#include "core/ui_layout_check.h"

#include <algorithm>
#include <sstream>

namespace seconddesk::core {
namespace {

std::string formatBox(const UiControlBox& box) {
    std::ostringstream out;
    out << "'" << box.name << "' (id=" << box.id << ", [" << box.rect.left << "," << box.rect.top << ","
        << box.rect.right << "," << box.rect.bottom << "])";
    return out.str();
}

}  // namespace

bool rectsOverlap(const UiRect& a, const UiRect& b) {
    const int x1 = std::max(a.left, b.left);
    const int y1 = std::max(a.top, b.top);
    const int x2 = std::min(a.right, b.right);
    const int y2 = std::min(a.bottom, b.bottom);
    return x2 > x1 && y2 > y1;
}

std::vector<UiLayoutIssue> checkControlLayout(const UiRect& container,
                                              const std::vector<UiControlBox>& controls) {
    std::vector<UiLayoutIssue> issues;
    std::vector<const UiControlBox*> visible;
    visible.reserve(controls.size());
    for (const UiControlBox& box : controls) {
        if (!box.visible) {
            continue;
        }
        visible.push_back(&box);
        if (box.rect.width() <= 0 || box.rect.height() <= 0) {
            issues.push_back({"Control has zero or negative size: " + formatBox(box)});
            continue;
        }
        if (box.rect.left < container.left || box.rect.top < container.top ||
            box.rect.right > container.right || box.rect.bottom > container.bottom) {
            std::ostringstream out;
            out << "Control is cut off outside container [" << container.left << "," << container.top << ","
                << container.right << "," << container.bottom << "]: " << formatBox(box);
            issues.push_back({out.str()});
        }
    }
    for (std::size_t i = 0; i < visible.size(); ++i) {
        for (std::size_t j = i + 1; j < visible.size(); ++j) {
            if (rectsOverlap(visible[i]->rect, visible[j]->rect)) {
                issues.push_back({"Controls overlap: " + formatBox(*visible[i]) + " and " +
                                  formatBox(*visible[j])});
            }
        }
    }
    return issues;
}

std::vector<UiLayoutIssue> checkTextFit(const std::vector<UiTextFitCheck>& items) {
    std::vector<UiLayoutIssue> issues;
    for (const UiTextFitCheck& item : items) {
        if (item.text.empty()) {
            continue;
        }
        if (item.measuredWidth > item.availableWidth || item.measuredHeight > item.availableHeight) {
            std::ostringstream out;
            out << "Text does not fit in " << item.kind << " '" << item.text << "': needs "
                << item.measuredWidth << "x" << item.measuredHeight << ", available "
                << item.availableWidth << "x" << item.availableHeight;
            issues.push_back({out.str()});
        }
    }
    return issues;
}

}  // namespace seconddesk::core
