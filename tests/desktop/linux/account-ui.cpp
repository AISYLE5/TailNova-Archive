// Run under a disposable GTK display; never exercise a real account action.
#include "../../../desktop/linux/core.hpp"
#include "../../../desktop/common/workspace.hpp"
#include "../../../desktop/common/theme.hpp"
#include "../../../desktop/common/icons.hpp"
#include "../../../desktop/linux/tray.hpp"
#include "gtk-fixture.hpp"
#include <adwaita.h>
#include <cassert>
#include <algorithm>
#include <mutex>
#include <glib/gstdio.h>

template <class Match> static GtkWidget *findWidget(GtkWidget *root, const Match &matches) {
    if (matches(root))
        return root;
    for (auto child = gtk_widget_get_first_child(root); child; child = gtk_widget_get_next_sibling(child))
        if (auto hit = findWidget(child, matches))
            return hit;
    return nullptr;
}
static GtkWidget *labelIn(GtkWidget *root, const char *text) {
    return findWidget(
        root, [&](GtkWidget *w) { return GTK_IS_LABEL(w) && !strcmp(gtk_label_get_text(GTK_LABEL(w)), text); });
}
static GtkWidget *entryIn(GtkWidget *root) {
    return findWidget(root, [](GtkWidget *w) { return GTK_IS_ENTRY(w); });
}
static GtkStack *workspace(tn::Core &core) {
    auto stack = GTK_STACK(g_object_get_data(G_OBJECT(core.window), "tn-workspace-stack"));
    assert(stack);
    return stack;
}

static bool updateButton(GtkWidget *w) {
    return findWidget(w, [](GtkWidget *button) {
        return GTK_IS_BUTTON(button) && !g_strcmp0(gtk_button_get_label(GTK_BUTTON(button)), "Check updates") &&
               gtk_widget_get_sensitive(button) && gtk_widget_get_visible(button);
    });
}
static unsigned switchRows(GtkWidget *w) {
    unsigned count = ADW_IS_SWITCH_ROW(w);
    for (auto child = gtk_widget_get_first_child(w); child; child = gtk_widget_get_next_sibling(child))
        count += switchRows(child);
    return count;
}
// Sample actual rendered pixels, including the sidebar and connection status.
static void checkPalette(tn::Core &c, bool dark) {
    auto *w = GTK_WIDGET(c.window);
    auto *sm = adw_style_manager_get_for_display(gtk_widget_get_display(w));
    adw_style_manager_set_color_scheme(sm, dark ? ADW_COLOR_SCHEME_FORCE_DARK : ADW_COLOR_SCHEME_FORCE_LIGHT);
    // Preview runs may have scrolled to the device list. Sample the status
    // only once the home page has finished its transition and is at the top.
    auto *stack = workspace(c);
    assert(tn::gtkFixture::wait([&] { return !gtk_stack_get_transition_running(stack); }));
    auto *home = GTK_SCROLLED_WINDOW(gtk_stack_get_visible_child(stack));
    gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(home), 0);
    tn::gtkFixture::pump(250);
    auto *paintable = gtk_widget_paintable_new(w);
    int width = gtk_widget_get_width(w), height = gtk_widget_get_height(w);
    assert(width > 0 && height > 0);
    auto *snap = gtk_snapshot_new();
    gdk_paintable_snapshot(paintable, snap, width, height);
    auto *node = gtk_snapshot_free_to_node(snap);
    assert(node);
    auto *renderer = gtk_native_get_renderer(GTK_NATIVE(w));
    graphene_rect_t area = GRAPHENE_RECT_INIT(0, 0, float(width), float(height));
    auto *texture = gsk_renderer_render_texture(renderer, node, &area);
    int tw = gdk_texture_get_width(texture), th = gdk_texture_get_height(texture);
    assert(tw == width && th == height);
    std::vector<guchar> buf(size_t(tw) * th * 4);
    gdk_texture_download(texture, buf.data(), size_t(tw) * 4);
    const auto &theme = dark ? tn::ui::dark : tn::ui::light;
    auto matches = [](const guchar *p, unsigned c) {
        unsigned r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
        return p[1] == g && ((p[0] == r && p[2] == b) || (p[0] == b && p[2] == r));
    };
    unsigned bg = 0, sidebar = 0, panel = 0, selected = 0, success = 0;
    for (int y = 0; y < th; ++y)
        for (int x = 0; x < tw; ++x) {
            const auto *p = &buf[(size_t(y) * tw + x) * 4];
            bg += matches(p, theme.bg);
            sidebar += matches(p, theme.sidebar);
            panel += matches(p, theme.panel);
            selected += matches(p, theme.tint) || matches(p, theme.button);
            success += matches(p, theme.good);
        }
    assert(panel > 10);
    {
        assert(sidebar > 100 && bg > 100 && selected > 100);
        auto brand = GTK_WIDGET(g_object_get_data(G_OBJECT(c.window), "tn-app-logo"));
        assert(GTK_IS_IMAGE(brand) && gtk_widget_get_mapped(brand));
        assert(std::string(gtk_image_get_icon_name(GTK_IMAGE(brand))) == "tailnova");
        if (gtk_widget_get_mapped(c.heroDot))
            assert(success > 0);
    }
    g_object_unref(texture);
    gsk_render_node_unref(node);
    g_object_unref(paintable);
}
static std::string readClipboard(GtkWidget *widget) {
    std::string copied;
    bool done = false;
    std::pair<std::string *, bool *> result{&copied, &done};
    gdk_clipboard_read_text_async(
        gtk_widget_get_clipboard(widget), nullptr,
        +[](GObject *source, GAsyncResult *result, gpointer data) {
            auto *value = static_cast<std::pair<std::string *, bool *> *>(data);
            GError *error = nullptr;
            auto *text = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source), result, &error);
            assert(!error && text);
            *value->first = text;
            *value->second = true;
            g_free(text);
        },
        &result);
    assert(tn::gtkFixture::wait([&] { return done; }));
    return copied;
}

