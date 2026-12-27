// Optional captures of the real GTK surfaces. Only synthetic accounts are used.
static void savePage(GtkWindow *window, const char *page) {
    if (!g_getenv("TN_TEST_WORKSPACE_PREVIEW"))
        return;
    tn::gtkFixture::pump(280);
    auto w = GTK_WIDGET(window);
    auto paint = gtk_widget_paintable_new(w);
    auto snap = gtk_snapshot_new();
    // The paintable is in logical units. Rasterize the actual native scale.
    auto scale = gtk_widget_get_scale_factor(w);
    if (auto requested = g_getenv("GDK_SCALE"))
        assert(scale == atoi(requested));
    gtk_snapshot_scale(snap, scale, scale);
    gdk_paintable_snapshot(paint, snap, gtk_widget_get_width(w), gtk_widget_get_height(w));
    auto node = gtk_snapshot_free_to_node(snap);
    assert(node);
    auto tx = gsk_renderer_render_texture(gtk_native_get_renderer(GTK_NATIVE(w)), node, nullptr);
    auto name = std::string(g_getenv("TN_TEST_WORKSPACE_PREVIEW")) + "/Linux-" + page + ".png";
    assert(gdk_texture_save_to_png(tx, name.c_str()));
    g_object_unref(tx);
    gsk_render_node_unref(node);
    g_object_unref(paint);
}
static void previewConflict(GtkApplication *app) {
    assert(g_getenv("TN_TEST_WORKSPACE_PREVIEW"));
    tn::chinese = true;
    tn::Core preview(app);
    preview.serviceConflict = true;
    preview.model.state = tn::ui::State::Failed;
    preview.model.subtitle = tn::tr("核心不可用", "Core unavailable");
    tn::buildWindow(preview, g_getenv("TN_TEST_DRIVE_HELPER"));
    gtk_window_present(preview.window);
    auto *warning = GTK_LABEL(preview.heroWarnings.front());
    assert(std::string(gtk_label_get_text(warning)) == tn::ui::conflictMessage() &&
           gtk_label_get_selectable(warning));
    savePage(preview.window, "conflict-unavailable");
    gtk_window_set_default_size(preview.window, 340, 680);
    assert(tn::gtkFixture::wait(
        [&] { return gtk_widget_get_width(GTK_WIDGET(preview.window)) < 380 && preview.compactLayout; }));
    savePage(preview.window, "conflict-unavailable-compact");
    auto *stack = workspace(preview);
    auto *visible = gtk_stack_get_visible_child(stack);
    graphene_rect_t bounds{};
    assert(gtk_widget_compute_bounds(GTK_WIDGET(warning), visible, &bounds));
    assert(bounds.origin.x >= 0 && bounds.origin.x + bounds.size.width <= gtk_widget_get_width(visible) + 1);
    assert(pango_layout_get_line_count(gtk_label_get_layout(warning)) >= 3);
    preview.shutdown();
}
static void previewLayout(GtkApplication *app) {
    assert(g_getenv("TN_TEST_WORKSPACE_PREVIEW"));
    if (auto value = g_getenv("TN_TEST_FONT_DPI")) {
        int dpi = atoi(value), actual = 0;
        assert(dpi == 96 || dpi == 120 || dpi == 144);
        auto settings = gtk_settings_get_default();
        g_object_set(settings, "gtk-xft-dpi", dpi * 1024, nullptr);
        g_object_get(settings, "gtk-xft-dpi", &actual, nullptr);
        assert(actual == dpi * 1024);
    }
    tn::chinese = bool(g_getenv("TN_TEST_CHINESE"));
    if (tn::chinese)
        g_setenv("LC_ALL", "zh_CN.UTF-8", TRUE);
    tn::Core preview(app);
    tn::buildWindow(preview, g_getenv("TN_TEST_DRIVE_HELPER"));
    gtk_window_present(preview.window);
    auto *stack = workspace(preview);
    tn::Network n;
    n.online = true;
    n.hasAccount = true;
    n.identity = "42:fixture";
    n.backend = "Running";
    n.pc = "100.64.0.1";
    n.ipv6 = "fd7a:115c:a1e0::1";
    n.accountEmail = "demo@example.test";
    n.prefs = tn::NetworkPrefs{};
    n.peers = {{"42:one", "100.64.0.2", "Pixel 9 Pro", true}, {"42:two", "100.64.0.3", "Ubuntu desktop"}};
    n.offlinePeers = {{"42:three", "100.64.0.4", "Windows Studio"}};
    preview.model = tn::ui::Devices::from(std::move(n));
    preview.settings.selectedPeers = {"42:one", "42:three"};
    preview.settings.sendMode = tn::SendMode::Checked;
    preview.applyNetworkUi();
    auto *style = adw_style_manager_get_for_display(gtk_widget_get_display(GTK_WIDGET(preview.window)));
    if (g_getenv("TN_TEST_NO_MOTION"))
        g_object_set(gtk_settings_get_default(), "gtk-enable-animations", FALSE, nullptr);
    if (g_getenv("TN_TEST_HIGH_CONTRAST"))
        assert(adw_style_manager_get_high_contrast(style));
    const std::string suffix = tn::chinese ? "-zh" : "-en";
    auto capture = [&](const char *page, const char *variant) {
        savePage(preview.window, (std::string(page) + suffix + variant).c_str());
    };
    for (auto page : {"home", "network", "shares", "settings"}) {
        // Layout fixture: suppress real backend refresh when switching
        // pages, holding the injected connected model for every capture.
        preview.refreshing = true;
        gtk_stack_set_visible_child_name(stack, page);
        preview.refreshing = false;
        preview.applyNetworkUi();
        auto *visible = gtk_stack_get_visible_child(stack);
        if (!strcmp(page, "shares"))
            assert(tn::gtkFixture::wait([&] { return labelIn(visible, tn::ui::share::webdavAddress); }));
        for (auto text : {tn::tr("出口节点、路由、DNS 与安全", "Exit nodes, routes, DNS and security"),
                          tn::tr("管理共享目录与远程访问", "Folders and network access"),
                          tn::tr("账号、应用与更新", "Account, application and updates")})
            assert(!labelIn(visible, text));
        gtk_window_set_default_size(preview.window, tn::ui::defaultWidth, tn::ui::defaultHeight);
        assert(tn::gtkFixture::wait([&] { return !preview.compactLayout; }));
        adw_style_manager_set_color_scheme(style, ADW_COLOR_SCHEME_FORCE_LIGHT);
        capture(page, "");
        if (!strcmp(page, "home")) {
            g_signal_emit_by_name(preview.sidebarToggle, "clicked");
            assert(tn::gtkFixture::wait(
                [&] { return !preview.sidebarTick && !gtk_widget_get_visible(preview.navLabels[0]); }));
            capture(page, "-collapsed");
            g_signal_emit_by_name(preview.sidebarToggle, "clicked");
            assert(tn::gtkFixture::wait(
                [&] { return !preview.sidebarTick && gtk_widget_get_visible(preview.navLabels[0]); }));
        }
        adw_style_manager_set_color_scheme(style, ADW_COLOR_SCHEME_FORCE_DARK);
        capture(page, "-dark");
        adw_style_manager_set_color_scheme(style, ADW_COLOR_SCHEME_FORCE_LIGHT);
        if (g_getenv("TN_TEST_MAXIMIZE")) {
            gtk_window_maximize(preview.window);
            assert(tn::gtkFixture::wait([&] { return gtk_window_is_maximized(preview.window); }));
            capture(page, "-maximized");
            gtk_window_unmaximize(preview.window);
            assert(tn::gtkFixture::wait([&] { return !gtk_window_is_maximized(preview.window); }));
        }
        gtk_window_set_default_size(preview.window, 1270, 760);
        capture(page, "-wide");
        if (!strcmp(page, "network")) {
            auto *body = preview.pageBodies[int(tn::ui::Page::Network)];
            assert(gtk_widget_has_css_class(gtk_widget_get_first_child(body), "tn-group-title"));
            assert(gtk_orientable_get_orientation(GTK_ORIENTABLE(body)) == GTK_ORIENTATION_VERTICAL);
            size_t headings = 0;
            for (auto *child = gtk_widget_get_first_child(body); child; child = gtk_widget_get_next_sibling(child))
                if (gtk_widget_has_css_class(child, "tn-group-title"))
                    ++headings;
            assert(headings == tn::ui::groups(tn::ui::Page::Network).size());
            auto *scroll = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(visible));
            gtk_adjustment_set_value(scroll, gtk_adjustment_get_upper(scroll) - gtk_adjustment_get_page_size(scroll));
            capture(page, "-addresses");
            gtk_adjustment_set_value(scroll, 0);
            preview.networkPending = true;
            preview.networkFeedback.begin(tn::NetworkSetting::AcceptDNS, preview.model.identity);
            preview.applyNetworkUi();
            capture(page, "-pending");
            preview.networkPending = false;
            preview.networkFeedback.complete(false);
            preview.applyNetworkUi();
            capture(page, "-failed");
            preview.networkFeedback = {};
            preview.applyNetworkUi();
        }
        gtk_window_set_default_size(preview.window, tn::ui::minWidth, tn::ui::minHeight);
        capture(page, "-minimum");
        assert(gtk_widget_get_width(preview.toastOverlay) <= gtk_widget_get_width(GTK_WIDGET(preview.window)) + 2);
        assert(gtk_widget_get_mapped(preview.homeProgress));
        gtk_window_set_default_size(preview.window, 360, 620);
        assert(tn::gtkFixture::wait([&] { return preview.compactLayout; }));
        capture(page, "-compact");
        if (!strcmp(page, "home")) {
            auto *adjust = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(visible));
            gtk_adjustment_set_value(adjust,
                                     gtk_adjustment_get_upper(adjust) - gtk_adjustment_get_page_size(adjust));
            capture(page, "-compact-devices");
            auto *header = gtk_widget_get_first_child(preview.homeDevices);
            assert(gtk_widget_get_ancestor(preview.homeMode, GTK_TYPE_LIST_BOX_ROW) == header);
            for (auto *b : {preview.chooseMode, preview.checkedMode}) {
                auto *label = GTK_LABEL(gtk_button_get_child(GTK_BUTTON(b)));
                assert(!pango_layout_is_ellipsized(gtk_label_get_layout(label)));
            }
            assert(gtk_widget_grab_focus(preview.chooseMode));
            g_signal_emit_by_name(preview.chooseMode, "clicked");
            assert(preview.settings.sendMode == tn::SendMode::ChooseEachTime &&
                   preview.settings.selectedPeers.size() == 2);
            capture(page, "-compact-choose");
            gtk_adjustment_set_value(adjust, 0);
        }
    }
    gtk_window_set_default_size(preview.window, 920, 690);
    gtk_stack_set_visible_child_name(stack, "home");
    preview.model.offlineDevices.clear();
    preview.model.devices.resize(1);
    preview.settings.selectedPeers.clear();
    preview.applyNetworkUi();
    capture("home", "-single");
    preview.model.devices.clear();
    preview.applyNetworkUi();
    capture("home", "-empty");
    for (auto backend : {"NeedsLogin", "NeedsMachineAuth"}) {
        tn::Network wait;
        wait.backend = backend;
        wait.hasAccount = !strcmp(backend, "NeedsMachineAuth");
        preview.model = tn::ui::Devices::from(std::move(wait));
        preview.applyNetworkUi();
        capture("home", preview.model.signedIn ? "-approval" : "-signed-out");
    }
    preview.model = {};
    preview.model.state = tn::ui::State::Failed;
    preview.model.subtitle = tn::tr("核心不可用", "Core unavailable");
    preview.applyNetworkUi();
    capture("home", "-unavailable");
    preview.serviceConflict = true;
    preview.applyNetworkUi();
    capture("home", "-conflict");
    preview.shutdown();
}
static void previewSharing(GtkApplication *app) {
    assert(g_getenv("TN_TEST_WORKSPACE_PREVIEW"));
    tn::chinese = bool(g_getenv("TN_TEST_CHINESE"));
    if (tn::chinese)
        g_setenv("LC_ALL", "zh_CN.UTF-8", TRUE);
    tn::Core preview(app);
    tn::buildWindow(preview, g_getenv("TN_TEST_DRIVE_HELPER"));
    gtk_window_present(preview.window);
    auto *stack = workspace(preview);
    gtk_stack_set_visible_child_name(stack, "shares");
    auto *page = gtk_stack_get_visible_child(stack);
    auto *cap = g_getenv("TN_TEST_CAPABILITY");
    bool share = !cap || !strcmp(cap, "share"), access = !cap || !strcmp(cap, "access");
    auto *expected = share ? tn::ui::share::folders.get() : tn::ui::share::webdavAddress;
    assert(tn::gtkFixture::wait([&] { return labelIn(page, expected); }));
    auto *style = adw_style_manager_get_for_display(gtk_widget_get_display(GTK_WIDGET(preview.window)));
    std::string stem = tn::chinese ? "shares-zh" : "shares-en";
    if (cap)
        stem += "-" + std::string(cap);
    if (g_getenv("TN_TEST_EMPTY_SHARES"))
        stem += "-empty";
    gtk_window_set_default_size(preview.window, 920, 680);
    adw_style_manager_set_color_scheme(style, ADW_COLOR_SCHEME_FORCE_LIGHT);
    savePage(preview.window, stem.c_str());
    adw_style_manager_set_color_scheme(style, ADW_COLOR_SCHEME_FORCE_DARK);
    savePage(preview.window, (stem + "-dark").c_str());
    adw_style_manager_set_color_scheme(style, ADW_COLOR_SCHEME_FORCE_LIGHT);
    gtk_window_set_default_size(preview.window, 360, 680);
    assert(tn::gtkFixture::wait([&] { return preview.compactLayout; }));
    if (share) {
        auto add = gtk_widget_get_ancestor(labelIn(page, tn::ui::share::add.get()), GTK_TYPE_BUTTON);
        assert(tn::gtkFixture::wait([&] { return gtk_widget_is_sensitive(add); }));
    }
    savePage(preview.window, (stem + "-compact").c_str());
    if (share && labelIn(page, tn::ui::share::rename.get())) {
        auto rename = gtk_widget_get_ancestor(labelIn(page, tn::ui::share::rename.get()), GTK_TYPE_BUTTON);
        auto list = gtk_widget_get_ancestor(rename, GTK_TYPE_LIST_BOX);
        auto height = gtk_widget_get_height(list);
        g_signal_emit_by_name(rename, "clicked");
        assert(tn::gtkFixture::wait([&] { return entryIn(page); }));
        savePage(preview.window, (stem + "-rename-compact").c_str());
        assert(gtk_widget_get_height(list) == height);
        if (access)
            assert(gtk_widget_is_sensitive(gtk_widget_get_ancestor(
                labelIn(page, tn::ui::share::copyWebdav.get()), GTK_TYPE_BUTTON)));
        gtk_window_set_default_size(preview.window, 920, 680);
        savePage(preview.window, (stem + "-rename").c_str());
        auto cancel = gtk_widget_get_ancestor(labelIn(page, tn::tr("取消", "Cancel")), GTK_TYPE_BUTTON);
        g_signal_emit_by_name(cancel, "clicked");
        assert(tn::gtkFixture::wait([&] { return !entryIn(page); }));
        gtk_window_set_default_size(preview.window, 360, 680);
        assert(tn::gtkFixture::wait([&] { return preview.compactLayout; }));
    }
    if (share && g_getenv("TN_TEST_ADD_FORM_PREVIEW")) {
        auto *add = gtk_widget_get_ancestor(labelIn(page, tn::ui::share::add.get()), GTK_TYPE_BUTTON);
        assert(add && tn::gtkFixture::wait([&] { return gtk_widget_is_sensitive(add); }));
        g_signal_emit_by_name(add, "clicked");
        auto *startLabel = tn::tr("开始共享", "Start sharing");
        assert(tn::gtkFixture::wait([&] { return labelIn(page, startLabel); }));
        auto *field = entryIn(page);
        assert(field);
        gtk_editable_set_text(GTK_EDITABLE(field), "demo share");
        auto *start = gtk_widget_get_ancestor(labelIn(page, startLabel), GTK_TYPE_BUTTON);
        assert(start && gtk_widget_is_sensitive(start));
        assert(gtk_widget_get_ancestor(field, GTK_TYPE_LIST_BOX) ==
               gtk_widget_get_ancestor(labelIn(page, tn::ui::share::folders.get()), GTK_TYPE_LIST_BOX));
        savePage(preview.window, (stem + "-add-compact").c_str());
        gtk_window_set_default_size(preview.window, 920, 680);
        assert(tn::gtkFixture::wait([&] { return !preview.compactLayout; }));
        savePage(preview.window, (stem + "-add").c_str());
        adw_style_manager_set_color_scheme(style, ADW_COLOR_SCHEME_FORCE_DARK);
        savePage(preview.window, (stem + "-add-dark").c_str());
        auto *cancelBtn = gtk_widget_get_ancestor(labelIn(page, tn::tr("取消", "Cancel")), GTK_TYPE_BUTTON);
        assert(cancelBtn);
        g_signal_emit_by_name(cancelBtn, "clicked");
        assert(tn::gtkFixture::wait([&] { return !entryIn(page); }));
    }
    if (access) {
        auto *address = labelIn(page, tn::ui::share::webdavAddress);
        assert(address && gtk_label_get_selectable(GTK_LABEL(address)));
    }
    for (auto title : {tn::ui::share::add.get(), tn::ui::share::copyWebdav.get(), tn::ui::share::rename.get(),
                       tn::ui::share::stop.get()}) {
        auto *hit = labelIn(page, title);
        if (!hit)
            continue;
        auto *b = gtk_widget_get_ancestor(hit, GTK_TYPE_BUTTON);
        graphene_rect_t bounds{};
        assert(b && gtk_widget_compute_bounds(b, page, &bounds) && bounds.origin.x >= 0 &&
               bounds.origin.x + bounds.size.width <= gtk_widget_get_width(page) + 1);
    }
    preview.shutdown();
}
static void previewChinese(GtkApplication *app) {
    assert(g_getenv("TN_TEST_DRIVE_HELPER") && g_getenv("TN_TEST_WORKSPACE_PREVIEW"));
    tn::chinese = true;
    g_setenv("LC_ALL", "zh_CN.UTF-8", TRUE);
    tn::Core preview(app);
    tn::buildWindow(preview, g_getenv("TN_TEST_DRIVE_HELPER"));
    gtk_window_present(preview.window);
    auto stack = workspace(preview);
    if (!g_getenv("TN_TEST_UNAVAILABLE") && !g_getenv("TN_TEST_SETUP_ONLY")) {
        tn::Network n;
        n.online = true;
        n.hasAccount = true;
        n.identity = "42:fixture";
        n.backend = "Running";
        n.pc = "100.64.0.1";
        n.ipv6 = "fd7a:115c:a1e0::1";
        n.accountEmail = "demo@example.test";
        n.prefs = tn::NetworkPrefs{};
        n.peers = {{"42:one", "100.64.0.2", "Pixel 9 Pro", true}, {"42:two", "100.64.0.3", "Ubuntu desktop"}};
        n.offlinePeers = {{"42:three", "100.64.0.4", "Windows Studio"}};
        preview.model = tn::ui::Devices::from(std::move(n));
        preview.settings.selectedPeers = {"42:one", "42:three"};
        preview.settings.sendMode = tn::SendMode::Checked;
        preview.applyNetworkUi();
        gtk_window_set_default_size(preview.window, 920, 760);
        savePage(preview.window, "home-zh");
        preview.settings.sendMode = tn::SendMode::ChooseEachTime;
        preview.applyNetworkUi();
        savePage(preview.window, "home-choose-zh");
        gtk_stack_set_visible_child_name(stack, "settings");
        savePage(preview.window, "settings-zh");
    }
    gtk_stack_set_visible_child_name(stack, "shares");
    if (g_getenv("TN_TEST_UNAVAILABLE")) {
        auto page = gtk_stack_get_visible_child(stack);
        assert(tn::gtkFixture::wait([&] {
            assert(!labelIn(page, tn::ui::share::policyUrl));
            return labelIn(page, tn::ui::share::permissionsUnknown.get());
        }));
        savePage(preview.window, "permission-unknown-zh");
        gtk_stack_set_visible_child_name(stack, "settings");
        gtk_stack_set_visible_child_name(stack, "shares");
        tn::gtkFixture::pump(360);
        assert(labelIn(page, tn::ui::share::permissionsUnknown.get()) && !labelIn(page, tn::ui::share::policyUrl));
        preview.shutdown();
        assert(!preview.window);
        return;
    }
    if (g_getenv("TN_TEST_SETUP_ONLY")) {
        gtk_window_set_default_size(preview.window, 820, 650);
        tn::gtkFixture::pump(360);
        savePage(preview.window, "setup-only-zh");
        auto page = gtk_stack_get_visible_child(stack);
        int json = 0, explanation = 0, actions = 0;
        auto inspect = [&](auto &&self, GtkWidget *w) -> void {
            if (!gtk_widget_get_visible(w))
                return;
            if (GTK_IS_BUTTON(w))
                ++actions;
            if (GTK_IS_LABEL(w)) {
                auto label = GTK_LABEL(w);
                auto t = gtk_label_get_text(label);
                if (g_str_has_prefix(t, "{\n") && gtk_label_get_selectable(label)) {
                    assert(strstr(t, "\"rw\"") && strstr(t, "\"shares\": [\"*\"]") && !strstr(t, "example.com"));
                    gtk_label_select_region(label, 0, 12);
                    int lo, hi;
                    assert(gtk_label_get_selection_bounds(label, &lo, &hi) && lo == 0 && hi == 12);
                    gtk_label_select_region(label, 0, 0);
                    ++json;
                }
                if (!strcmp(t, "https://console.tailscale.com/admin/acls/file")) {
                    assert(strstr(gtk_label_get_label(label), "<a href="));
                    ++explanation;
                }
            }
            for (auto c = gtk_widget_get_first_child(w); c; c = gtk_widget_get_next_sibling(c))
                self(self, c);
        };
        inspect(inspect, page);
        assert(json == 1 && explanation == 1 && actions == 0);
        preview.shutdown();
        assert(!preview.window);
        return;
    }
    savePage(preview.window, "sharing-zh");
    auto findOpen = [&](auto &&self, GtkWidget *w) -> GtkWidget * {
        if (GTK_IS_LABEL(w) && gtk_label_get_selectable(GTK_LABEL(w)) &&
            g_str_has_prefix(gtk_label_get_text(GTK_LABEL(w)), "{\n"))
            return w;
        for (auto c = gtk_widget_get_first_child(w); c; c = gtk_widget_get_next_sibling(c))
            if (auto f = self(self, c))
                return f;
        return nullptr;
    };
    auto page = gtk_stack_get_visible_child(stack);
    assert(!findOpen(findOpen, page));
    auto scroll = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(page));
    if (g_getenv("TN_TEST_REFLOW")) {
        auto settle = []() { tn::gtkFixture::pump(224); };
        for (auto key : {"settings", "shares"}) {
            gtk_stack_set_visible_child_name(stack, key);
            for (auto dims :
                 {std::pair{300, 520}, std::pair{900, 350}, std::pair{1100, 740}, std::pair{320, 570}}) {
                gtk_window_set_default_size(preview.window, dims.first, dims.second);
                settle();
                auto viewport = gtk_stack_get_visible_child(stack);
                auto adj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(viewport));
                gtk_adjustment_set_value(adj, 0);
                assert(gtk_widget_get_width(preview.toastOverlay) <=
                       gtk_widget_get_width(GTK_WIDGET(preview.window)) + 2);
                if (dims.first == 320 || dims.first == 1100)
                    savePage(preview.window, (std::string(key) + "-" + std::to_string(dims.first)).c_str());
            }
        }
    }
    gtk_window_set_default_size(preview.window, 820, 650);
    gtk_stack_set_visible_child_name(stack, "shares");
    gtk_adjustment_set_value(scroll, 0);
    savePage(preview.window, "combined-shares-zh");
    preview.shutdown();
    assert(!preview.window);
}
static void previewWorkspace(tn::Core &core, GtkStack *stack) {
    savePage(core.window, "settings");
    if (g_getenv("TN_TEST_WORKSPACE_PREVIEW")) {
        auto sm = adw_style_manager_get_for_display(gtk_widget_get_display(GTK_WIDGET(core.window)));
        auto saved = core.model;
        tn::Network n;
        n.online = true;
        n.hasAccount = true;
        n.identity = "42:fixture";
        n.backend = "Running";
        n.pc = "100.64.0.1";
        n.ipv6 = "fd7a:115c:a1e0::1";
        n.accountEmail = "demo@example.test";
        n.peers = {{"42:one", "100.64.0.2", "Pixel 9 Pro", true}, {"42:two", "100.64.0.3", "Ubuntu desktop"}};
        n.offlinePeers = {{"42:three", "100.64.0.4", "Windows Studio"}};
        n.prefs = tn::NetworkPrefs{};
        core.model = tn::ui::Devices::from(std::move(n));
        core.settings.selectedPeers = {"42:one", "42:three"};
        core.settings.sendMode = tn::SendMode::Checked;
        core.applyNetworkUi();
        gtk_stack_set_visible_child_name(stack, "home");
        gtk_window_set_default_size(core.window, 920, 760);
        adw_style_manager_set_color_scheme(sm, ADW_COLOR_SCHEME_FORCE_LIGHT);
        savePage(core.window, "home");
        core.settings.sendMode = tn::SendMode::ChooseEachTime;
        core.applyNetworkUi();
        savePage(core.window, "home-choose");
        core.settings.sendMode = tn::SendMode::Checked;
        core.applyNetworkUi();
        adw_style_manager_set_color_scheme(sm, ADW_COLOR_SCHEME_FORCE_DARK);
        savePage(core.window, "home-dark");
        adw_style_manager_set_color_scheme(sm, ADW_COLOR_SCHEME_FORCE_LIGHT);
        gtk_window_set_default_size(core.window, 360, 620);
        savePage(core.window, "home-compact");
        auto *homeScroll = GTK_SCROLLED_WINDOW(gtk_stack_get_visible_child(stack));
        auto *homeAdjust = gtk_scrolled_window_get_vadjustment(homeScroll);
        gtk_adjustment_set_value(homeAdjust,
                                 gtk_adjustment_get_upper(homeAdjust) - gtk_adjustment_get_page_size(homeAdjust));
        savePage(core.window, "home-compact-devices");
        gtk_adjustment_set_value(homeAdjust, 0);
        gtk_window_set_default_size(core.window, 920, 690);
        gtk_stack_set_visible_child_name(stack, "settings");
        core.model = std::move(saved);
        core.settings.selectedPeers.clear();
        core.settings.sendMode = tn::SendMode::ChooseEachTime;
        core.applyNetworkUi();
    }
    if (g_getenv("TN_TEST_WORKSPACE_PREVIEW")) {
        auto saved = core.model;
        core.refreshing = true;
        gtk_stack_set_visible_child_name(stack, "network");
        tn::Network n;
        n.online = true;
        n.hasAccount = true;
        n.identity = "42:fixture";
        n.backend = "Running";
        n.pc = "100.64.0.1";
        n.ipv6 = "fd7a:115c:a1e0::1";
        n.peers.push_back({"42:one", "100.64.0.2", "Fixture device"});
        n.prefs = tn::NetworkPrefs{};
        core.refreshing = false;
        core.model = tn::ui::Devices::from(std::move(n));
        core.applyNetworkUi();
        savePage(core.window, "network");
        core.refreshing = true;
        gtk_stack_set_visible_child_name(stack, "settings");
        core.refreshing = false;
        core.model = std::move(saved);
        core.applyNetworkUi();
    }
}
