// SPDX-License-Identifier: BSD-3-Clause
#define require(test) do{if(!(test)){std::fprintf(stderr,"Taildrive fixture failed at line %d: %s\n",__LINE__,#test);::tn::require(false);}}while(0)
void testTaildriveManager(const wstring &fixture) {
    // Share and access are separate. A feature on a peer, a missing cap map or
    // the mere existence of a login must not grant access to shared folders.
    for (int mask = 0; mask < 8; ++mask) {
        Network net;
        net.driveCapsKnown = bool(mask & 4);
        net.driveShare = bool(mask & 2);
        net.driveAccess = bool(mask & 1);
        for (bool publish : {false, true}) {
            bool allowed = false;
            try {
                requireDrive(net, publish);
                allowed = true;
            } catch (const wstring &) {
            }
            require(allowed == (net.driveCapsKnown && (publish ? net.driveShare : net.driveAccess)));
        }
    }
    require(goodName(L"docs 2026") && !goodName(L"docs/file") && !goodName(L" wrong"));
    auto v=parseDriveShares(R"([{"name":"sets 2","path":"C:\\Data","who":"user"}])");
    require(v.size()==1&&v[0].name=="sets 2"&&v[0].path=="C:\\Data"&&v[0].who=="user");
    require(parseDriveShares("null").empty());
    require(statusNotification(R"({"PeersRemoved":["n1"],"OutgoingFiles":[]})"));
    require(!sessionNotification(R"({"PeersRemoved":["n1"],"OutgoingFiles":[]})"));
    require(sessionNotification(R"({"SessionID":"session","OutgoingFiles":[]})"));
    require(!statusNotification(R"({"OutgoingFiles":[],"State":null})"));

    require(driveJsonString("C:\\資料")=="\"C:\\\\資料\"");
    wchar_t exe[32768];
    require(GetModuleFileNameW(nullptr, exe, 32768) > 0);
    wstring file = exe;
    file.resize(file.find_last_of(L"\\/") + 1);
    file += L"TailNova.exe";
    auto module = LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
    require(module);
    Finally free{[&] { FreeLibrary(module); }};
    HWND fixtureHost=CreateWindowW(L"STATIC",L"Fixture",WS_OVERLAPPEDWINDOW,0,0,960,720,nullptr,nullptr,nullptr,nullptr);
    require(fixtureHost);Finally releaseHost{[&]{DestroyWindow(fixtureHost);}};ShowWindow(fixtureHost,SW_SHOWNOACTIVATE);
    State s;
    s.fixture = true;
    static wstring copiedWebdav;
    copiedWebdav.clear();
    s.copyText=[](HWND,const wstring& text){copiedWebdav=text;};
    s.resources = (HINSTANCE)module;
    HWND h = CreateDialogParamW(module, MAKEINTRESOURCEW(TD_DIALOG), fixtureHost, dialog, (LPARAM)&s);
    require(h);
    Finally finish{[&] { DestroyWindow(h); }};
    HWND policy=GetDlgItem(h,TD_POLICY);
    require(GetDlgItem(h,TD_CONSOLE) && policy);
    auto childShown=[&](int id){return (GetWindowLongPtrW(GetDlgItem(h,id),GWL_STYLE)&WS_VISIBLE)!=0;};
    auto noGuide=[&]{require(!childShown(TD_POLICY)&&!childShown(TD_SETUP_NOTE)&&!childShown(TD_CONSOLE)&&!GetPropW(h,L"TailNova.SetupOnly"));};
    auto notice=[&]{wchar_t b[256]{};GetDlgItemTextW(h,TD_MESSAGE,b,256);return wstring(b);};
    // Exercise actual completion and layout messages without a live backend.
    noGuide();require(childShown(TD_MESSAGE)&&!childShown(TD_SHARE)&&notice()==ui::share::checking.get());
    UINT_PTR testToken=1000;
    auto complete=[&](bool known,bool publish,bool access){
        s.job=std::make_shared<Result>();s.job->token=++testToken;s.job->reading=true;s.job->capsKnown=known;
        s.job->share=publish;s.job->access=access;s.job->listed=known&&publish;s.job->done=true;
        SendMessageW(h,TN_DRIVE_DONE,s.job->token-1,0);require(bool(s.job));
        SendMessageW(h,TN_DRIVE_DONE,s.job->token,0);require(!s.job);
    };
    complete(true,true,true);noGuide();require(childShown(TD_SHARE));
    for(int pass=0;pass<3;++pass){
        SendMessageW(h,WM_SIZE,0,0);noGuide();complete(true,true,true);noGuide();
    }
    complete(false,false,false);noGuide();require(childShown(TD_MESSAGE)&&!childShown(TD_SHARE)&&notice()==ui::share::permissionsUnknown.get());
    complete(true,false,false);require(childShown(TD_POLICY)&&childShown(TD_CONSOLE)&&GetPropW(h,L"TailNova.SetupOnly"));
    ValidateRect(h,nullptr);layout(h,s);RECT dirty{};require(!GetUpdateRect(h,&dirty,FALSE));
    complete(true,true,true);noGuide();require(childShown(TD_SHARE));
    wchar_t txt[4096]{},cls[32]{};GetWindowTextW(policy,txt,4096);GetClassNameW(policy,cls,32);
    auto style=GetWindowLongPtrW(policy,GWL_STYLE);
    require(isPolicyRich(policy) && (style&ES_READONLY) && (style&ES_MULTILINE) &&
            (style&WS_TABSTOP));
    auto canon=[](wstring v){v.erase(std::remove(v.begin(),v.end(),L'\r'),v.end());return v;};
    require(canon(policyText())==canon(txt));
    auto checkColors=[&](bool dark){
        s.look.apply(h,dark?1:0);const auto text=tutorial::document();
        auto normal=s.look.hc?GetSysColor(COLOR_WINDOWTEXT):Look::rgb(s.look.c.ink);
        auto colorAt=[&](LONG offset){CHARRANGE span{offset,offset+1};SendMessageW(policy,EM_EXSETSEL,0,(LPARAM)&span);
            CHARFORMAT2W f{};f.cbSize=sizeof f;SendMessageW(policy,EM_GETCHARFORMAT,SCF_SELECTION,(LPARAM)&f);return f.crTextColor;};
        auto token=text.find("\"rw\"");require(token!=text.npos&&colorAt((LONG)token)==normal);
    };
    checkColors(false);checkColors(true);s.look.apply(h);SendMessageW(policy,EM_SETSEL,0,0);
    s.capsKnown=true;s.mayShare=s.mayAccess=false;layout(h,s);
    for (int id : {TD_SHARE, TD_COPY_WEBDAV}) {
        SendMessageW(h, WM_COMMAND, id, 0);
        wchar_t text[256]{};
        GetDlgItemTextW(h, TD_MESSAGE, text, 256);
        require(wstring(text) == denied(id == TD_SHARE) && !s.job && copiedWebdav.empty());
    }
    s.capsKnown=s.mayShare=s.mayAccess=true;layout(h,s);
    require(GetDlgItem(h, TD_SHARE) && GetDlgItem(h, TD_COPY_WEBDAV) && GetDlgItem(h, TD_LIST) && s.size.cx > 0);
    if (GetEnvironmentVariableW(L"TN_TEST_SHELL_PICKER", nullptr, 0)) {
        // Capture the real controls before interacting, without switching desktops.
        for (int view : {0,1,2}) {
            int mode = view == 1 ? 1 : 0;
            if (view == 2) {
                // The production root owns the scrollbar. Resize its viewport as well as the child page.
    SetWindowPos(fixtureHost,nullptr,0,0,380,270,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    MINMAXINFO bounds{}; SendMessageW(h,WM_GETMINMAXINFO,0,(LPARAM)&bounds);
                SetWindowPos(h,nullptr,0,0,bounds.ptMinTrackSize.x,bounds.ptMinTrackSize.y,SWP_NOMOVE|SWP_NOZORDER);
            }
            s.look.apply(h, mode);
            require(s.look.hc || (s.look.c.bg == (mode ? visual::night.bg : visual::day.bg) && s.look.c.button == (mode ? visual::night.button : visual::day.button)));
            ShowWindow(h, SW_SHOWNOACTIVATE);
            UpdateWindow(h);
            RECT rc{};
            GetClientRect(h, &rc);
            auto screen = GetDC(h);
            auto dc = CreateCompatibleDC(screen);
            auto bitmap = CreateCompatibleBitmap(screen, rc.right, rc.bottom);
            require(dc && bitmap);
            auto prev = SelectObject(dc, bitmap);
            require(PrintWindow(h, dc, PW_CLIENTONLY));
            // Confirm the navigation is actually drawn, not just geometrically visible.
            if(!s.look.hc) {
                RECT nav{};GetWindowRect(GetDlgItem(h,TD_COPY_WEBDAV),&nav);
                MapWindowPoints(HWND_DESKTOP,h,(POINT*)&nav,2);
                unsigned inkPixels=0;
                for(int y=nav.top+3;y<nav.bottom-3;++y)for(int x=nav.left+3;x<nav.right-3;++x){
                    auto value=GetPixel(dc,x,y);
                    if(value!=CLR_INVALID && (mode?GetRValue(value)>155:GetRValue(value)<95))++inkPixels;
                }
                require(inkPixels>45);
            }
            SelectObject(dc, prev);
            DeleteDC(dc);
            ReleaseDC(h, screen);
            Payload png;
            png.bitmap = {bitmap, [](void *p) { DeleteObject(p); }};
            encodeImage(png);
            Handle file(CreateFileW((fixture + (view == 2 ? L"\\taildrive-compact.png" : mode ? L"\\taildrive-dark.png" : L"\\taildrive-light.png")).c_str(), GENERIC_WRITE, 0, nullptr,
                                    CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
            require(file);
            writeAll(file, png.png.data(), png.png.size());
        }
        s.look.apply(h);
    }
    require(!childShown(TD_NAME) && !IsWindowEnabled(GetDlgItem(h, TD_REMOVE)));
    require(guessName(L"D:\\OTHER\\BT") == L"bt" && guessName(L"C:\\中文").empty());
    // Drive the real parent button and the actual Shell picker. Cancel, so neither
    // the fixture nor the user's account can publish a folder or change any drive.
    if (GetEnvironmentVariableW(L"TN_TEST_SHELL_PICKER", nullptr, 0)) {
        struct Watch {
            HWND owner;
            bool saw = false;
            DWORD start;
        };
        Watch watch{h, false, GetTickCount()};
        SetPropW(h, L"TailNova.PickerTest", (HANDLE)&watch);
        auto timer = SetTimer(h, 55, 60, [](HWND owner, UINT, UINT_PTR, DWORD now) {
            auto *w = (Watch *)GetPropW(owner, L"TailNova.PickerTest");
            EnumThreadWindows(
                GetCurrentThreadId(),
                [](HWND d, LPARAM arg) -> BOOL {
                    auto *w = (Watch *)arg;
                    if (GetWindow(d,GW_OWNER)!=w->owner && GetWindow(d,GW_OWNER)!=GetAncestor(w->owner,GA_ROOT))
                        return TRUE;
                    wchar_t title[180]{};
                    GetWindowTextW(d, title, 180);
                    if (wstring(title) == tr(L"选择要共享的本机目录", L"Choose a local folder to share")) {
                        w->saw = true;
                        PostMessageW(d, WM_COMMAND, IDCANCEL, 0);
                    } else if (GetTickCount() - w->start > 6000)
                        PostMessageW(d, WM_CLOSE, 0, 0);
                    return TRUE;
                },
                (LPARAM)w);
            (void)now;
        });
        require(timer);
        s.scope="fixture";SendDlgItemMessageW(h, TD_SHARE, BM_CLICK, 0, 0);
        KillTimer(h, timer);
        RemovePropW(h, L"TailNova.PickerTest");
        require(watch.saw && !s.job);
    }
    // Inline add is the original page, with address and list retained.
    s.scope="fixture";s.fixtureFolder=L"D:\\OTHER\\BT";
    SendMessageW(h,WM_COMMAND,TD_SHARE,0);
    require(s.draft&&s.draft->action==TD_SHARE&&childShown(TD_NAME)&&childShown(TD_WEBDAV_URL));
    require(GetParent(GetDlgItem(h,TD_NAME))==h&&!s.job&&!GetPropW(h,L"TailNova.FormMin"));
    require(IsWindowEnabled(GetDlgItem(h,TD_COPY_WEBDAV)));
    SendMessageW(h,WM_COMMAND,TD_COPY_WEBDAV,0);
    require(copiedWebdav==ui::share::webdavAddress&&s.draft&&!s.job);
    wchar_t value[130]{};GetDlgItemTextW(h,TD_NAME,value,130);require(wstring(value)==L"bt");
    SetDlgItemTextW(h,TD_NAME,L"D:\\OTHER\\BT");
    SendMessageW(h,WM_COMMAND,TD_CONFIRM_EDIT,0);require(s.draft&&!s.job);
    SendMessageW(GetDlgItem(h,TD_NAME),WM_KEYDOWN,VK_ESCAPE,0);require(!s.draft&&!s.job&&!childShown(TD_NAME));
    SendMessageW(h,WM_COMMAND,TD_SHARE,0);SetDlgItemTextW(h,TD_NAME,L"sample");
    s.scope="changed";SendMessageW(h,WM_COMMAND,TD_CONFIRM_EDIT,0);require(!s.draft&&!s.job);
    s.scope="fixture";SendMessageW(h,WM_COMMAND,TD_SHARE,0);SetDlgItemTextW(h,TD_NAME,L"sample");
    SendMessageW(GetDlgItem(h,TD_NAME),WM_KEYDOWN,VK_RETURN,0);
    require(!s.draft&&s.job&&s.fixtureAction==TD_SHARE&&s.fixtureName==L"sample"&&s.fixturePath==L"D:\\OTHER\\BT");
    s.job.reset();busy(h,false);
    SendMessageW(h,TN_DRIVE_FIXTURE_ROWS,TRUE,0);SendMessageW(h,TN_DRIVE_FIXTURE_EDIT,2,0);
    require(s.draft&&s.draft->action==TD_RENAME&&childShown(TD_LIST)&&childShown(TD_WEBDAV_URL)&&childShown(TD_NAME));
    SetDlgItemTextW(h,TD_NAME,L"renamed");SendMessageW(h,WM_COMMAND,TD_CONFIRM_EDIT,0);
    require(!s.draft&&s.job&&s.fixtureAction==TD_RENAME&&s.fixtureOld==s.shares[0].name&&s.fixtureRow==s.shares[0].line&&s.fixtureName==L"renamed");
    s.job.reset();busy(h,false);SendMessageW(h,TN_DRIVE_FIXTURE_ROWS,FALSE,0);
    // Confirm the production editor consumes input in the current top-level
    // window. This probes the form only; it never invokes the sharing backend.
    ShowWindow(h,SW_SHOWNOACTIVATE);
    s.capsKnown=true;s.mayShare=s.mayAccess=false;layout(h,s);
    const auto content=policyText();
    // Check the native hit map for two lines and select that exact range without
    // grabbing the user's physical pointer (RichEdit polls it during a drag).
    SetFocus(policy);SendMessageW(policy,EM_SETSEL,0,0);SendMessageW(policy,EM_SCROLLCARET,0,0);
    POINT scrollTop{};SendMessageW(policy,EM_SETSCROLLPOS,0,(LPARAM)&scrollTop);
    auto charAt=[&](LONG pos){POINTL p{};SendMessageW(policy,EM_POSFROMCHAR,(WPARAM)&p,pos);
        return (LONG)SendMessageW(policy,EM_CHARFROMPOS,0,(LPARAM)&p);};
    CHARRANGE sample{charAt(0),charAt(24)};require(sample.cpMin==0 && sample.cpMax>=20);
    SendMessageW(policy,EM_EXSETSEL,0,(LPARAM)&sample);
    DWORD lo=0,hi=0;SendMessageW(policy,EM_GETSEL,(WPARAM)&lo,(LPARAM)&hi);require(lo==0 && hi>=20);
    SendMessageW(policy,WM_CHAR,1,0);
    SendMessageW(policy,EM_GETSEL,(WPARAM)&lo,(LPARAM)&hi);require(lo==0 && hi==tutorial::document().size());
    SendMessageW(policy,WM_CHAR,L'x',0);GetWindowTextW(policy,txt,4096);require(canon(content)==canon(txt));
    SendMessageW(policy,EM_SETSEL,0,0);
    s.mayShare=s.mayAccess=true;layout(h,s);
    if (GetEnvironmentVariableW(L"TN_TEST_TAILDRIVE_READONLY", nullptr, 0)) {
        // Exercise the actual read-only refresh path against an explicitly opted-in
        // local daemon; never copy to the system clipboard or change a share.
        auto current = driveState(activeBackend());
        SendMessageW(h,WM_COMMAND,TD_REFRESH,0);
        require(bool(s.job));
        auto deadline = GetTickCount64() + 20000;
        while (!s.job->done && GetTickCount64() < deadline)
            Sleep(25);
        require(s.job->done && s.job->scope == current.identity);
        SendMessageW(h,TN_DRIVE_DONE,s.job->token,0);
        require(!s.job);
        if (current.driveCapsKnown && !current.driveShare) {
            wchar_t text[200]{};
            GetDlgItemTextW(h, TD_EMPTY, text, 200);
            require(wstring(text) == tr(L"这台电脑尚未开通文件夹共享", L"Folder sharing is not enabled on this computer"));
        }
        if (current.driveCapsKnown && !current.driveAccess) {
            wchar_t text[200]{};
            GetDlgItemTextW(h, TD_NET_HINT, text, 200);
            require(wstring(text) == tr(L"本机尚未开通共享访问。", L"Shared folder access is not enabled on this PC."));
        }
    }
    s.capsKnown=s.mayShare=s.mayAccess=true;layout(h,s);
    auto visible=[&](int id){return (GetWindowLongPtrW(GetDlgItem(h,id),GWL_STYLE)&WS_VISIBLE)!=0;};
    require(visible(TD_COPY_WEBDAV)&&visible(TD_WEBDAV_URL)&&visible(TD_SHARE)&&(visible(TD_EMPTY)||visible(TD_LIST)));
    HWND address=GetDlgItem(h,TD_WEBDAV_URL);
    require((GetWindowLongPtrW(address,GWL_STYLE)&(ES_READONLY|WS_TABSTOP))==(ES_READONLY|WS_TABSTOP));
    wchar_t url[80]{};GetWindowTextW(address,url,80);require(wstring(url)==L"http://100.100.100.100:8080/");
    SendMessageW(address,WM_CHAR,L'x',0);GetWindowTextW(address,url,80);require(wstring(url)==ui::share::webdavAddress);
    SendMessageW(h,WM_COMMAND,TD_COPY_WEBDAV,0);
    require(copiedWebdav==ui::share::webdavAddress&&!s.job&&notice()==ui::share::webdavCopied.get());
    auto measure=[&](int id){RECT r{};GetWindowRect(GetDlgItem(h,id),&r);return r;};
    RECT field=measure(TD_WEBDAV_URL),button=measure(TD_COPY_WEBDAV),message=measure(TD_MESSAGE);
    require((field.bottom<=button.top||field.right<=button.left)&&button.bottom<=message.top);
    // Only explicit confirmation may dispatch a stop for the captured record.
    SendMessageW(h,TN_DRIVE_FIXTURE_ROWS,TRUE,0);
    HWND rows=GetDlgItem(h,TD_LIST);SendMessageW(rows,LB_SETCURSEL,0,0);
    RECT item{};require(SendMessageW(rows,LB_GETITEMRECT,0,(LPARAM)&item)!=LB_ERR);
    int rowDpi=GetDpiForWindow(rows);auto dip=[&](int n){return float(n)*96/rowDpi;};
    auto stopAction=DriveSurface::stopBox(dip(item.right-item.left),dip(item.bottom-item.top));
    int sx=item.left+int((stopAction.left+stopAction.right)*rowDpi/192),sy=item.top+int((stopAction.top+stopAction.bottom)*rowDpi/192);
    require(folderActionAt(rows,{sx,sy},0)==TD_REMOVE);
    // Releasing over the stop action without its matching press must not
    // remove anything, and dragging there from the name lane must not either.
    SendMessageW(rows,WM_LBUTTONUP,0,MAKELPARAM(sx,sy));require(!s.job);
    SendMessageW(rows,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(item.left+10,item.top+10));
    SendMessageW(rows,WM_LBUTTONUP,0,MAKELPARAM(sx,sy));require(!s.job);
    SendMessageW(rows,LB_SETCURSEL,0,0);
    auto beforeList=measure(TD_LIST),beforeAddress=measure(TD_WEBDAV_URL);
    SendMessageW(rows,WM_KEYDOWN,VK_F2,0);require(s.draft&&s.draft->action==TD_RENAME&&!s.job);
    require(visible(TD_LIST)&&visible(TD_WEBDAV_URL)&&visible(TD_NAME));
    auto afterList=measure(TD_LIST),afterAddress=measure(TD_WEBDAV_URL);
    require(EqualRect(&beforeList,&afterList)&&EqualRect(&beforeAddress,&afterAddress));
    SendMessageW(GetDlgItem(h,TD_NAME),WM_KEYDOWN,VK_ESCAPE,0);
    require(!s.draft&&IsWindowEnabled(rows)&&!visible(TD_NAME));
    SendMessageW(rows,WM_KEYDOWN,VK_F2,0);
    SendMessageW(h,WM_COMMAND,IDCANCEL,0);
    SendMessageW(rows,WM_KEYDOWN,VK_DELETE,0);require(s.draft&&s.draft->action==TD_REMOVE&&!s.job);
    SendMessageW(h,WM_COMMAND,IDCANCEL,0);require(!s.draft&&!s.job);
    SendMessageW(rows,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(sx,sy));
    SendMessageW(rows,WM_LBUTTONUP,0,MAKELPARAM(sx,sy));
    require(s.draft&&s.draft->action==TD_REMOVE&&!s.job&&!childShown(TD_NAME));
    SendMessageW(h,WM_COMMAND,TD_CANCEL_EDIT,0);require(!s.draft&&!s.job);
    SendMessageW(h,WM_COMMAND,TD_REMOVE,0);require(s.draft&&!s.job);
    SendMessageW(h,WM_COMMAND,TD_CONFIRM_EDIT,0);
    require(s.job&&s.fixtureAction==TD_REMOVE&&s.fixtureOld==s.shares[0].name&&s.fixtureRow==s.shares[0].line);
    require(!s.draft&&!IsWindowEnabled(rows)&&!IsWindowEnabled(GetDlgItem(h,TD_SHARE)));
    auto pending=s.job;SendMessageW(h,WM_COMMAND,TD_REMOVE,0);require(s.job==pending);
    s.job.reset();busy(h,false);SendMessageW(h,TN_DRIVE_FIXTURE_ROWS,FALSE,0);
    auto root=GetAncestor(h,GA_ROOT);
    desktopInputCue(root,WM_LBUTTONDOWN);require(!desktopFocusCue(GetDlgItem(h,TD_COPY_WEBDAV),ODS_FOCUS));
    desktopInputCue(root,WM_KEYDOWN);require(desktopFocusCue(GetDlgItem(h,TD_COPY_WEBDAV),ODS_FOCUS|ODS_NOFOCUSRECT));
    desktopInputCue(root,WM_LBUTTONDOWN);
    s.mayAccess=false;layout(h,s);require(visible(TD_SHARE)&&!visible(TD_WEBDAV_URL)&&!visible(TD_COPY_WEBDAV));
    s.mayAccess=true;s.mayShare=false;layout(h,s);require(!visible(TD_SHARE)&&visible(TD_WEBDAV_URL)&&visible(TD_COPY_WEBDAV));
    s.mayShare=true;layout(h,s);
    // The production root owns the scrollbar. Resize its viewport as well as the child page.
    SetWindowPos(fixtureHost,nullptr,0,0,380,270,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    MINMAXINFO bounds{}; SendMessageW(h,WM_GETMINMAXINFO,0,(LPARAM)&bounds);
    SetWindowPos(h,nullptr,0,0,bounds.ptMinTrackSize.x,bounds.ptMinTrackSize.y,SWP_NOMOVE|SWP_NOZORDER);
    RECT a,b;GetWindowRect(GetDlgItem(h,TD_LIST),&a);
    auto checkBlocks=[&]{
        require(!visible(TD_INTRO)&&!visible(TD_RULE)&&!visible(TD_POLICY)&&!visible(TD_CONSOLE)&&!visible(TD_SETUP_NOTE));
        auto entry=measure(visible(TD_LIST)?TD_LIST:TD_EMPTY),message=measure(TD_MESSAGE);require(entry.bottom<=measure(TD_NET_HINT).top&&measure(TD_COPY_WEBDAV).bottom<=message.top);
    };
    checkBlocks();
    SetWindowPos(fixtureHost,nullptr,0,0,960,720,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    SetWindowPos(h, nullptr, 0, 0, s.outer.cx + 100, s.outer.cy + 70,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    GetWindowRect(GetDlgItem(h, TD_LIST), &b);
    require(s.look.wide && b.right>b.left && b.bottom>b.top);checkBlocks();
}
#undef require