#include "workspace-preview.inc"
#include "sharing-ui.inc"
#include "send-ui.inc"

// Ask the actual StatusNotifierItem just as a desktop tray host would.
static void checkTrayIcon() {
    auto *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    assert(bus);
    tn::Tray tray(g_dbus_connection_get_unique_name(bus));
    tray.start();
    GVariant *reply = nullptr;
    g_dbus_connection_call(
        bus, g_dbus_connection_get_unique_name(bus), "/StatusNotifierItem", "org.freedesktop.DBus.Properties",
        "Get", g_variant_new("(ss)", "org.kde.StatusNotifierItem", "IconName"), G_VARIANT_TYPE("(v)"),
        G_DBUS_CALL_FLAGS_NONE, 3000, nullptr,
        +[](GObject *src, GAsyncResult *r, gpointer data) {
            auto *value = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), r, nullptr);
            assert(value);
            *static_cast<GVariant **>(data) = value;
        },
        &reply);
    assert(tn::gtkFixture::wait([&] { return reply != nullptr; }, 5000));
    GVariant *icon = nullptr;
    g_variant_get(reply, "(v)", &icon);
    assert(std::string(g_variant_get_string(icon, nullptr)) == "tailnova");
    g_variant_unref(icon);
    g_variant_unref(reply);
    reply = nullptr;
    g_dbus_connection_call(
        bus, g_dbus_connection_get_unique_name(bus), "/MenuBar", "com.canonical.dbusmenu", "GetLayout",
        g_variant_new("(ii@as)", 0, -1, g_variant_new_strv(nullptr, 0)), G_VARIANT_TYPE("(u(ia{sv}av))"),
        G_DBUS_CALL_FLAGS_NONE, 3000, nullptr,
        +[](GObject *src, GAsyncResult *r, gpointer data) {
            auto *value = g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), r, nullptr);
            assert(value);
            *static_cast<GVariant **>(data) = value;
        },
        &reply);
    assert(tn::gtkFixture::wait([&] { return reply != nullptr; }, 5000));
    auto *layout = g_variant_get_child_value(reply, 1);
    auto *children = g_variant_get_child_value(layout, 2);
    assert(g_variant_n_children(children) == std::size(tn::ui::tray));
    for (size_t i = 0; i < std::size(tn::ui::tray); ++i) {
        auto *child = g_variant_get_child_value(children, i);
        auto *entry = g_variant_get_variant(child);
        gint id;
        GVariant *attrs, *nested;
        g_variant_get(entry, "(i@a{sv}@av)", &id, &attrs, &nested);
        assert(id == tn::ui::tray[i].action);
        const gchar *label = nullptr;
        assert(g_variant_lookup(attrs, "label", "&s", &label) && !strcmp(label, tn::ui::tray[i].label.get()));
        if (id != tn::ui::Separator) {
            const gchar *iconName = nullptr;
            assert(g_variant_lookup(attrs, "icon-name", "&s", &iconName) && *iconName);
        }
        g_variant_unref(attrs);
        g_variant_unref(nested);
        g_variant_unref(entry);
        g_variant_unref(child);
    }
    g_variant_unref(children);
    g_variant_unref(layout);
    g_variant_unref(reply);
    tray.stop();
    g_object_unref(bus);
}
// The GTK launcher provides a private D-Bus for both system/session
// connections. A fake systemd unit is enabled in every case; only the exact
// actual state may report a conflict and no policy query/mutation is allowed.
static void checkOfficialConflict() {
    struct Fake {
        std::string active;
        int activeReads = 0, policyReads = 0;
    };
    Fake fake;
    auto *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    assert(bus);
    auto nameCall = [&](const char *method, GVariant *args) {
        auto *result = g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                   "org.freedesktop.DBus", method, args, G_VARIANT_TYPE("(u)"),
                                                   G_DBUS_CALL_FLAGS_NONE, 3000, nullptr, nullptr);
        assert(result);
        guint code = 0;
        g_variant_get(result, "(u)", &code);
        g_variant_unref(result);
        assert(code == 1);
    };
    nameCall("RequestName", g_variant_new("(su)", "org.freedesktop.systemd1", 4u));
    auto *unit = g_dbus_node_info_new_for_xml("<node><interface name='org.freedesktop.systemd1.Unit'>"
                                              "<property name='ActiveState' type='s' access='read'/>"
                                              "<property name='UnitFileState' type='s' access='read'/>"
                                              "</interface></node>",
                                              nullptr);
    assert(unit);
    auto *manager = g_dbus_node_info_new_for_xml(
        "<node><interface name='org.freedesktop.systemd1.Manager'>"
        "<method name='GetUnitFileState'><arg type='s' direction='in'/><arg type='s' direction='out'/></method>"
        "</interface></node>",
        nullptr);
    assert(manager);
    static const GDBusInterfaceVTable unitVtable{nullptr,
                                                 +[](GDBusConnection *, const gchar *, const gchar *,
                                                     const gchar *, const gchar *property, GError **,
                                                     gpointer data) -> GVariant * {
                                                     auto &f = *static_cast<Fake *>(data);
                                                     if (!strcmp(property, "ActiveState")) {
                                                         ++f.activeReads;
                                                         return g_variant_new_string(f.active.c_str());
                                                     }
                                                     if (!strcmp(property, "UnitFileState")) {
                                                         ++f.policyReads;
                                                         return g_variant_new_string("enabled");
                                                     }
                                                     assert(false);
                                                     return nullptr;
                                                 },
                                                 nullptr,
                                                 {}};
    static const GDBusInterfaceVTable managerVtable{
        +[](GDBusConnection *, const gchar *, const gchar *, const gchar *, const gchar *method, GVariant *,
            GDBusMethodInvocation *invocation, gpointer data) {
            auto &f = *static_cast<Fake *>(data);
            assert(!strcmp(method, "GetUnitFileState"));
            ++f.policyReads;
            g_dbus_method_invocation_return_value(invocation, g_variant_new("(s)", "enabled"));
        },
        nullptr,
        nullptr,
        {}};
    auto unitId = g_dbus_connection_register_object(bus, tn::officialUnitPath, unit->interfaces[0], &unitVtable,
                                                    &fake, nullptr, nullptr);
    auto managerId = g_dbus_connection_register_object(bus, "/org/freedesktop/systemd1", manager->interfaces[0],
                                                       &managerVtable, &fake, nullptr, nullptr);
    assert(unitId && managerId);
    auto lookup = [&](bool expected) {
        auto result = std::async(std::launch::async, [] { return tn::officialServiceConflict(); });
        assert(tn::gtkFixture::wait(
            [&] { return result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready; }));
        assert(result.get() == expected);
    };
    for (auto state : {"inactive", "failed", "", "active-extra", "ActiveState=active"}) {
        fake.active = state;
        lookup(false);
    }
    for (auto state : {"active", "activating", "deactivating", "reloading", "refreshing", "maintenance"}) {
        fake.active = state;
        lookup(true);
    }
    assert(fake.activeReads == 11 && fake.policyReads == 0);
    assert(g_dbus_connection_unregister_object(bus, unitId));
    lookup(false); // missing unit
    assert(fake.policyReads == 0);
    assert(g_dbus_connection_unregister_object(bus, managerId));
    nameCall("ReleaseName", g_variant_new("(s)", "org.freedesktop.systemd1"));
    g_dbus_node_info_unref(unit);
    g_dbus_node_info_unref(manager);
    g_object_unref(bus);
}
// Exercise the live GTK allocation, not just the declared minimum size.
static void resizeWindow(tn::Core &c) {
    auto *win = GTK_WIDGET(c.window);
    auto *scroll = gtk_widget_get_ancestor(c.accountRow, GTK_TYPE_SCROLLED_WINDOW);
    assert(scroll);
    for (auto size : {std::pair{320, 245}, std::pair{900, 600}, std::pair{480, 450}, std::pair{300, 450},
                      std::pair{560, 620}}) {
        gtk_window_set_default_size(c.window, size.first, size.second);
        bool small = size.first < tn::ui::compactBelow;
        bool allocated = tn::gtkFixture::wait([&] {
            return (gtk_widget_get_width(win) < tn::ui::compactBelow) == small && c.compactLayout == small &&
                   abs(gtk_widget_get_width(win) - size.first) < 26 &&
                   abs(gtk_widget_get_height(win) - size.second) < 26 &&
                   gtk_widget_get_width(c.toastOverlay) <= gtk_widget_get_width(win) + 2;
        });
        if (!allocated)
            fprintf(stderr, "GTK resize %dx%d: window=%dx%d overlay=%d compact=%d\n", size.first, size.second,
                    gtk_widget_get_width(win), gtk_widget_get_height(win), gtk_widget_get_width(c.toastOverlay),
                    int(c.compactLayout));
        assert(allocated);
        bool narrowNav = gtk_widget_get_width(win) < tn::ui::navCompactBelow;
        for (int i = 0; i < tn::ui::pageCount; ++i) {
            assert(gtk_widget_get_visible(c.navButtons[i]));
            assert(gtk_widget_get_visible(c.navLabels[i]) == !narrowNav);
        }
        assert(gtk_widget_get_width(c.sidebarScroll) <= tn::ui::navWide + 8);
        graphene_rect_t refresh{};
        const bool refreshReady = tn::gtkFixture::wait(
            [&] {
                return gtk_widget_get_mapped(c.refreshButton) &&
                       gtk_widget_compute_bounds(c.refreshButton, win, &refresh);
            },
            1500);
        if (!refreshReady)
            fprintf(stderr,
                    "refresh not mapped at %dx%d: window visible=%d mapped=%d refresh visible=%d mapped=%d "
                    "actual=%dx%d\n",
                    size.first, size.second, int(gtk_widget_get_visible(win)), int(gtk_widget_get_mapped(win)),
                    int(gtk_widget_get_visible(c.refreshButton)), int(gtk_widget_get_mapped(c.refreshButton)),
                    gtk_widget_get_width(win), gtk_widget_get_height(win));
        assert(refreshReady);
        assert(refresh.origin.x >= 0 && refresh.origin.x + refresh.size.width <= gtk_widget_get_width(win) + 1);
        auto *pages = workspace(c);
        const bool labels = !narrowNav && g_strcmp0(gtk_stack_get_visible_child_name(pages), "home") != 0;
        assert(gtk_widget_get_visible(c.refreshLabel) == labels &&
               gtk_widget_get_visible(c.progressLabel) == labels);
        assert((gtk_button_get_icon_name(GTK_BUTTON(c.accountButton)) != nullptr) == small);
        for (auto icon : c.rowIcons)
            assert(gtk_widget_get_visible(icon) == (gtk_widget_get_width(win) >= tn::ui::rowIconMinWidth));
        for (auto *action : {c.accountButton, c.coreUpdateButton}) {
            graphene_rect_t r{};
            assert(gtk_widget_compute_bounds(action, scroll, &r));
            assert(r.size.width > 12 && r.origin.x >= 0 &&
                   r.origin.x + r.size.width <= gtk_widget_get_width(scroll) + 1);
        }
        auto *adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll));
        if (size.second == 245) {
            double bottom = gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj);
            assert(bottom > 0);
            gtk_adjustment_set_value(adj, bottom);
            assert(gtk_adjustment_get_value(adj) >= bottom - 1);
            gtk_adjustment_set_value(adj, 0);
        }
    }
}

