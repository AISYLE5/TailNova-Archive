// SPDX-License-Identifier: BSD-3-Clause
// Included inside the native UI translation unit for access to real hit targets.
#define UI_CHECK(expr)                                                                                            \
    do {                                                                                                          \
        if (!(expr)) {                                                                                            \
            std::fprintf(stderr, "%s:%d %s failed: %s\n", __FILE__, __LINE__, __func__, #expr);                   \
            require(false);                                                                                       \
        }                                                                                                         \
    } while (false)
#include "offscreen.inc"
#include "workspace-preview.inc"

void verifyDesktopQuit() {
    if (!GetEnvironmentVariableW(L"TN_TEST_SHELL_PICKER", nullptr, 0))
        return;
    // Run on the isolated test desktop. Exercise the tray's actual shared Quit
    // handler, main WndProc and a nested modal. No receiver or network is opened.
    Window state;
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"TailNova.UI";
    UI_CHECK(RegisterClassW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS);
    HWND owner = CreateWindowW(wc.lpszClassName, L"test", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200, nullptr, nullptr,
                               wc.hInstance, &state);
    UI_CHECK(owner);
    Finally cleanup{[&] {
        if (IsWindow(owner))
            DestroyWindow(owner);
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
    }};
    HWND modal =
        CreateWindowW(L"#32770", L"fixture", WS_POPUP, 0, 0, 100, 100, owner, nullptr, wc.hInstance, nullptr);
    UI_CHECK(modal);
    EnableWindow(owner, FALSE);
    WNDPROC close = [](HWND h, UINT msg, WPARAM w, LPARAM l) -> LRESULT {
        if (msg == WM_CLOSE) {
            EnableWindow(GetWindow(h, GW_OWNER), TRUE);
            DestroyWindow(h);
            return 0;
        }
        return DefWindowProcW(h, msg, w, l);
    };
    SetWindowLongPtrW(modal, GWLP_WNDPROC, (LONG_PTR)close);
    Handle signal(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    UI_CHECK(signal);
    auto previous = stopping;
    stopping = signal;
    Finally reset{[&] { stopping = previous; }};
    ui::activate(ui::Quit, [] {}, [] {}, [] {}, [] {}, [] {}, quitDesktop);
    UI_CHECK(WaitForSingleObject(signal, 0) == WAIT_OBJECT_0);
    auto deadline = GetTickCount64() + 3500;
    while (IsWindow(owner) && GetTickCount64() < deadline) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
    UI_CHECK(!IsWindow(owner) && !IsWindow(modal));
}
static void checkMotion() {
    Motion track;
    track.change(1, true, 0);
    track.change(2, true, 10);
    auto midway = track.sample(1, true, 55);
    track.change(1, false, 55);
    UI_CHECK(midway > 0 && midway < 1 && track.sample(1, false, 55) == midway);
    UI_CHECK(track.sample(1, false, 65) < midway && track.sample(2, true, 65) > 0);
    track.advance(205);
    UI_CHECK(track.empty());
}
static void checkToolbar(Window &s, HWND wnd) {
    UI_CHECK(s.page == ui::Page::Home && !GetDlgItem(wnd, 80 + ui::pageCount));
    SendMessageW(wnd, WM_COMMAND, 80 + ui::pageCount, 0);
    UI_CHECK(s.page == ui::Page::Home);
    UI_CHECK(s.refreshButton && IsWindowVisible(s.refreshButton) && IsWindowEnabled(s.refreshButton));
    for (auto action : {s.progressButton, s.refreshButton}) {
        desktopInputCue(wnd, WM_KEYDOWN);
        UI_CHECK(desktopFocusCue(action, ODS_FOCUS | ODS_NOFOCUSRECT));
        SendMessageW(action, WM_MOUSEMOVE, 0, MAKELPARAM(8, 8));
        UI_CHECK(s.hotAction == action);
        SendMessageW(action, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(8, 8));
        UI_CHECK(!desktopFocusCue(action, ODS_FOCUS));
        SendMessageW(action, WM_LBUTTONUP, 0, MAKELPARAM(8, 8));
        SendMessageW(action, WM_MOUSELEAVE, 0, 0);
        UI_CHECK(!s.hotAction);
    }
    auto refresh = [&] {
        int before = s.fixtureRefreshes;
        SendMessageW(s.refreshButton, BM_CLICK, 0, 0);
        UI_CHECK(s.fixtureRefreshes == before + 1);
        SendMessageW(wnd, WM_KEYDOWN, VK_F5, 0);
        UI_CHECK(s.fixtureRefreshes == before + 1);
    };
    refresh();
    auto visit = [&](ui::Page page) {
        SendMessageW(s.tabs[int(page)], BM_CLICK, 0, 0);
        UI_CHECK(s.page == page);
    };
    visit(ui::Page::Network);
    refresh();
    visit(ui::Page::Shares);
    refresh();
    auto embedded = s.drive;
    UI_CHECK(embedded && GetAncestor(embedded, GA_ROOT) == wnd && IsWindowVisible(embedded));
    visit(ui::Page::Settings);
    UI_CHECK(!IsWindowVisible(embedded));
    visit(ui::Page::Shares);
    UI_CHECK(s.drive == embedded && IsWindowVisible(embedded));
    visit(ui::Page::Settings);
    UI_CHECK(!IsWindowVisible(embedded));
}
static void seedDevices(Window &s) {
    Network net;
    net.online = true;
    net.hasAccount = true;
    net.accountEmail = "demo@example.test";
    net.coreVersion = "1.106.6";
    net.backend = "Running";
    net.peers = {{"42:one", "100.64.0.2", L"Demo"}};
    net.pc = "100.64.0.1";
    net.ipv6 = "fd7a:115c:a1e0::1";
    net.identity = "42:pc";
    net.prefs = NetworkPrefs{};
    net.prefs->bypassRoutes = "192.0.2.1/32";
    for (int i = 3; i <= 4; ++i)
        net.peers.push_back({"42:" + std::to_string(i), "100.64.0." + std::to_string(i), L"Fixture"});
    net.offlinePeers.push_back({"42:offline", "100.64.0.15", L"Offline phone", true});
    net.offlinePeers.push_back({"42:offline2", "100.64.0.16", L"Offline desktop"});
    s.model = ui::Devices::from(std::move(net));
    s.selection = {};
}
static void checkHomeSending(Window &s, HWND wnd) {
    s.switchPage(ui::Page::Home);
    RECT r{};
    GetClientRect(wnd, &r);
    auto dc = GetDC(wnd);
    s.motion.change(80, true, 0);
    s.frameTime = 40;
    s.draw(dc, r);
    UI_CHECK(s.pageOffset > 0 && s.pageOffset < 6);
    auto action = std::find_if(s.hits.begin(), s.hits.end(), [](const Area &a) { return a.id == clipboardId; });
    UI_CHECK(action != s.hits.end());
    int x = int((s.origin + action->r.left + 16) * s.dpi / 96);
    int y = int((s.bar - s.scroll + s.pageOffset + action->r.top + 1) * s.dpi / 96);
    UI_CHECK(s.hit(x, y) == clipboardId && s.hit(x, y - 4) == 0);
    s.finishMotion();
    s.draw(dc, r);
    ReleaseDC(wnd, dc);
    UI_CHECK(s.pageOffset == 0);
    UI_CHECK(IsWindowVisible(s.progressButton) && IsWindowEnabled(s.progressButton));
    UI_CHECK(s.mode == SendMode::ChooseEachTime);
    UI_CHECK(std::none_of(s.hits.begin(), s.hits.end(), [](auto a) { return a.id >= firstId; }));
    s.action(firstId);
    UI_CHECK(s.selection.empty());
    s.focus = modeChooseId;
    UI_CHECK(s.key(VK_RIGHT) && s.mode == SendMode::Checked);
    dc = GetDC(wnd);
    s.draw(dc, r);
    ReleaseDC(wnd, dc);
    UI_CHECK(s.total == ui::homeHeight(s.model.totalCount()));
    auto area = [&](int id) {
        UI_CHECK(std::count_if(s.hits.begin(), s.hits.end(), [&](const Area &a) { return a.id == id; }) == 1);
        return std::find_if(s.hits.begin(), s.hits.end(), [&](const Area &a) { return a.id == id; });
    };
    area(firstId + 1);
    auto choose = area(modeChooseId), checked = area(modeCheckedId), first = area(firstId);
    {
        ComPtr<IAccessible> client;
        check(AccessibleObjectFromWindow(wnd, OBJID_CLIENT, IID_IAccessible,
                                         reinterpret_cast<void **>(client.GetAddressOf())));
        LONG count = 0;
        check(client->get_accChildCount(&count));
        UI_CHECK(count >= LONG(s.hits.size()));
        auto verify = [&](auto it, LONG role, bool active) {
            VARIANT child{}, value{};
            child.vt = VT_I4;
            child.lVal = count - LONG(s.hits.end() - it) + 1;
            check(client->get_accRole(child, &value));
            UI_CHECK(value.vt == VT_I4 && value.lVal == role);
            check(client->get_accState(child, &value));
            UI_CHECK(bool(value.lVal & STATE_SYSTEM_CHECKED) == active);
            BSTR name = nullptr;
            check(client->get_accName(child, &name));
            UI_CHECK(name && SysStringLen(name));
            SysFreeString(name);
            LONG x, y, w, h;
            check(client->accLocation(&x, &y, &w, &h, child));
            UI_CHECK(w > 0 && h > 0);
        };
        verify(checked, ROLE_SYSTEM_RADIOBUTTON, true);
        verify(first, ROLE_SYSTEM_CHECKBUTTON, false);
        verify(area(filesId), ROLE_SYSTEM_PUSHBUTTON, false);
    }
    auto send = area(clipboardId), files = area(filesId);
    UI_CHECK(send->r.left == s.pad && send->r.right == s.right && send->r.bottom < files->r.top);
    UI_CHECK(files->r.left == s.pad && files->r.right == s.right && files->r.bottom <= choose->r.top);
    UI_CHECK(area(clipboardId)->r.bottom <= choose->r.top && choose < checked && checked < first);
    UI_CHECK(choose->r.bottom <= first->r.top && checked->r.bottom <= first->r.top &&
             first->r.top - checked->r.bottom <= 45);
    s.action(firstId);
    s.action(firstId + 1);
    s.action(firstId + s.model.count());
    UI_CHECK(s.selection.size() == 3 && containsPeerKey(s.selection, "42:offline"));
    UI_CHECK(s.model.onlineSelection(s.selection).size() == 2);
    s.action(firstId + 1);
    UI_CHECK(s.selection.size() == 2);
    auto rect = area(clipboardId)->r;
    s.ensureVisible(rect.top, rect.bottom);
    s.focus = modeCheckedId;
    UI_CHECK(s.key(VK_LEFT) && s.mode == SendMode::ChooseEachTime);
    auto redraw = GetDC(wnd);
    s.draw(redraw, r);
    ReleaseDC(wnd, redraw);
    int px = MulDiv(int(s.origin + (rect.left + rect.right) / 2), s.dpi, 96);
    int py = MulDiv(int(s.bar - s.scroll + (rect.top + rect.bottom) / 2), s.dpi, 96);
    SendMessageW(wnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(px, py));
    SendMessageW(wnd, WM_LBUTTONUP, 0, MAKELPARAM(px, py));
    UI_CHECK(s.fixtureClipboardVerified == 1);
    auto remembered = s.selection;
    s.focus = modeCheckedId;
    UI_CHECK(s.key(VK_SPACE));
    UI_CHECK(s.mode == SendMode::Checked && s.selection == remembered);
    s.action(clipboardId);
    UI_CHECK(s.fixtureClipboardVerified == 2);
    s.action(firstId);
    s.action(firstId + s.model.count());
    UI_CHECK(s.selection.empty());
    s.action(clipboardId);
    UI_CHECK(s.fixtureClipboardVerified == 3);
    s.action(firstId);
    s.action(firstId + s.model.count());
    UI_CHECK(s.selection == remembered);
    s.focus = modeChooseId;
    UI_CHECK(s.key(VK_RETURN));
    UI_CHECK(s.mode == SendMode::ChooseEachTime && s.selection == remembered);
    s.action(modeCheckedId);
}
static void checkServiceRecovery(Window &s, HWND wnd) {
    auto saved = s.model;
    const bool language = chinese;
    for (bool zh : {false, true}) {
        chinese = zh;
        // Use the actual GUI message and re-measure the real window.
        for (int width : {320, 920}) {
            auto dim = windowSize(width, 620, s.dpi);
            SetWindowPos(wnd, nullptr, 0, 0, dim.cx, dim.cy, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
            s.model = saved;
            SendMessageW(wnd, conflictChangedMessage, TRUE, 0);
            UI_CHECK(!s.conflictAdviceVisible() && s.conflictText().find(L"Stop-Service") == wstring::npos);
            s.model = {};
            s.model.state = ui::State::Failed;
            s.model.subtitle = tr(L"核心不可用", L"Core unavailable");
            SendMessageW(wnd, conflictChangedMessage, TRUE, 0);
            auto recovery = s.conflictText();
            auto stop = recovery.find(L"Stop-Service -Name Tailscale");
            auto start = recovery.find(L"Start-Service -Name TailNovaCore");
            UI_CHECK(s.conflictAdviceVisible() && stop != wstring::npos && start != wstring::npos && stop < start);
            UI_CHECK(s.connectionHeight() > ui::homeConnectionHeight && s.total == s.bodyHeight());
            auto layout = s.conflictLayout(s.conflictAvailableWidth());
            DWRITE_TEXT_METRICS metrics{};
            check(layout->GetMetrics(&metrics));
            UI_CHECK(metrics.height + s.warningTop() <= s.connectionHeight());
            RECT r{};
            GetClientRect(wnd, &r);
            auto dc = GetDC(wnd);
            s.draw(dc, r);
            ReleaseDC(wnd, dc);
            UI_CHECK(
                std::none_of(s.hits.begin(), s.hits.end(), [](const Area &a) { return a.id == clipboardId; }));
            // Optional screenshots of the real isolated Home window, not
            // a mock drawing or any installed service's current state.
            auto snapshotAdvice = [&](const wchar_t *variant) {
                wchar_t preview[32768]{};
                if (!GetEnvironmentVariableW(L"TN_TEST_CONFLICT_PREVIEW", preview, 32768))
                    return;
                s.scrollTo(0);
                auto filename = wstring(preview) + L"\\Windows-" + variant + L"-" +
                                (width == 320 ? L"compact-" : L"wide-") + (zh ? L"zh.png" : L"en.png");
                captureClient(wnd, filename);
            };
            snapshotAdvice(L"conflict");
            UI_CHECK(std::any_of(s.hits.begin(), s.hits.end(), [](const Area &a) { return a.id == copyStopId; }));
            s.action(copyStopId);
            UI_CHECK(s.fixtureCommand == ui::stopOfficialCommand && s.copiedCommand == copyStopId);
            s.action(copyStartId);
            UI_CHECK(s.fixtureCommand == ui::startCoreCommand && s.copiedCommand == copyStartId);
            SendMessageW(wnd, conflictChangedMessage, FALSE, 0);
            UI_CHECK(!s.conflictAdviceVisible() && s.coreStartAdviceVisible());
            UI_CHECK(s.conflictText().find(L"Start-Service -Name TailNovaCore") != wstring::npos &&
                     s.conflictText().find(L"Stop-Service") == wstring::npos);
            UI_CHECK(s.connectionHeight() > ui::homeConnectionHeight && s.total == s.bodyHeight());
            layout = s.conflictLayout(s.conflictAvailableWidth());
            check(layout->GetMetrics(&metrics));
            UI_CHECK(metrics.height + s.warningTop() <= s.connectionHeight());
            snapshotAdvice(L"core-start");
            s.fixtureCommand.clear();
            s.action(copyStopId);
            UI_CHECK(s.fixtureCommand.empty());
            s.action(copyStartId);
            UI_CHECK(s.fixtureCommand == ui::startCoreCommand);
            s.copiedCommand = 0;
            s.model.serviceReady = true;
            s.syncHomeLayout();
            UI_CHECK(!s.coreStartAdviceVisible() && s.conflictText().empty());
            s.model = saved;
            s.syncHomeLayout();
            UI_CHECK(s.conflictText().empty() && s.connectionHeight() == ui::homeConnectionHeight &&
                     s.total == s.bodyHeight());
        }
    }
    chinese = language;
    s.model = std::move(saved);
    s.syncHomeLayout();
}
static void checkNetworkActions(Window &s, HWND wnd) {
    s.switchPage(ui::Page::Network);
    {
        RECT r{};
        GetClientRect(wnd, &r);
        auto dc = GetDC(wnd);
        s.draw(dc, r);
        ReleaseDC(wnd, dc);
        for (int i = 0; i < ui::networkCount; ++i) {
            bool enabled = ui::networkRows[i].control != ui::Control::ExitLAN;
            UI_CHECK(enabled == std::any_of(s.hits.begin(), s.hits.end(),
                                            [&](const Area &a) { return a.id == networkId + i; }));
        }
        s.scrollTo(70);
        int previous = s.scroll;
        s.switchPage(ui::Page::Home);
        s.switchPage(ui::Page::Network);
        UI_CHECK(previous == s.scroll);
    }
    s.switchPage(ui::Page::Settings);
    s.serviceConflict = true;
    UI_CHECK(s.model.bypassEditable());
    s.serviceConflict = false;
}
static void checkBrandIcon(Window &s, HWND wnd) { // Render the real bundled brand icon, not a substitute glyph.
    auto outer = windowSize(840, 630, s.dpi);
    SetWindowPos(wnd, nullptr, 0, 0, outer.cx, outer.cy, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
    RECT r{};
    GetClientRect(wnd, &r);
    Offscreen surface(r.right, r.bottom);
    s.draw(surface.dc, r);
    UI_CHECK(s.brandIcon && s.brandPixels == MulDiv(28, s.dpi, 96));
    const auto *pixels = surface.pixels();
    int x0 = MulDiv(14, s.dpi, 96), y0 = (MulDiv(s.bar, s.dpi, 96) - s.brandPixels) / 2, colors = 0;
    for (int y = y0; y < y0 + s.brandPixels; ++y)
        for (int x = x0; x < x0 + s.brandPixels; ++x) {
            auto p = pixels[y * r.right + x];
            if (GetRValue(p) != GetGValue(p) || GetGValue(p) != GetBValue(p))
                ++colors;
        }
    UI_CHECK(colors > s.brandPixels * s.brandPixels / 4);
}
static void
checkSelectionOnResize(Window &s,
                       HWND wnd) { // Selected online/offline rows remain checked and reachable across resizes.
    s.switchPage(ui::Page::Home);
    RECT bounds{};
    GetClientRect(wnd, &bounds);
    auto dc = GetDC(wnd);
    s.draw(dc, bounds);
    s.action(firstId + 1);
    int picked = s.focus;
    auto selection = s.selection;
    for (SIZE d : {SIZE{320, 260}, SIZE{980, 380}, SIZE{430, 650}, SIZE{560, 360}}) {
        auto sz = windowSize(d.cx, d.cy, s.dpi);
        SetWindowPos(wnd, nullptr, 0, 0, sz.cx, sz.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        GetClientRect(wnd, &bounds);
        s.draw(dc, bounds);
        UI_CHECK(s.selection == selection && s.focus == picked);
        auto it = std::find_if(s.hits.begin(), s.hits.end(), [&](auto &a) { return a.id == picked; });
        UI_CHECK(it != s.hits.end() && it->r.top >= s.scroll && it->r.bottom <= s.scroll + s.viewport + 1);
    }
    ReleaseDC(wnd, dc);
}
static void checkInlineShares(Window &s, HWND wnd) {
    s.switchPage(ui::Page::Shares);
    for (SIZE d : {SIZE{320, 275}, SIZE{320, 620}, SIZE{950, 620}, SIZE{1548, 620}, SIZE{950, 270}}) {
        auto sz = windowSize(d.cx, d.cy, s.dpi);
        SetWindowPos(wnd, nullptr, 0, 0, sz.cx, sz.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        MSG msg{};
        while (PeekMessageW(&msg, wnd, TN_DRIVE_REMEASURE, TN_DRIVE_REMEASURE, PM_REMOVE))
            DispatchMessageW(&msg);
        s.scrollTo(s.total);
        RECT page{}, status{}, host{};
        GetWindowRect(wnd, &host);
        GetWindowRect(s.drive, &page);
        GetWindowRect(GetDlgItem(s.drive, TD_MESSAGE), &status);
        RECT client{};
        GetClientRect(wnd, &client);
        auto frame = s.frameBounds(client.right);
        UI_CHECK(page.right - page.left == frame.usablePx - frame.navPx);
        UI_CHECK(status.left >= page.left && status.right <= page.right && status.bottom <= host.bottom);
    }
    // Add without replacing this page. The native editor participates in
    // the same scroll surface and is reachable even in a short window.
    SendMessageW(s.drive, TN_DRIVE_FIXTURE_ROWS, TRUE, 0);
    SendMessageW(s.drive, TN_DRIVE_FIXTURE_EDIT, 1, 0);
    UI_CHECK(IsWindowVisible(GetDlgItem(s.drive, TD_NAME)) && IsWindowVisible(GetDlgItem(s.drive, TD_LIST)) &&
             !s.guideOnly);
    UI_CHECK(GetParent(GetDlgItem(s.drive, TD_NAME)) == s.drive);
    auto confirm = GetDlgItem(s.drive, TD_CONFIRM_EDIT);
    SetFocus(confirm);
    SendMessageW(wnd, TN_DRIVE_REMEASURE, TD_CONFIRM_EDIT, 0);
    RECT button{}, host{};
    GetWindowRect(confirm, &button);
    GetWindowRect(wnd, &host);
    UI_CHECK(button.bottom <= host.bottom);
    SendMessageW(s.drive, TN_DRIVE_FIXTURE_EDIT, 0, 0);
    UI_CHECK(!IsWindowVisible(GetDlgItem(s.drive, TD_NAME)) && IsWindowVisible(GetDlgItem(s.drive, TD_LIST)));
    s.switchPage(ui::Page::Settings);
}
static void
checkPageBounds(Window &s,
                HWND wnd) { // The OS owns the actual non-client DPI. Offscreen tests cover other scale factors.
    UINT dpi = s.dpi = GetDpiForWindow(wnd);
    for (auto dim :
         {SIZE{320, 180}, SIZE{900, 620}, SIZE{1548, 620}, SIZE{280, 240}, SIZE{560, 640}, SIZE{440, 280}}) {
        auto outer = windowSize(dim.cx, dim.cy, dpi);
        SetWindowPos(wnd, nullptr, 0, 0, outer.cx, outer.cy, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOMOVE);
        RECT r;
        GetClientRect(wnd, &r);
        UI_CHECK(!IsRectEmpty(&r));
        Offscreen surface(r.right, r.bottom);
        auto dc = surface.dc;
        auto check = [&](bool ok, const char *part) {
            if (!ok)
                std::fprintf(stderr,
                             "resize %ldx%ld @ %u failed: %s (view=%d, scroll=%d, compact=%d, client=%ldx%ld)\n",
                             dim.cx, dim.cy, dpi, part, s.viewport, s.scroll, int(s.compact), r.right, r.bottom);
            UI_CHECK(ok);
        };
        if (dim.cx <= 320 || dim.cx >= 560)
            check(s.compact == (dim.cx < ui::compactBelow), "breakpoint");
        RECT global{}, nav{};
        GetWindowRect(s.refreshButton, &global);
        MapWindowPoints(nullptr, wnd, (POINT *)&global, 2);
        GetWindowRect(s.tabs[ui::pageCount - 1], &nav);
        MapWindowPoints(nullptr, wnd, (POINT *)&nav, 2);
        check(IsWindowVisible(s.refreshButton) && global.left >= MulDiv(s.side, s.dpi, 96) &&
                  global.right <= r.right && global.bottom <= MulDiv(s.bar, s.dpi, 96) &&
                  nav.right <= MulDiv(s.side, s.dpi, 96) && nav.bottom <= r.bottom,
              "sidebar and global refresh bounds");
        RECT progress{};
        GetWindowRect(s.progressButton, &progress);
        MapWindowPoints(nullptr, wnd, (POINT *)&progress, 2);
        check(progress.left >= MulDiv(s.side, s.dpi, 96) && progress.right <= global.left,
              "progress and refresh overlap");
        auto checkMargins = [&] {
            auto frame = s.frameBounds(r.right);
            float margin = s.compact ? ui::compactInset : ui::inset;
            check(std::abs(s.origin - frame.navPx * 96.f / dpi) < .1f && s.pad == margin &&
                      std::abs(s.origin + s.right + margin - frame.usablePx * 96.f / dpi) < .1f,
                  "fixed page margins");
        };
        s.scrollTo(0);
        s.draw(dc, r);
        checkMargins();
        for (const auto &a : s.hits)
            check(a.r.left >= s.pad && a.r.right <= s.right && a.r.right > a.r.left, "action width");
        for (int id : {receiveDirId, openFolderId, recordId})
            check(std::any_of(s.hits.begin(), s.hits.end(), [&](auto &a) { return a.id == id; }),
                  "settings transfer controls");
        s.switchPage(ui::Page::Home);
        s.draw(dc, r);
        checkMargins();
        for (const auto &a : s.hits)
            check(a.r.left >= s.pad && a.r.right <= s.right && a.r.right > a.r.left, "home action width");
        auto it = std::find_if(s.hits.begin(), s.hits.end(), [](auto &a) { return a.id == recordId; });
        check(it == s.hits.end() && IsWindowVisible(s.progressButton), "home toolbar");
        auto last = firstId + s.model.totalCount() - 1;
        s.key(VK_END);
        s.draw(dc, r);
        check(s.scroll + s.viewport >= s.total, "last offline row accessible");
        auto mode =
            std::find_if(s.hits.begin(), s.hits.end(), [](const Area &a) { return a.id == modeCheckedId; });
        auto first = std::find_if(s.hits.begin(), s.hits.end(), [](const Area &a) { return a.id == firstId; });
        check(mode != s.hits.end() && first != s.hits.end() && mode->r.bottom <= first->r.top &&
                  first->r.top - mode->r.bottom <= 45,
              "mode adjacent to device switches");
        auto bottom = s.hits.back().r;
        s.ensureVisible(bottom.top, bottom.bottom);
        check(s.hits.back().id == last && bottom.bottom <= s.scroll + s.viewport && bottom.top >= s.scroll,
              "last device switch clipped");
        s.action(last);
        auto selected = s.selection;
        s.draw(dc, r);
        check(containsPeerKey(selected, s.model.device(last - firstId)->key), "offline device checked");
        s.action(last);
        UI_CHECK(!containsPeerKey(s.selection, s.model.device(last - firstId)->key));
        s.key(VK_HOME);
        UI_CHECK(s.scroll == 0);
        if (s.total > s.viewport && !contrastMode()) {
            RECT rail{};
            GetClientRect(s.rail, &rail);
            auto thumb = s.thumb(rail.bottom);
            UI_CHECK(IsWindowVisible(s.rail) && !(GetWindowLongPtrW(wnd, GWL_STYLE) & WS_VSCROLL));
            if (thumb.travel > 1) {
                SendMessageW(s.rail, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, thumb.top + 1));
                SendMessageW(s.rail, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(2, rail.bottom + 4));
                SendMessageW(s.rail, WM_LBUTTONUP, 0, MAKELPARAM(2, rail.bottom));
                UI_CHECK(s.scroll + s.viewport == s.total && !s.railDrag);
                s.scrollTo(0);
            }
        }
        auto before = s.scroll;
        s.switchPage(ui::Page::Network);
        s.draw(dc, r);
        checkMargins();
        check(s.bodyHeight() == ui::sectionHeight(ui::Page::Network, s.compact), "single column height");
        float previousBottom = 0;
        for (const auto &hit : s.hits) {
            check(hit.r.top >= previousBottom, "network actions in vertical order");
            previousBottom = hit.r.bottom;
        }
        s.switchPage(ui::Page::Home);
        for (int cycle = 0; cycle < 8; ++cycle) {
            s.switchPage(ui::Page::Network);
            s.switchPage(ui::Page::Settings);
            s.switchPage(ui::Page::Home);
            check(s.scroll == before && s.focus == last, "restored home focus and scroll");
        }
        s.switchPage(ui::Page::Settings);
    }
}

void verifyWorkspace() {
    checkMotion();
    Window s;
    WNDCLASSW cls{};
    cls.lpfnWndProc = proc;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"TailNova.Test.Resize";
    RegisterClassW(&cls);
    HWND wnd = CreateWindowExW(WS_EX_TOOLWINDOW, cls.lpszClassName, L"", windowStyle, 0, 0, 400, 400, nullptr,
                               nullptr, cls.hInstance, &s);
    UI_CHECK(wnd);
    Finally close{[&] { DestroyWindow(wnd); }};
    wchar_t appPath[32768]{};
    UI_CHECK(GetModuleFileNameW(nullptr, appPath, 32768) > 0);
    wstring gui = appPath;
    gui.resize(gui.find_last_of(wchar_t(92)) + 1);
    gui += L"TailNova.exe";
    auto resource = LoadLibraryExW(gui.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
    UI_CHECK(resource);
    Finally releaseResource{[&] { FreeLibrary(resource); }};
    s.recvPath = L"C:\\Users\\Public\\Downloads\\TailNova";
    s.fixture = true;
    s.fixtureResources = (HINSTANCE)resource;
    s.dpi = GetDpiForWindow(wnd);
    ShowWindow(wnd, SW_SHOWNOACTIVATE);
    checkToolbar(s, wnd);
    seedDevices(s);
    checkHomeSending(s, wnd);
    previewModes(s, wnd);
    checkServiceRecovery(s, wnd);
    checkNetworkActions(s, wnd);
    checkBrandIcon(s, wnd);
    previewPages(s, wnd);
    checkSelectionOnResize(s, wnd);
    checkInlineShares(s, wnd);
    checkPageBounds(s, wnd);
}
#undef UI_CHECK
