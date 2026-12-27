// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <algorithm>
#include <iterator>
#include "fixture.hpp"
#include "../../../desktop/common/workspace.hpp"
#include "../../../desktop/common/clipboard.hpp"
#include "../../../desktop/common/network.hpp"

namespace tn::test {
inline void testNetworkControls() {
    using C = ui::Control;
    ui::Devices state;
    require(!state.canChange(C::AcceptDNS));
    state.signedIn = true;
    state.identity = "42:pc";
    state.prefs = NetworkPrefs{};
    require(!state.canChange(C::ExitLAN) && state.canChange(C::ExitNode) && state.canChange(C::AdvertiseExit));
    require(!state.canChange(C::BypassRoutes));
    state.prefs->bypassRoutes = "";
    require(state.canChange(C::BypassRoutes));
    state.prefs->exitID = "peer";
    require(state.canChange(C::ExitLAN) && !state.canChange(C::AdvertiseExit));
    state.prefs->exitID.clear();
    state.prefs->advertiseExit = true;
    require(!state.canChange(C::ExitNode) && state.canChange(C::AdvertiseExit));
    ui::NetworkFeedback edit;
    edit.begin(NetworkSetting::AcceptDNS, state.identity);
    auto pending = edit.detail(state, C::AcceptDNS);
    require(edit.matches(state, C::AcceptDNS) && !edit.matches(state, C::ShieldsUp));
    edit.complete(false);
    require(edit.failed && edit.detail(state, C::AcceptDNS) != pending && !state.prefs->acceptDNS);
    state.identity = "43:other";
    require(!edit.matches(state, C::AcceptDNS) &&
            edit.detail(state, C::AcceptDNS) == state.networkHint(C::AcceptDNS));
    edit.complete(true);
    require(!edit.target && !edit.failed);
    edit.begin(NetworkSetting::AcceptDNS, state.identity);
    edit.complete(false, TN_TEXT("fixture failure"));
    require(edit.detail(state, C::AcceptDNS) == TN_TEXT("fixture failure"));
    edit.begin(NetworkSetting::ShieldsUp, state.identity);
    require(!edit.failed && edit.reason.empty() && !edit.matches(state, C::AcceptDNS));
}

// Assert the visible order independently of the row metadata table.
inline void testPageLayout() {
    using C = ui::Control;
    constexpr C settings[] = {C::Account, C::Autostart, C::Folder, C::Shortcut, C::AppUpdate, C::CoreUpdate};
    constexpr C network[] = {C::ExitNode,        C::ExitLAN,   C::BypassRoutes, C::AdvertiseExit, C::AcceptRoutes,
                             C::AdvertiseRoutes, C::AcceptDNS, C::ShieldsUp,    C::IPv4,          C::IPv6,
                             C::AdminConsole,    C::DNSConsole};
    static_assert(std::size(settings) == std::size(ui::settings));
    static_assert(std::size(network) == ui::networkCount);
    auto checkPage = [](ui::Page page, std::span<const C> expected) {
        for (bool compact : {false, true}) {
            size_t index = 0;
            int bottom = ui::sectionTop;
            for (auto group : ui::groups(page)) {
                require(!group.controls.empty() && *group.title.zh && *group.title.en);
                int first = bottom + ui::groupTitleHeight;
                for (auto id : group.controls) {
                    require(index < expected.size() && id == expected[index]);
                    ++index;
                    auto row = ui::rowFor(id);
                    int y = ui::rowTop(page, id, compact), height = ui::rowHeight(row, compact);
                    require(row.control == id && height > 0 && y >= bottom);
                    if (id == group.controls.front())
                        require(y == first);
                    bottom = y + height;
                }
                bottom += ui::groupGap;
            }
            require(index == expected.size() && bottom == ui::sectionHeight(page, compact));
        }
    };
    checkPage(ui::Page::Settings, settings);
    checkPage(ui::Page::Network, network);
    for (int count : {0, 1, 2, 100}) {
        auto normal = ui::homeLayout(count, ui::homeConnectionHeight);
        auto warning = ui::homeLayout(count, ui::homeConnectionHeight + 80);
        require(normal.clipboard + ui::homeQuickHeight <= normal.files);
        require(normal.files + ui::homeQuickHeight <= normal.mode);
        require(normal.mode + ui::homeModeHeight <= normal.devices);
        require(normal.bottom - normal.devices >= std::max(1, count) * ui::homeDeviceHeight);
        require(warning.clipboard == normal.clipboard + 80 && warning.bottom == normal.bottom + 80);
    }
}
inline void testRecoveryAdvice() {
#ifdef _WIN32
    constexpr NativeView stop = TN_TEXT("Stop-Service -Name Tailscale"),
                         start = TN_TEXT("Start-Service -Name TailNovaCore");
#else
    constexpr NativeView stop = TN_TEXT("sudo systemctl stop tailscaled.service"),
                         start = TN_TEXT("sudo systemctl start tailnova-core.service");
#endif
    require(stop == ui::stopOfficialCommand && start == ui::startCoreCommand);
    auto conflict = ui::conflictMessage();
    require(conflict.starts_with(ui::conflictWarning.get()) && conflict.find(start) != NativeView::npos &&
            conflict.find(stop) < conflict.find(start));
    for (NativeView advice : {ui::conflictAdvice.zh, ui::conflictAdvice.en})
        require(advice.find(start) != NativeView::npos && advice.find(stop) < advice.find(start));
    for (NativeView advice : {ui::coreStartAdvice.zh, ui::coreStartAdvice.en})
        require(advice.find(start) != NativeView::npos && advice.find(stop) == NativeView::npos);
    require(NativeView(ui::share::webdavAddress) == TN_TEXT("http://100.100.100.100:8080/"));
    for (auto label : {ui::copyStopCommand, ui::copyStartCommand, ui::share::webdavCopied, ui::share::stopHint})
        require(*label.zh && *label.en);
}
inline void testAccountDisplay() {
    auto fresh = ui::Devices::from(parseStatus(R"({"BackendState":"NeedsLogin","Version":"1.106.6-test-build"})"));
    require(fresh.coreVersion == TN_TEXT("1.106.6") && *ui::appVersion());

    // Fixture-only addresses. Self.UserID is the only valid lookup key, even
    // when a different profile appears first or before the Self object.
    string self =
        R"("BackendState":"Running","Self":{"ID":"me","UserID":42,"Online":true,"TailscaleIPs":["100.64.0.10"]})";
    string users = R"("User":{"99":{"LoginName":"someone@example.test"},"42":{"LoginName":"me@example.test"}})";
    for (auto json : {"{" + users + "," + self + "}", "{" + self + "," + users + "}"}) {
        auto d = ui::Devices::from(parseStatus(json));
        require(d.signedIn && d.accountEmail == TN_TEXT("me@example.test") &&
                NativeView(d.accountLabel()) == d.accountEmail);
    }
    require(ui::Devices::from(parseStatus("{" + self + R"(,"User":{"99":{"LoginName":"someone@example.test"}}})"))
                .accountEmail.empty());
    require(ui::Devices::from(parseStatus("{" + self + R"(,"User":{"42":{"LoginName":"non-email"}}})"))
                .accountEmail.empty());
    require(ui::Devices::from(parseStatus("{" + users + R"(,"BackendState":"NeedsLogin"})")).accountEmail.empty());
}
inline void testDesktopActions() {
    require(defaultShortcut.label() == "Ctrl+Shift+Space");
    require(Shortcut{Shortcut::Alt | Shortcut::Shift, "k"}.label() == "Alt+Shift+K");
    require(validPeerKey("123:node-a") && !validPeerKey("0:id") && !validPeerKey("123:bad:key"));
    require(validText("hello 🌐") && !validText(string("a\0b", 3)) && !validText("\xff"));
    require(!validPng(string(50, 'x')));
    NativeString app = title, files = TN_TEXT("--send-files"), path = TN_TEXT("中文.txt");
    NativeChar *args[] = {app.data(), files.data(), path.data()};
    require(command(1, args) == Command::Window && command(2, args) == Command::Unknown &&
            command(3, args) == Command::SendFiles);
    string actions;
    for (auto &item : ui::tray)
        ui::activate(
            item.action, [&] { actions += 'o'; }, [&] { actions += 's'; }, [&] { actions += 'f'; },
            [&] { actions += 'r'; }, [&] { actions += 'p'; }, [&] { actions += 'q'; });
    require(actions == "osfrpq");
}
inline void testRecipientSelection() {
    ui::Devices model;
    require(model.busy() && !model.available() && !model.onlineChoice(0));
    Network net;
    net.pc = "100.64.0.1";
    net.hasAccount = true;
    net.peers.push_back({"123:b", "100.64.0.2", TN_TEXT("Desktop")});
    net.peers.push_back({"123:c", "100.64.0.3", TN_TEXT("Phone"), true});
    net.offlinePeers.push_back({"123:d", "100.64.0.4", TN_TEXT("Offline laptop")});
    model = ui::Devices::from(net);
    require(!model.available() && !model.count() && model.totalCount() == 3);
    net.online = true;
    model = ui::Devices::from(std::move(net));
    require(model.available() && model.count() == 2 && model.totalCount() == 3);
    require(!model.device(-1) && model.device(0)->online && !model.device(2)->online);
    require(!model.onlineChoice(2) && !model.onlineChoice(-1));
    require(*model.onlineChoice(0) == "123:b" &&
            NativeView(model.devices[0].label) == TN_TEXT("Desktop · 100.64.0.2"));
    PeerKeys checked;
    require(togglePeerKey(checked, "123:b", true) && togglePeerKey(checked, "123:c", true) &&
            togglePeerKey(checked, "123:d", true));
    require(!togglePeerKey(checked, "123:b", true) && !togglePeerKey(checked, "0:bad", true));
    require(containsPeerKey(checked, "123:d") && model.onlineSelection(checked) == PeerKeys{"123:b", "123:c"});
    require(parsePeerKeys(serializePeerKeys(checked)) == checked);
    require(parsePeerKeys("123:b\n123:b\ninvalid\r\n123:d\n") == PeerKeys{"123:b", "123:d"});
    require(togglePeerKey(checked, "123:c", false) && !containsPeerKey(checked, "123:c"));
    require(model.onlineSelection(checked) ==
            PeerKeys{"123:b"}); // offline remains selected and is never substituted
    PeerKeys full;
    for (size_t i = 0; i < maxSelectedPeers; ++i)
        require(togglePeerKey(full, "123:" + std::to_string(i), true));
    require(!togglePeerKey(full, "123:overflow", true) && parsePeerKeys(serializePeerKeys(full)) == full);
}
inline void testDesktopUi() {
    testNetworkControls();
    testPageLayout();
    testRecoveryAdvice();
    testAccountDisplay();
    testDesktopActions();
    testRecipientSelection();
}
} // namespace tn::test