static void checkSettingsDefaults()
// The fixture's private config verifies the current schema only. Existing
// multi-device switches are retained while missing/invalid mode defaults.
{
    auto *dir = g_build_filename(g_get_user_config_dir(), "tailnova", nullptr);
    assert(g_mkdir_with_parents(dir, 0700) == 0);
    auto *path = g_build_filename(dir, "config.ini", nullptr);
    GKeyFile *file = g_key_file_new();
    g_key_file_set_string(file, "general", "selected_peers", "42:one\n42:two");
    assert(g_key_file_save_to_file(file, path, nullptr));
    auto loaded = tn::loadSettings();
    assert((loaded.selectedPeers == tn::PeerKeys{"42:one", "42:two"}) &&
           loaded.sendMode == tn::SendMode::ChooseEachTime);
    g_key_file_set_string(file, "general", "send_mode", "checked");
    assert(g_key_file_save_to_file(file, path, nullptr));
    loaded = tn::loadSettings();
    assert((loaded.selectedPeers == tn::PeerKeys{"42:one", "42:two"}) && loaded.sendMode == tn::SendMode::Checked);
    g_key_file_set_string(file, "general", "selected_peers", "");
    g_key_file_set_string(file, "general", "send_mode", "checked-other");
    assert(g_key_file_save_to_file(file, path, nullptr));
    loaded = tn::loadSettings();
    assert(loaded.selectedPeers.empty() && loaded.sendMode == tn::SendMode::ChooseEachTime);
    g_key_file_free(file);
    g_free(path);
    g_free(dir);
}

