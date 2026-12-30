#include "win32/win32_ui_internal.h"

#include "core/png_writer.h"
#include "core/ui_layout_check.h"

#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

namespace seconddesk::win32 {
namespace {

void pumpMessages() {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

void renderTree(HWND root, HWND current, HDC dc, int rootWidth, int rootHeight) {
    if (current == nullptr || !IsWindowVisible(current)) {
        return;
    }
    POINT origin{0, 0};
    MapWindowPoints(current, root, &origin, 1);
    RECT rc{};
    GetClientRect(current, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) {
        return;
    }

    const int saved = SaveDC(dc);
    IntersectClipRect(dc, origin.x, origin.y,
                      std::min(rootWidth, static_cast<int>(origin.x + rc.right)),
                      std::min(rootHeight, static_cast<int>(origin.y + rc.bottom)));
    SetViewportOrgEx(dc, origin.x, origin.y, nullptr);

    wchar_t className[64] = {};
    GetClassNameW(current, className, 64);
    const std::wstring cls(className);
    if (cls == L"BUTTON") {
        // Trigger owner-draw directly on our target DC so the screenshot matches
        // on-screen rendering even on headless CI runners.
        DRAWITEMSTRUCT dis{};
        dis.CtlType = ODT_BUTTON;
        dis.CtlID = static_cast<UINT>(GetDlgCtrlID(current));
        dis.itemAction = ODA_DRAWENTIRE;
        dis.itemState = IsWindowEnabled(current) ? 0U : ODS_DISABLED;
        if (GetFocus() == current) {
            dis.itemState |= ODS_FOCUS;
        }
        dis.hwndItem = current;
        dis.hDC = dc;
        dis.rcItem = rc;
        SendMessageW(GetParent(current), WM_DRAWITEM, static_cast<WPARAM>(dis.CtlID),
                     reinterpret_cast<LPARAM>(&dis));
    } else if (cls == L"EDIT") {
        SendMessageW(current, WM_PRINT, reinterpret_cast<WPARAM>(dc),
                     PRF_CLIENT | PRF_NONCLIENT | PRF_ERASEBKGND);
    } else {
        SendMessageW(current, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT | PRF_ERASEBKGND);
    }
    RestoreDC(dc, saved);

    // Render visible direct children in paint order (bottom to top in Z-order).
    std::vector<HWND> children;
    for (HWND child = GetWindow(current, GW_CHILD); child != nullptr;
         child = GetWindow(child, GW_HWNDNEXT)) {
        if (IsWindowVisible(child)) {
            children.push_back(child);
        }
    }
    for (auto it = children.rbegin(); it != children.rend(); ++it) {
        renderTree(root, *it, dc, rootWidth, rootHeight);
    }
}

bool captureClientToPng(HWND hwnd,
                        const std::wstring& path,
                        std::vector<core::UiTextFitCheck>& outLabelChecks,
                        std::string& error) {
    RECT client{};
    GetClientRect(hwnd, &client);
    const int width = static_cast<int>(client.right - client.left);
    const int height = static_cast<int>(client.bottom - client.top);
    if (width <= 0 || height <= 0) {
        error = "Window client area is empty.";
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;  // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 24;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC screenDc = GetDC(hwnd);
    HDC memDc = CreateCompatibleDC(screenDc);
    HBITMAP dib = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (screenDc != nullptr) {
        ReleaseDC(hwnd, screenDc);
    }
    if (memDc == nullptr || dib == nullptr || bits == nullptr) {
        if (dib != nullptr) DeleteObject(dib);
        if (memDc != nullptr) DeleteDC(memDc);
        error = "Could not allocate offscreen screenshot bitmap.";
        return false;
    }

    HGDIOBJ oldBmp = SelectObject(memDc, dib);
    setTextFitAuditSink(&outLabelChecks);
    renderTree(hwnd, hwnd, memDc, width, height);
    setTextFitAuditSink(nullptr);
    GdiFlush();

    const int stride = ((width * 3) + 3) & ~3;
    std::vector<std::uint8_t> rgb(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3U);
    const auto* bgr = static_cast<const std::uint8_t*>(bits);
    for (int y = 0; y < height; ++y) {
        const std::uint8_t* srcRow = bgr + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride);
        std::uint8_t* dstRow = rgb.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 3U;
        for (int x = 0; x < width; ++x) {
            dstRow[x * 3 + 0] = srcRow[x * 3 + 2];  // R
            dstRow[x * 3 + 1] = srcRow[x * 3 + 1];  // G
            dstRow[x * 3 + 2] = srcRow[x * 3 + 0];  // B
        }
    }

    SelectObject(memDc, oldBmp);
    DeleteObject(dib);
    DeleteDC(memDc);

    std::vector<std::uint8_t> png;
    if (!core::encodeRgbPng(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
                            rgb.data(), rgb.size(), png)) {
        error = "PNG encoding failed.";
        return false;
    }
    if (!writeBinaryFile(path, png.data(), png.size())) {
        error = "Could not write PNG file: " + narrow(path);
        return false;
    }
    return true;
}

std::vector<core::UiControlBox> collectDirectChildBoxes(HWND parent,
                                                        UINT dpi,
                                                        std::vector<std::string>& a11yIssues,
                                                        std::vector<core::UiTextFitCheck>& buttonFitChecks) {
    std::vector<core::UiControlBox> boxes;
    for (HWND child = GetWindow(parent, GW_CHILD); child != nullptr;
         child = GetWindow(child, GW_HWNDNEXT)) {
        if (!IsWindowVisible(child)) {
            continue;
        }
        RECT wr{};
        GetWindowRect(child, &wr);
        POINT tl{wr.left, wr.top};
        POINT br{wr.right, wr.bottom};
        ScreenToClient(parent, &tl);
        ScreenToClient(parent, &br);

        const int id = GetDlgCtrlID(child);
        const std::string text = narrow(getEditText(child));
        wchar_t clsBuf[64] = {};
        GetClassNameW(child, clsBuf, 64);
        const std::string cls = narrow(clsBuf);
        if (cls == "BUTTON") {
            if (text.empty()) {
                a11yIssues.push_back("Visible button has empty accessible text (id=" + std::to_string(id) + ")");
            } else {
                core::UiTextFitCheck fit;
                measureButtonTextFit(child, dpi, fit);
                buttonFitChecks.push_back(std::move(fit));
            }
        }
        core::UiControlBox box;
        box.id = id;
        box.name = text.empty() ? cls : text;
        box.rect = core::UiRect{tl.x, tl.y, br.x, br.y};
        box.visible = true;
        boxes.push_back(std::move(box));
    }
    return boxes;
}

void auditContainer(HWND parent, UINT dpi, const std::string& label, std::vector<std::string>& failures) {
    RECT rc{};
    GetClientRect(parent, &rc);
    const core::UiRect container{rc.left, rc.top, rc.right, rc.bottom};
    std::vector<std::string> a11y;
    std::vector<core::UiTextFitCheck> buttonFits;
    const auto boxes = collectDirectChildBoxes(parent, dpi, a11y, buttonFits);
    for (const std::string& issue : a11y) {
        failures.push_back("[" + label + "] " + issue);
    }
    const auto layoutIssues = core::checkControlLayout(container, boxes);
    for (const core::UiLayoutIssue& issue : layoutIssues) {
        failures.push_back("[" + label + "] " + issue.description);
    }
    const auto fitIssues = core::checkTextFit(buttonFits);
    for (const core::UiLayoutIssue& issue : fitIssues) {
        failures.push_back("[" + label + "] " + issue.description);
    }
}

}  // namespace

int executeUiTestSuite(const UiTestCallbacks& cb, const std::wstring& outputDir) {
    if (!ensureDirectory(outputDir)) {
        return 2;
    }

    std::vector<std::string> failures;
    std::vector<std::string> savedFiles;

    if (static_cast<int>(cb.navButtons.size()) != kNavCount) {
        failures.push_back("Expected 3 navigation buttons, found " + std::to_string(cb.navButtons.size()));
    }

    struct Combo {
        bool dark;
        const wchar_t* themeName;
        UINT dpi;
        int scalePct;
    };
    const Combo combos[] = {
        {true, L"dark", 96, 100},
        {false, L"light", 96, 100},
        {true, L"dark", 144, 150},
        {false, L"light", 144, 150},
    };
    const wchar_t* placeNames[kNavCount] = {L"computers", L"thispc", L"settings"};

    for (const Combo& combo : combos) {
        const int cw = scale(kLogicalWindowWidth, combo.dpi);
        const int ch = scale(kLogicalWindowHeight, combo.dpi);
        cb.applyThemeAndScale(combo.dark, combo.dpi, cw, ch);
        pumpMessages();

        for (int place = 0; place < kNavCount && place < static_cast<int>(cb.navButtons.size()); ++place) {
            // Press the navigation button like a real user click.
            SendMessageW(cb.navButtons[static_cast<std::size_t>(place)], BM_CLICK, 0, 0);
            pumpMessages();

            const std::string tag = narrow(placeNames[place]) + "_" + narrow(combo.themeName) + "_" +
                                    std::to_string(combo.scalePct) + "pct";

            if (cb.activeViewIndex() != place) {
                failures.push_back("[" + tag + "] Pressing navigation button " + std::to_string(place) +
                                   " did not switch active view (got " + std::to_string(cb.activeViewIndex()) + ")");
                continue;
            }

            View* view = cb.activeView();
            if (view == nullptr || view->hwnd() == nullptr) {
                failures.push_back("[" + tag + "] Active view window is null.");
                continue;
            }

            const int subTabs = view->subTabCountForTest();
            for (int sub = 0; sub < subTabs; ++sub) {
                if (subTabs > 1) {
                    view->selectSubTabForTest(sub);
                    pumpMessages();
                }
                const std::string fullTag =
                    subTabs > 1 ? (tag + "_" + narrow(view->subTabNameForTest(sub))) : tag;

                auditContainer(cb.mainHwnd, combo.dpi, fullTag + "/main", failures);
                auditContainer(view->hwnd(), combo.dpi, fullTag + "/view", failures);

                // Save PNG and audit every painted label's text fit in the same pass.
                const std::wstring fileName =
                    (sub == 0 ? (std::wstring(placeNames[place]) + L"_" + combo.themeName + L"_" +
                                 std::to_wstring(combo.scalePct) + L"pct.png")
                              : (std::wstring(placeNames[place]) + L"_" + view->subTabNameForTest(sub) +
                                 L"_" + combo.themeName + L"_" + std::to_wstring(combo.scalePct) + L"pct.png"));
                const std::wstring pngPath = joinPath(outputDir, fileName);
                std::vector<core::UiTextFitCheck> labelChecks;
                std::string pngError;
                if (!captureClientToPng(cb.mainHwnd, pngPath, labelChecks, pngError)) {
                    failures.push_back("[" + fullTag + "] " + pngError);
                } else {
                    savedFiles.push_back(narrow(fileName));
                }
                const auto labelFitIssues = core::checkTextFit(labelChecks);
                for (const core::UiLayoutIssue& issue : labelFitIssues) {
                    failures.push_back("[" + fullTag + "/paint] " + issue.description);
                }
            }
            if (subTabs > 1) {
                view->selectSubTabForTest(0);
                pumpMessages();
            }
        }
    }

    std::ostringstream report;
    report << "SecondDesk --ui-test report\n";
    report << "Screenshots saved: " << savedFiles.size() << "\n";
    for (const std::string& f : savedFiles) {
        report << "  - " << f << "\n";
    }
    report << "Failures: " << failures.size() << "\n";
    for (const std::string& fail : failures) {
        report << "  FAIL: " << fail << "\n";
    }
    writeUtf8File(joinPath(outputDir, L"ui-test-report.txt"), report.str());

    // The commands the launcher would run: one argument per line, a blank line after each
    // command. The installer test checks that the installed Moonlight understands them.
    std::ostringstream commands;
    int displayMode = 0;
    for (const core::StreamProfile& profile : core::ProfileManager::defaultProfiles()) {
        for (const core::HotkeyPreset& preset : core::HotkeyManager::presets()) {
            core::HotkeyManager hotkeys;
            hotkeys.loadPreset(preset.id);
            core::StreamCommandOptions options;
            options.host = "127.0.0.1";
            options.displayMode = static_cast<core::DisplayMode>(displayMode++ % 3);
            options.hotkeys = hotkeys.toCommandLineArgument();
            options.services.drive = options.services.print = options.services.mic = true;
            options.services.drivePort = 8090;
            options.services.printPort = 9100;
            options.services.micPort = 9200;
            for (const std::string& argument : core::buildStreamCommandArguments(profile, options)) {
                commands << argument << "\n";
            }
            commands << "\n";
        }
    }
    writeUtf8File(joinPath(outputDir, L"stream-commands.txt"), commands.str());

    return failures.empty() ? 0 : 1;
}

}  // namespace seconddesk::win32
