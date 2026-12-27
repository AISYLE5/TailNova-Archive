// SPDX-License-Identifier: BSD-3-Clause
#include "capture.inc"
void testModernPrompts(const wstring& captures){
    auto save=[&](Prompt& p,const wstring& label){
        require(p.hwnd&&IsWindowVisible(p.hwnd));
        wchar_t cls[64]{};GetClassNameW(p.hwnd,cls,64);require(wstring(cls)==windowClass);
        RECT r{};GetClientRect(p.hwnd,&r);
        require(r.right>0&&r.bottom>0&&p.dpi>=96);
        for(auto& b:p.buttons){
            require(IsWindowVisible(b.hwnd)&&IsWindowEnabled(b.hwnd));
            require(GetWindowLongPtrW(b.hwnd,GWL_STYLE)&WS_TABSTOP);
        }
        if(!captures.empty())captureClient(p.hwnd,captures+L"\\"+label+L".png",CREATE_ALWAYS);
    };
    const bool language=chinese;Finally restore{[&]{chinese=language;}};
    for(bool zh:{false,true})for(bool night:{false,true}){
        chinese=zh;wstring suffix=(zh?L"-zh":L"-en")+wstring(night?L"-dark":L"-light");
        Prompt conflict(Kind::Conflict,nullptr,L"TailNova",tr(L"网络服务冲突",L"Network service conflict"),ui::conflictWarning.get());
        conflict.dark=night;conflict.danger=true;vector<wstring> commands;
        conflict.copy=[&](HWND,const wstring& s){commands.push_back(s);};
        require(conflict.run([&](Prompt& p){
            save(p,L"conflict"+suffix);
            SendMessageW(p.button(copyStopId)->hwnd,BM_CLICK,0,0);
            require(commands==vector<wstring>{ui::stopOfficialCommand}&&!p.done&&p.feedback==ui::commandCopied.get());
            SendMessageW(p.button(copyStartId)->hwnd,BM_CLICK,0,0);
            require(commands==vector<wstring>{ui::stopOfficialCommand,ui::startCoreCommand}&&!p.done);
            save(p,L"conflict-copied"+suffix);
            MSG m{p.hwnd,WM_KEYDOWN,VK_ESCAPE};p.keyboard(m);
        })==IDOK);
        Prompt route(Kind::Route,nullptr,L"TailNova",tr(L"绕行规则",L"Bypass rules"),ui::bypassHelp.get());
        route.dark=night;route.bypass=true;route.routeValue=L"192.0.2.1";
        require(route.run([&](Prompt& p){
            save(p,L"route"+suffix);
            SetWindowTextW(p.edit,L"invalid.example");SendMessageW(p.button(IDOK)->hwnd,BM_CLICK,0,0);
            require(!p.error.empty()&&!p.done);save(p,L"route-invalid"+suffix);
            SetWindowTextW(p.edit,L"192.0.2.0/24");SetFocus(p.edit);
            MSG m{p.edit,WM_KEYDOWN,VK_RETURN};p.keyboard(m);
        })==IDOK&&route.routeValue==L"192.0.2.0/24");
        Prompt cancel(Kind::Route,nullptr,L"TailNova",tr(L"发布子网路由",L"Advertise subnet routes"),ui::routeHelp.get());
        cancel.dark=night;cancel.routeValue=L"192.0.2.0/24";
        require(cancel.run([&](Prompt& p){SetWindowTextW(p.edit,L"10.0.0.0/8");MSG m{p.edit,WM_KEYDOWN,VK_ESCAPE};p.keyboard(m);})==IDCANCEL);
        require(cancel.routeValue==L"192.0.2.0/24");
        Prompt confirm(Kind::Confirm,nullptr,L"TailNova",tr(L"确认操作",L"Confirm action"),
            tr(L"继续更新内置核心？",L"Continue updating the bundled core?"));confirm.dark=night;
        require(confirm.run([&](Prompt& p){
            save(p,L"confirm"+suffix);
            SetFocus(p.button(IDNO)->hwnd);MSG m{p.button(IDNO)->hwnd,WM_KEYDOWN,VK_RETURN};p.keyboard(m);
        })==IDNO);
        Prompt accept(Kind::Confirm,nullptr,L"TailNova",tr(L"确认操作",L"Confirm action"),tr(L"继续？",L"Continue?"));accept.dark=night;
        require(accept.run([&](Prompt& p){SendMessageW(p.button(IDYES)->hwnd,BM_CLICK,0,0);})==IDYES);
        Prompt notice(Kind::Notice,nullptr,L"TailNova",tr(L"操作未完成",L"Operation did not complete"),
            tr(L"请检查当前用户权限，然后重试。",L"Check the current user permissions, then try again."));notice.dark=night;notice.danger=true;
        require(notice.run([&](Prompt& p){save(p,L"notice"+suffix);SendMessageW(p.button(IDOK)->hwnd,BM_CLICK,0,0);})==IDOK);
    }
    wstring text;for(int i=0;i<300;++i)text+=L"Long diagnostic line, retained in the scrollable content.\n";
    Prompt failedNotice(Kind::Notice,nullptr,L"TailNova",L"Notice",L"Display failure fixture");
    bool threw=false;
    try{failedNotice.run([](Prompt& p){p.failed=true;p.finish(IDOK);});}
    catch(const Error&){threw=true;}
    require(threw);
    Prompt longMessage(Kind::Notice,nullptr,L"TailNova",L"Notice",text);
    require(longMessage.run([&](Prompt& p){
        require(p.maxScroll()>0);p.scrollTo(p.maxScroll());require(p.scroll>0&&IsWindowVisible(p.button(IDOK)->hwnd));
        MSG m{p.hwnd,WM_KEYDOWN,VK_ESCAPE};p.keyboard(m);
    })==IDOK);
}