static void checkPageStructure(tn::Core &core) {
    assert(gtk_stack_get_transition_type(workspace(core)) == GTK_STACK_TRANSITION_TYPE_NONE);
    assert(!strcmp(gtk_stack_get_visible_child_name(workspace(core)), "home"));
    assert(core.homeSend && core.homeFiles && core.homeProgress && core.receiveDirRow && core.homeDevices);
    assert(core.homeMode && core.chooseMode && core.checkedMode &&
           gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(core.chooseMode)));
    auto *modeHeader = gtk_widget_get_ancestor(core.homeMode, GTK_TYPE_LIST_BOX_ROW);
    assert(modeHeader == gtk_widget_get_first_child(core.homeDevices));
    assert(gtk_widget_get_ancestor(core.chooseMode, GTK_TYPE_LIST_BOX) == core.homeDevices);
    assert(gtk_widget_get_ancestor(core.checkedMode, GTK_TYPE_LIST_BOX) == core.homeDevices);
    assert(gtk_orientable_get_orientation(GTK_ORIENTABLE(core.homeActions)) == GTK_ORIENTATION_VERTICAL);
    assert(gtk_orientable_get_orientation(GTK_ORIENTABLE(core.homeMode)) == GTK_ORIENTATION_VERTICAL);
    assert(!gtk_widget_is_ancestor(core.homeMode, core.homeActions));
    assert(gtk_widget_is_ancestor(core.homeSend, core.homeActions));
    assert(gtk_widget_is_ancestor(core.homeFiles, core.homeActions));
    assert(!gtk_widget_get_ancestor(core.homeProgress, GTK_TYPE_SCROLLED_WINDOW));

    assert(core.settings.sendMode == tn::SendMode::ChooseEachTime);
    auto *settings = core.pageBodies[(int)tn::ui::Page::Settings];
    std::vector<std::string> titles, groups;
    for (auto *child = gtk_widget_get_first_child(settings); child; child = gtk_widget_get_next_sibling(child)) {
        if (GTK_IS_LABEL(child) && gtk_widget_has_css_class(child, "tn-group-title"))
            groups.emplace_back(gtk_label_get_text(GTK_LABEL(child)));
        if (!GTK_IS_LIST_BOX(child))
            continue;
        assert(gtk_widget_has_css_class(child, "tn-section-card"));
        for (auto *row = gtk_widget_get_first_child(child); row; row = gtk_widget_get_next_sibling(row)) {
            if (!ADW_IS_PREFERENCES_ROW(row))
                continue;
            titles.emplace_back(adw_preferences_row_get_title(ADW_PREFERENCES_ROW(row)));
            if (titles.back() == "TailNova version") {
                assert(updateButton(row));
                assert(std::string(adw_action_row_get_subtitle(ADW_ACTION_ROW(row))) == tn::ui::appVersion());
            }
            if (titles.back() == "Tailscale core")
                assert(row == core.coreVersionRow && !gtk_widget_get_sensitive(core.coreUpdateButton));
        }
    }
    assert((groups == std::vector<std::string>{"Account & startup", "Files & clipboard", "Versions & updates"}));
    assert((titles == std::vector<std::string>{"Account", "Start at boot", "Receive folder", "Set shortcut",
                                               "TailNova version", "Tailscale core"}));
    assert(core.rowIcons.size() == titles.size() + tn::ui::networkCount);
    for (auto icon : core.rowIcons)
        assert(GTK_IS_DRAWING_AREA(icon) && g_object_get_data(G_OBJECT(icon), "tn-icon"));
    auto *home = core.pageBodies[(int)tn::ui::Page::Home];
    assert(!gtk_widget_is_ancestor(core.receiveDirRow, home) && !gtk_widget_is_ancestor(core.shortcutRow, home));
    assert(gtk_widget_is_ancestor(core.receiveDirRow, settings) &&
           gtk_widget_is_ancestor(core.shortcutRow, settings));
    assert(GTK_IS_LIST_BOX(gtk_widget_get_last_child(settings))); // no bottom send card or button
    assert(core.refreshButton && GTK_IS_BUTTON(core.refreshButton));
    auto net = tn::parseStatus(R"({"BackendState":"NeedsLogin","Version":"1.106.6-test-build"})");
    core.model = tn::ui::Devices::from(net);
    core.applyNetworkUi();
    assert(std::string(adw_action_row_get_subtitle(ADW_ACTION_ROW(core.coreVersionRow))) == "1.106.6");
    assert(gtk_widget_get_sensitive(core.coreUpdateButton));
    assert(core.heroDots.size() == 1 && core.heroSubtitles.size() == 1 && core.pageBodies.size() == 4);
    auto overview = [](GtkWidget *w) {
        if (gtk_widget_has_css_class(w, "tn-page-intro"))
            return true;
        if (GTK_IS_LABEL(w)) {
            const auto *caption = gtk_label_get_text(GTK_LABEL(w));
            for (auto text : {"Exit nodes, routes, DNS and security", "Folders and network access",
                              "Account, application and updates"})
                if (!strcmp(caption, text))
                    return true;
        }
        return false;
    };
    for (auto which : {tn::ui::Page::Network, tn::ui::Page::Shares, tn::ui::Page::Settings})
        assert(!findWidget(core.pageBodies[(int)which], overview));

    assert(ADW_IS_SWITCH_ROW(core.autostartRow) && switchRows(settings) == 1);
    assert(switchRows(GTK_WIDGET(core.window)) == 6);
    assert(core.networkRows[int(tn::ui::Control::ExitNode) - tn::ui::networkFirst] != nullptr);
    for (auto spec : tn::ui::networkRows)
        assert(core.networkRows[int(spec.control) - tn::ui::networkFirst]);
    assert(ADW_IS_ACTION_ROW(core.shortcutRow) && gtk_widget_get_visible(core.shortcutRow));
}
static void checkServiceRecovery(tn::Core &core) {
    core.serviceConflict = true;
    core.applyNetworkUi();
    auto *warning = GTK_LABEL(core.heroWarnings.front());
    assert(gtk_widget_get_visible(GTK_WIDGET(warning)) &&
           std::string(gtk_label_get_text(warning)) == tn::ui::conflictMessage());
    assert(strstr(gtk_label_get_text(warning), "sudo systemctl stop tailscaled.service"));
    assert(strstr(gtk_label_get_text(warning), "sudo systemctl start tailnova-core.service"));
    assert(gtk_label_get_selectable(warning) && gtk_label_get_wrap(warning));
    assert(gtk_widget_get_visible(core.copyStop) && gtk_widget_get_visible(core.copyStart));
    g_signal_emit_by_name(core.copyStop, "clicked");
    assert(readClipboard(core.copyStop) == tn::ui::stopOfficialCommand);
    g_signal_emit_by_name(core.copyStart, "clicked");
    assert(readClipboard(core.copyStart) == tn::ui::startCoreCommand);
    // Healthy TailNova needs only a concise warning; do not encourage stopping
    // the official service when the user can already use TailNova.
    auto state = core.model.state;
    core.model.state = tn::ui::State::Connected;
    core.applyNetworkUi();
    assert(std::string(gtk_label_get_text(warning)) == tn::ui::conflictWarning.get());
    assert(!gtk_widget_get_visible(core.commandActions));
    core.model.state = tn::ui::State::Loading;
    core.applyNetworkUi();
    assert(std::string(gtk_label_get_text(warning)) == tn::ui::conflictWarning.get());
    core.model.state = state;
    core.applyNetworkUi();
    assert(std::string(gtk_label_get_text(warning)) == tn::ui::conflictMessage());
    assert(std::string(gtk_label_get_text(GTK_LABEL(core.heroSubtitle))) == core.model.subtitle);
    assert(gtk_widget_get_sensitive(core.coreUpdateButton));
    core.serviceConflict = false;
    core.applyNetworkUi();
    assert(!gtk_widget_get_visible(GTK_WIDGET(warning)));
    // Once the official service has stopped, a stopped/unavailable bundled
    // core shows the explicit manual recovery without repeating conflict advice.
    {
        auto saved = core.model;
        core.model.state = tn::ui::State::Failed;
        core.model.serviceReady = false;
        core.applyNetworkUi();
        assert(gtk_widget_get_visible(GTK_WIDGET(warning)) &&
               std::string(gtk_label_get_text(warning)) == tn::ui::coreStartAdvice.get());
        assert(strstr(gtk_label_get_text(warning), "sudo systemctl start tailnova-core.service") &&
               !strstr(gtk_label_get_text(warning), "sudo systemctl stop tailscaled.service"));
        assert(!gtk_widget_get_visible(core.copyStop) && gtk_widget_get_visible(core.copyStart));
        g_signal_emit_by_name(core.copyStart, "clicked");
        assert(readClipboard(core.copyStart) == tn::ui::startCoreCommand);
        core.model.state = tn::ui::State::Connected;
        core.applyNetworkUi();
        assert(!gtk_widget_get_visible(GTK_WIDGET(warning)) && !gtk_widget_get_visible(core.commandActions));
        core.model = std::move(saved);
        core.applyNetworkUi();
    }
}
static void checkNetworkPreferences(tn::Core &core) {
    auto saved = core.model;
    tn::Network n;
    n.online = true;
    n.hasAccount = true;
    n.identity = "42:fixture";
    n.backend = "Running";
    n.pc = "100.64.0.1";
    n.ipv6 = "fd7a:115c:a1e0::1";
    n.exitNodes.push_back({"exit", "100.64.0.2", "", "Fixture exit", true});
    n.prefs = tn::NetworkPrefs{};
    n.prefs->acceptDNS = true;
    n.prefs->advertiseExit = true;
    core.model = tn::ui::Devices::from(std::move(n));
    core.applyNetworkUi();
    auto row = [&](tn::ui::Control k) { return core.networkRows[int(k) - tn::ui::networkFirst]; };
    assert(adw_switch_row_get_active(ADW_SWITCH_ROW(row(tn::ui::Control::AcceptDNS))));
    assert(adw_switch_row_get_active(ADW_SWITCH_ROW(row(tn::ui::Control::AdvertiseExit))));
    assert(!adw_switch_row_get_active(ADW_SWITCH_ROW(row(tn::ui::Control::ShieldsUp))));
    assert(g_menu_model_get_n_items(gtk_menu_button_get_menu_model(GTK_MENU_BUTTON(core.exitButton))) == 2);
    for (auto control : {tn::ui::Control::IPv4, tn::ui::Control::IPv6, tn::ui::Control::AdminConsole,
                         tn::ui::Control::DNSConsole})
        assert(gtk_widget_get_sensitive(core.networkActions[int(control) - tn::ui::networkFirst]));
    auto bypass = core.networkActions[int(tn::ui::Control::BypassRoutes) - tn::ui::networkFirst];
    assert(!gtk_widget_get_sensitive(bypass)); // older core: field absent
    core.model.prefs->bypassRoutes = "192.0.2.1/32";
    core.applyNetworkUi();
    assert(gtk_widget_get_sensitive(bypass)); // preconfigure without an exit; no claim of activation
    assert(core.model.bypassLabel().find(tn::ui::noExit.get()) != std::string::npos ||
           core.model.bypassLabel().find("No exit") != std::string::npos ||
           core.model.bypassLabel().find("no exit") != std::string::npos);
    auto lan = row(tn::ui::Control::ExitLAN);
    assert(!gtk_widget_is_sensitive(lan) && !gtk_widget_is_sensitive(core.exitButton));
    core.model.prefs->advertiseExit = false;
    core.model.prefs->exitID = "exit";
    core.applyNetworkUi();
    assert(gtk_widget_is_sensitive(lan) && !gtk_widget_is_sensitive(row(tn::ui::Control::AdvertiseExit)));
    auto dns = row(tn::ui::Control::AcceptDNS);
    core.networkPending = true;
    core.networkFeedback.begin(tn::NetworkSetting::AcceptDNS, core.model.identity);
    core.applyNetworkUi();
    assert(!gtk_widget_is_sensitive(dns) && adw_switch_row_get_active(ADW_SWITCH_ROW(dns)));
    assert(!strcmp(adw_action_row_get_subtitle(ADW_ACTION_ROW(dns)), "Applying…"));
    assert(gtk_widget_has_css_class(dns, "tn-pending"));
    core.networkPending = false;
    core.networkFeedback.complete(false, "Permission denied");
    core.applyNetworkUi();
    assert(!gtk_widget_has_css_class(dns, "tn-pending"));
    assert(!strcmp(adw_action_row_get_subtitle(ADW_ACTION_ROW(dns)), "Permission denied"));
    assert(gtk_widget_is_sensitive(dns) && adw_switch_row_get_active(ADW_SWITCH_ROW(dns)));
    assert(gtk_widget_has_css_class(dns, "tn-failed") && !gtk_widget_has_css_class(lan, "tn-failed"));
    core.networkFeedback = {};
    assert(gtk_widget_get_sensitive(bypass));
    assert(std::string(adw_action_row_get_subtitle(ADW_ACTION_ROW(row(tn::ui::Control::BypassRoutes)))) ==
           core.model.bypassLabel());
    core.serviceConflict = true;
    core.applyNetworkUi();
    assert(gtk_widget_get_sensitive(bypass));
    core.serviceConflict = false;
    core.model.prefs->bypassRoutes = "";
    core.applyNetworkUi();
    assert(gtk_widget_get_sensitive(bypass)); // empty list is supported and clearable
    core.model = std::move(saved);
    core.applyNetworkUi();
}

