// SPDX-License-Identifier: BSD-3-Clause
#include "capture.inc"
static void previewModes(Window &s, HWND wnd) {
    wchar_t preview[32768]{};
    if (GetEnvironmentVariableW(L"TN_TEST_WORKSPACE_PREVIEW", preview, 32768)) {
        const bool language = chinese, wasDark = s.dark;
        const auto mode = s.mode;
        const auto subtitle = s.model.subtitle;
        auto resetFonts = [&] {
            for (auto &family : s.fonts)
                for (auto &font : family)
                    font.Reset();
        };
        auto capture = [&](const wchar_t *variant, bool zh) {
            auto file = wstring(preview) + L"\\Windows-send-mode-" + variant + (s.dark ? L"-dark" : L"") +
                        (zh ? L"-zh.png" : L"-en.png");
            captureClient(wnd, file);
        };
        for (bool zh : {false, true}) {
            chinese = zh;
            resetFonts();
            s.model.subtitle = wstring(tr(L"已连接", L"Connected")) + L" · 100.64.0.1";
            for (bool dark : {false, true})
                for (bool narrow : {false, true}) {
                    s.dark = dark;
                    s.c = palette(dark);
                    s.mode = narrow ? SendMode::ChooseEachTime : SendMode::Checked;
                    auto dim = windowSize(narrow ? 360 : 1548, narrow ? 620 : 820, s.dpi);
                    SetWindowPos(wnd, nullptr, 0, 0, dim.cx, dim.cy, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
                    s.scrollTo(0);
                    capture(narrow ? L"compact" : L"wide", zh);
                    if (narrow) {
                        s.scrollTo(s.total);
                        capture(L"compact-devices", zh);
                    } else {
                        SendMessageW(s.sidebarToggle, BM_CLICK, 0, 0);
                        UI_CHECK(s.side == ui::navNarrow);
                        capture(L"collapsed", zh);
                        auto small = windowSize(360, 620, s.dpi);
                        SetWindowPos(wnd, nullptr, 0, 0, small.cx, small.cy,
                                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
                        UI_CHECK(!IsWindowVisible(s.sidebarToggle) && s.side == ui::navNarrow);
                        SetWindowPos(wnd, nullptr, 0, 0, dim.cx, dim.cy,
                                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
                        UI_CHECK(IsWindowVisible(s.sidebarToggle) && s.side == ui::navNarrow);
                        SendMessageW(s.sidebarToggle, BM_CLICK, 0, 0);
                        UI_CHECK(s.side == ui::navWide);
                    }
                }
        }
        chinese = language;
        resetFonts();
        s.mode = mode;
        s.model.subtitle = subtitle;
        s.dark = wasDark;
        s.c = palette(wasDark);
        s.scrollTo(0);
    }
}
static void previewPages(Window &s, HWND wnd) {
    wchar_t previewDir[32768]{};
    if (GetEnvironmentVariableW(L"TN_TEST_WORKSPACE_PREVIEW", previewDir, 32768)) {
        auto sz = windowSize(840, 630, GetDpiForWindow(wnd));
        SetWindowPos(wnd, nullptr, 0, 0, sz.cx, sz.cy, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
        const bool responsive = GetEnvironmentVariableW(L"TN_TEST_REFLOW", nullptr, 0) != 0;
        for (int shot = 0; shot < (responsive ? 14 : 8); ++shot) {
            bool networkShot = shot == (responsive ? 10 : 4);
            bool homeShot = shot == 0 || shot == (responsive ? 11 : 5) || shot == (responsive ? 12 : 6);
            bool settingsShot = shot == (responsive ? 13 : 7);
            if (homeShot || settingsShot || networkShot) {
                auto dim = windowSize(shot == (responsive ? 11 : 5) ? 360 : 920,
                                      shot == (responsive ? 11 : 5) ? 620
                                      : homeShot                    ? 820
                                                                    : 690,
                                      GetDpiForWindow(wnd));
                SetWindowPos(wnd, nullptr, 0, 0, dim.cx, dim.cy, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
            } else if (shot >= 4) {
                auto width = shot >= 8    ? 820
                             : (shot % 2) ? 1100
                                          : 320,
                     height = shot >= 8    ? 650
                              : (shot % 2) ? 740
                                           : 570;
                auto dim = windowSize(width, height, GetDpiForWindow(wnd));
                SetWindowPos(wnd, nullptr, 0, 0, dim.cx, dim.cy, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
            }
            s.switchPage(homeShot                   ? ui::Page::Home
                         : settingsShot             ? ui::Page::Settings
                         : networkShot              ? ui::Page::Network
                         : (shot == 4 || shot == 5) ? ui::Page::Settings
                                                    : ui::Page::Shares);
            if (homeShot || settingsShot || networkShot) {
                s.dark = shot == (responsive ? 12 : 6);
                s.c = palette(s.dark);
            }
            if (homeShot)
                s.mode = shot == (responsive ? 11 : 5) ? SendMode::ChooseEachTime : SendMode::Checked;
            if (shot >= 4)
                s.scrollTo(0);
            if (shot == 8) {
                desktopInputCue(wnd, WM_LBUTTONDOWN);
                auto copy = GetDlgItem(s.drive, TD_COPY_WEBDAV);
                require(copy);
                SetFocus(copy);
                MSG m{};
                while (PeekMessageW(&m, wnd, TN_DRIVE_REMEASURE, TN_DRIVE_REMEASURE, PM_REMOVE))
                    DispatchMessageW(&m);
            }
            if (shot == 4 && !networkShot && !homeShot)
                SendMessageW(s.drive, TN_DRIVE_FIXTURE_POLICY, 3, 0);
            if (shot == 1 || (shot == 4 && !networkShot && !homeShot))
                SendMessageW(s.drive, TN_DRIVE_FIXTURE_ROWS, shot == 1, 0);
            if (shot == 1)
                require(!IsWindowVisible(GetDlgItem(s.drive, TD_POLICY)) &&
                        !IsWindowVisible(GetDlgItem(s.drive, TD_CONSOLE)));
            if (shot == 2 || shot == 3 || shot == 9) {
                SendMessageW(s.drive, TN_DRIVE_FIXTURE_POLICY, 0, 0);
                MSG m{};
                while (PeekMessageW(&m, wnd, TN_DRIVE_REMEASURE, TN_DRIVE_REMEASURE, PM_REMOVE))
                    DispatchMessageW(&m);
                require(s.guideOnly);
                wchar_t visibleUrl[128]{};
                GetDlgItemTextW(s.drive, TD_CONSOLE, visibleUrl, 128);
                require(std::wstring_view(visibleUrl) == ui::share::policyUrl);
                for (HWND c = GetWindow(s.drive, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
                    require(bool(IsWindowVisible(c)) ==
                            (GetDlgCtrlID(c) == TD_SETUP_NOTE || GetDlgCtrlID(c) == TD_CONSOLE ||
                             GetDlgCtrlID(c) == TD_POLICY));
            }
            if (shot == 2 || shot == 3) {
                auto field = GetDlgItem(s.drive, TD_POLICY);
                require(field);
                RECT bounds{};
                GetClientRect(wnd, &bounds);
                SendMessageW(wnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(bounds.right, bounds.bottom));
                s.scrollTo(s.total);
                wchar_t text[4096]{};
                GetWindowTextW(field, text, 4096);
                const wstring policy = text;
                auto start = policy.find(L"  \"nodeAttrs\""), end = policy.find(L"  \"grants\"");
                require(start < end && end < policy.size());
                SetFocus(field);
                SendMessageW(field, EM_SETSEL, shot == 2 ? 1 : 0, shot == 2 ? (LPARAM)(end - 2) : 0);
                SendMessageW(field, EM_LINESCROLL, 0, -1000);
            }
            wstring title = networkShot    ? L"network"
                            : settingsShot ? L"settings"
                            : homeShot     ? (shot == 0 ? L"home"
                                              : s.dark  ? L"home-dark"
                                                        : L"home-compact")
                            : shot == 1    ? L"shares"
                                           : std::to_wstring(shot);
            wstring file = wstring(previewDir) + wchar_t(92) + L"Windows-" + title + L".png";
            captureClient(wnd, file);
        }
        s.dark = false;
        s.c = palette(false);
        SendMessageW(s.drive, TN_DRIVE_FIXTURE_POLICY, 3, 0);
        s.switchPage(ui::Page::Settings);
        // Render the actual same-page sharing controls at both breakpoints and
        // permissions, with a fresh native dialog for each language.
        bool originalLanguage = chinese;
        for (bool language : {false, true}) {
            chinese = language;
            for (auto &family : s.fonts)
                for (auto &font : family)
                    font.Reset();
            DestroyWindow(s.drive);
            s.drive = nullptr;
            s.driveState.reset();
            s.switchPage(ui::Page::Shares);
            for (int width : {1548, 360}) {
                auto dim = windowSize(width, 760, s.dpi);
                SetWindowPos(wnd, nullptr, 0, 0, dim.cx, dim.cy, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
                for (int variant : {0, 1, 2, 3, 4, 5, 6, 7, 8}) {
                    s.dark = variant == 3 || variant == 6 || variant == 8;
                    s.c = palette(s.dark);
                    SendMessageW(s.drive, TN_DRIVE_FIXTURE_POLICY, variant == 2 ? 1 : 3, s.dark ? 1 : 2);
                    SendMessageW(s.drive, TN_DRIVE_FIXTURE_EDIT, 0, 0);
                    SendMessageW(s.drive, TN_DRIVE_FIXTURE_ROWS, variant == 0 || variant >= 3, 0);
                    if (variant >= 4)
                        SendMessageW(s.drive, TN_DRIVE_FIXTURE_EDIT,
                                     variant == 7                   ? 3
                                     : variant == 5 || variant == 8 ? 2
                                                                    : 1,
                                     variant == 8);
                    MSG m{};
                    while (PeekMessageW(&m, wnd, TN_DRIVE_REMEASURE, TN_DRIVE_REMEASURE, PM_REMOVE))
                        DispatchMessageW(&m);
                    s.scrollTo(0);
                    if (variant == 7) {
                        require(!IsWindowVisible(GetDlgItem(s.drive, TD_NAME)));
                        require(IsWindowVisible(GetDlgItem(s.drive, TD_CONFIRM_EDIT)));
                    } else if (variant >= 4) {
                        require(IsWindowVisible(GetDlgItem(s.drive, TD_NAME)));
                        for (int id : {TD_WEBDAV_URL, TD_LIST})
                            require(IsWindowVisible(GetDlgItem(s.drive, id)));
                        require(GetParent(GetDlgItem(s.drive, TD_NAME)) == s.drive && !s.guideOnly);
                        if (variant == 5 || variant == 8) {
                            auto list = GetDlgItem(s.drive, TD_LIST);
                            if (variant == 8) {
                                auto other = windowSize(width == 360 ? 920 : 360, 340, s.dpi);
                                SetWindowPos(wnd, nullptr, 0, 0, other.cx, other.cy,
                                             SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
                                SetWindowPos(wnd, nullptr, 0, 0, dim.cx, dim.cy,
                                             SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
                                wchar_t value[64]{};
                                GetDlgItemTextW(s.drive, TD_NAME, value, 64);
                                require(wstring(value) == L"projects");
                                s.scrollTo(0);
                            }
                            RECT row{}, field{}, bounds{};
                            require(SendMessageW(list, LB_GETITEMRECT, variant == 8, (LPARAM)&row) != LB_ERR);
                            MapWindowPoints(list, nullptr, (POINT *)&row, 2);
                            GetWindowRect(list, &bounds);
                            HRGN mask = CreateRectRgn(0, 0, 0, 0);
                            require(mask && GetWindowRgn(list, mask) != ERROR);
                            for (int id : {TD_NAME, TD_CONFIRM_EDIT, TD_CANCEL_EDIT}) {
                                GetWindowRect(GetDlgItem(s.drive, id), &field);
                                require(field.top >= row.top && field.bottom <= row.bottom &&
                                        field.left >= row.left && field.right <= row.right);
                                require(
                                    !PtInRegion(mask, field.left - bounds.left + 2, field.top - bounds.top + 2));
                            }
                            DeleteObject(mask);
                        }
                        SendDlgItemMessageW(s.drive, TD_NAME, EM_SETSEL, 0, 0);
                    }
                    wstring file = wstring(previewDir) + L"\\Windows-shares-" +
                                   (variant == 0   ? L"rows"
                                    : variant == 1 ? L"empty"
                                    : variant == 2 ? L"access"
                                    : variant == 3 ? L"dark"
                                    : variant == 4 ? L"add-inline"
                                    : variant == 5 ? L"rename-inline"
                                    : variant == 7 ? L"stop"
                                    : variant == 8 ? L"rename-inline-dark"
                                                   : L"add-inline-dark") +
                                   (width > 360 ? L"-wide" : L"-compact") + (language ? L"-zh.png" : L"-en.png");
                    captureClient(wnd, file);
                }
            }
            s.dark = false;
            s.c = palette(false);
            s.switchPage(ui::Page::Settings);
        }
        for (bool language : {false, true}) {
            chinese = language;
            for (auto &family : s.fonts)
                for (auto &font : family)
                    font.Reset();
            for (bool dark : {false, true})
                for (int width : {1548, 360}) {
                    s.dark = dark;
                    s.c = palette(dark);
                    auto dim = windowSize(width, 760, s.dpi);
                    SetWindowPos(wnd, nullptr, 0, 0, dim.cx, dim.cy, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
                    for (auto page : {ui::Page::Network, ui::Page::Settings}) {
                        s.switchPage(page);
                        s.scrollTo(0);
                        wstring file = wstring(previewDir) + L"\\Windows-" +
                                       (page == ui::Page::Network ? L"network" : L"settings") +
                                       (width > 360 ? L"-wide" : L"-compact") + (dark ? L"-dark" : L"") +
                                       (language ? L"-zh.png" : L"-en.png");
                        captureClient(wnd, file);
                    }
                }
        }
        s.dark = false;
        s.c = palette(false);
        chinese = originalLanguage;
        for (auto &family : s.fonts)
            for (auto &font : family)
                font.Reset();
        DestroyWindow(s.drive);
        s.drive = nullptr;
        s.driveState.reset();
        s.switchPage(ui::Page::Shares);
        SendMessageW(s.drive, TN_DRIVE_FIXTURE_POLICY, 3, 0);
        s.switchPage(ui::Page::Settings);
    }
}