static void checkRouteEditor(tn::Core &core, GtkStack *stack) {
    g_signal_emit_by_name(core.navButtons[(int)tn::ui::Page::Settings], "clicked");
    assert(!strcmp(gtk_stack_get_visible_child_name(stack), "settings"));
    // Exercise the actual editor without dispatching any privileged network set.
    {
        auto saved = core.model;
        tn::Network fixture;
        fixture.online = true;
        fixture.hasAccount = true;
        fixture.identity = "42:fixture";
        fixture.backend = "Running";
        fixture.prefs = tn::NetworkPrefs{};
        fixture.prefs->bypassRoutes = "192.0.2.1/32";
        core.model = tn::ui::Devices::from(std::move(fixture));
        core.applyNetworkUi();
        auto edit = core.networkActions[int(tn::ui::Control::BypassRoutes) - tn::ui::networkFirst];
        assert(gtk_widget_get_sensitive(edit));
        g_signal_emit_by_name(edit, "clicked");
        assert(core.networkDialog);
        auto windows = gtk_window_get_toplevels();
        AdwMessageDialog *dialog = nullptr;
        for (guint i = 0; i < g_list_model_get_n_items(windows); ++i) {
            auto *w = GTK_WINDOW(g_list_model_get_item(windows, i));
            if (ADW_IS_MESSAGE_DIALOG(w) && gtk_window_get_transient_for(w) == core.window)
                dialog = ADW_MESSAGE_DIALOG(w);
            else
                g_object_unref(w);
            if (dialog)
                break;
        }
        assert(dialog);
        auto form = adw_message_dialog_get_extra_child(dialog);
        auto error = gtk_widget_get_last_child(form);
        auto entry = gtk_widget_get_prev_sibling(error);
        assert(GTK_IS_ENTRY(entry) && !gtk_widget_get_visible(error));
        assert(!strcmp(gtk_editable_get_text(GTK_EDITABLE(entry)), "192.0.2.1/32"));
        gtk_editable_set_text(GTK_EDITABLE(entry), "192.0.2.1:443");
        assert(!adw_message_dialog_get_response_enabled(dialog, "save") && gtk_widget_get_visible(error));
        savePage(GTK_WINDOW(dialog), "route-dialog-invalid");
        gtk_editable_set_text(GTK_EDITABLE(entry), "198.51.100.0/24");
        assert(adw_message_dialog_get_response_enabled(dialog, "save") && !gtk_widget_get_visible(error));
        adw_message_dialog_response(dialog, "cancel");
        assert(!core.networkDialog && !core.networkPending && *core.model.prefs->bypassRoutes == "192.0.2.1/32");
        g_object_unref(dialog);
        tn::gtkFixture::drain();
        core.model = std::move(saved);
        core.applyNetworkUi();
    }

    auto visibleTab = gtk_widget_get_ancestor(gtk_stack_get_visible_child(stack), GTK_TYPE_WINDOW);
    assert(visibleTab == GTK_WIDGET(core.window));
    assert(core.sidebar && gtk_widget_get_mapped(core.sidebar));
    for (auto *nav : core.navButtons)
        assert(nav && gtk_widget_get_mapped(nav));
    assert(!gtk_stack_get_child_by_name(stack, "transfer") &&
           !strcmp(gtk_stack_get_visible_child_name(stack), "settings"));
    assert(gtk_widget_is_ancestor(core.receiveDirRow, gtk_stack_get_visible_child(stack)) &&
           gtk_widget_is_ancestor(core.shortcutRow, gtk_stack_get_visible_child(stack)));
}
static void checkPickerAndAccount(tn::Core &core, GtkStack *stack) {
    auto windowCount = g_list_model_get_n_items(gtk_window_get_toplevels());
    gtk_stack_set_visible_child_name(stack, "settings");
    for (bool dark : {false, true}) {
        core.updatingUi = true;
        adw_switch_row_set_active(ADW_SWITCH_ROW(core.autostartRow), dark);
        core.updatingUi = false;
        gtk_stack_set_visible_child_name(stack, "home");
        checkPalette(core, dark);
        gtk_stack_set_visible_child_name(stack, "settings");
    }
    assert(core.picker.open({}, {}));
    core.picker.devicesUpdated(core.model);
    savePage(core.window, "device-picker");
    assert(core.picker.window() == core.window && !strcmp(gtk_stack_get_visible_child_name(stack), "send-target"));
    auto oldPane = GTK_WIDGET(g_object_ref(gtk_stack_get_visible_child(stack)));
    auto oldCancel = labelIn(oldPane, "Cancel send");
    assert(oldCancel);
    auto oldCancelButton = gtk_widget_get_ancestor(oldCancel, GTK_TYPE_BUTTON);
    assert(oldCancelButton);
    gtk_stack_set_visible_child_name(stack, "settings");
    assert(!core.picker.window() && g_list_model_get_n_items(gtk_window_get_toplevels()) == windowCount);
    // Closing the picker from notify::visible-child retires the session now,
    // but must not remove the page until GTK completes its selection update.
    assert(gtk_widget_get_parent(oldPane) == GTK_WIDGET(stack));
    assert(core.picker.open({}, {})); // immediate reopen before the idle runs
    assert(core.picker.window() == core.window && gtk_widget_get_parent(oldPane) == nullptr);
    assert(gtk_stack_get_child_by_name(stack, "send-target") != oldPane);
    g_signal_emit_by_name(oldCancelButton, "clicked"); // stale control is inert
    assert(core.picker.window() == core.window);
    g_object_unref(oldPane);
    gtk_stack_set_visible_child_name(stack, "settings");
    assert(!core.picker.window());
    assert(tn::gtkFixture::wait([&] { return !gtk_stack_get_child_by_name(stack, "send-target"); }));
    // Asking for a recipient must not map Settings, create duplicate windows,
    // or change the default. Cancelling cannot send the clipboard or files.
    gtk_widget_set_visible(GTK_WIDGET(core.window), FALSE);
    assert(core.picker.open({}, {}));
    core.picker.devicesUpdated(core.model);
    auto *chooser = core.picker.window();
    assert(chooser && chooser != core.window && gtk_widget_get_visible(GTK_WIDGET(chooser)));
    assert(gtk_window_get_resizable(chooser));
    assert(!gtk_widget_get_visible(GTK_WIDGET(core.window)));
    assert(!gtk_window_get_transient_for(chooser));
    assert(!core.picker.open({}, {}) && core.picker.window() == chooser);
    gtk_window_close(chooser);
    assert(!core.picker.window() && !gtk_widget_get_visible(GTK_WIDGET(core.window)));
    assert(core.settings.selectedPeers.empty());
    gtk_window_present(core.window);
    gtk_stack_set_visible_child_name(stack, "settings");
    core.model.serviceReady = true;
    core.serviceConflict = true;
    core.applyNetworkUi();
    assert(gtk_widget_get_sensitive(core.accountButton) && gtk_widget_get_sensitive(core.coreUpdateButton));
    core.serviceConflict = false;
    core.model.state = tn::ui::State::Offline;
    core.model.signedIn = false;
    core.applyNetworkUi();
    assert(gtk_widget_get_sensitive(core.accountButton));
    assert(std::string(gtk_button_get_label(GTK_BUTTON(core.accountButton))) == "Sign in");
    core.model.signedIn = true;
    core.model.accountEmail = "me@example.test";
    core.applyNetworkUi();
    assert(std::string(adw_action_row_get_subtitle(ADW_ACTION_ROW(core.accountRow))) == "me@example.test");
    assert(std::string(gtk_button_get_label(GTK_BUTTON(core.accountButton))) == "Sign out");
    g_signal_emit_by_name(core.accountButton, "clicked");
    assert(!strcmp(gtk_stack_get_visible_child_name(stack), "signout"));
    assert(g_list_model_get_n_items(gtk_window_get_toplevels()) == windowCount);
    auto cancel = labelIn(gtk_stack_get_visible_child(stack), "Cancel");
    assert(cancel);
    g_signal_emit_by_name(gtk_widget_get_ancestor(cancel, GTK_TYPE_BUTTON), "clicked");
    assert(!core.accountPending && !strcmp(gtk_stack_get_visible_child_name(stack), "settings"));
    // Closing settings really releases the workspace. The next recipient
    // picker must work without a settings window, and reopening must not use
    // stale widget pointers or duplicate menus/CSS providers.
    assert(core.picker.open({}, {}));
    gtk_stack_set_visible_child_name(stack, "settings");
    assert(!core.picker.window() && gtk_stack_get_child_by_name(stack, "send-target"));
    GWeakRef vanished;
    g_weak_ref_init(&vanished, G_OBJECT(core.window));
    gtk_window_close(core.window); // destroy while retired-pane idle is pending
    assert(!core.window && !core.toastOverlay && !core.homeDevices && core.pageBodies.empty());
    assert(tn::gtkFixture::wait([&] {
        auto old = g_weak_ref_get(&vanished);
        if (!old)
            return true;
        g_object_unref(old);
        return false;
    }));
    g_weak_ref_clear(&vanished);
    assert(core.picker.open({}, {}));
    core.picker.devicesUpdated(core.model);
    assert(core.picker.window() && !core.window && !gtk_window_get_transient_for(core.picker.window()));
    core.picker.close();
    tn::buildWindow(core, g_getenv("TN_TEST_DRIVE_HELPER"));
    assert(core.window && core.homeDevices && core.pageBodies.size() == 4);
    core.applySettingsUi();
    core.applyNetworkUi();
    gtk_window_present(core.window);
    auto lastStack = workspace(core);
    assert(core.picker.open({}, {}));
    gtk_stack_set_visible_child_name(lastStack, "settings");
    assert(!core.picker.window() && gtk_stack_get_child_by_name(lastStack, "send-target"));
}
static void checkWorkspace(GtkApplication *app) {
    checkSettingsDefaults();
    DeliveryLog log;
    tn::Core core(app, [&](const tn::Job &job) { log.record(job); });
    tn::buildWindow(core, g_getenv("TN_TEST_DRIVE_HELPER"));
    assert(updateButton(GTK_WIDGET(core.window)));
    auto stack = workspace(core);
    checkProgress(app);
    checkPageStructure(core);
    checkServiceRecovery(core);
    checkNetworkPreferences(core);
    checkSending(core, app, log);
    checkRouteEditor(core, stack);
    checkSharing(core, stack);
    previewWorkspace(core, stack);
    resizeWindow(core);
    checkPickerAndAccount(core, stack);
    core.shutdown();
    assert(!core.window);
    tn::gtkFixture::drain();
}

int main(int argc, char **argv) {
    if (!tn::gtkFixture::isolated() || !g_getenv("TN_TEST_DRIVE_HELPER"))
        return 2;
    // This fixture registers the application without g_application_run; name it before GTK initializes its recent
    // manager.
    g_set_prgname("tailnova-account-fixture");
    g_set_application_name("TailNova GTK Fixture");
    adw_init();
    checkTrayIcon();
    checkOfficialConflict();
    auto *app = gtk_application_new("org.aisyle.TailNova.AccountFixture", G_APPLICATION_NON_UNIQUE);
    assert(g_application_register(G_APPLICATION(app), nullptr, nullptr));

    const char *mode = argc == 1 ? "" : argv[1];
    struct Scenario {
        const char *name;
        void (*run)(GtkApplication *);
    };
    const Scenario scenarios[] = {{"", checkWorkspace},
                                  {"--resize-only", checkWorkspace},
                                  {"--sharing-native-picker", checkNativePicker},
                                  {"--sharing-permissions", checkPermissions},
                                  {"--layout-preview", previewLayout},
                                  {"--sharing-preview", previewSharing},
                                  {"--conflict-preview", previewConflict},
                                  {"--preview-zh", previewChinese}};
    for (auto scenario : scenarios) {
        if (argc > 2 || strcmp(mode, scenario.name))
            continue;
        scenario.run(app);
        g_object_unref(app);
        printf("PASS GTK %s\n", *mode ? mode : "workspace");
        return 0;
    }
    fprintf(stderr, "Unknown GTK scenario: %s\n", mode);
    g_object_unref(app);
    return 2;
}
