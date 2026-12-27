// SPDX-License-Identifier: BSD-3-Clause
    struct Detail {Rect area;wstring value;};
    vector<Detail> details;
    wstring tipText;
    void detail(Rect area,const wstring& value){
        if(refreshTip&&!value.empty()&&area.bottom>scroll&&area.top<scroll+viewport)details.push_back({area,value});
    }
    void updateTip(int x,int y){
        if(!refreshTip)return;
        float a=x*96.f/dpi-origin,b=y*96.f/dpi-bar+scroll-pageOffset;
        const Detail* active=nullptr;
        if(y*96.f/dpi>=bar)for(auto& item:details){
            auto r=item.area;
            if(a>=r.left&&a<r.right&&b>=r.top&&b<r.bottom){active=&item;break;}
        }
        if(active?tipText==active->value:tipText.empty())return;
        SendMessageW(refreshTip,TTM_POP,0,0);
        tipText=active?active->value:L"";
        TOOLINFOW tip{sizeof tip};tip.hwnd=hwnd;tip.uId=1;
        if(active){
            auto r=active->area;
            auto px=[&](float v){return LONG(std::round(v*dpi/96));};
            float top=bar-scroll+pageOffset;
            tip.rect={px(origin+r.left),px(std::max(float(bar),top+r.top)),px(origin+r.right),px(top+r.bottom)};
        }
        SendMessageW(refreshTip,TTM_NEWTOOLRECTW,0,reinterpret_cast<LPARAM>(&tip));
    }
    void controls(){
        bar=ui::toolbarHeight;
        rail=CreateWindowW(L"SCROLLBAR",tr(L"滚动",L"Scroll"),WS_CHILD|SBS_VERT,0,0,1,1,hwnd,(HMENU)(INT_PTR)79,GetModuleHandleW(nullptr),nullptr);
        if(rail)SetWindowSubclass(rail,railProc,1,(DWORD_PTR)this);
        for(int i=0;i<ui::pageCount;++i)tabs[i]=CreateWindowW(L"BUTTON",ui::sections[i].get(),
            WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,0,0,1,1,hwnd,(HMENU)(INT_PTR)(80+i),GetModuleHandleW(nullptr),nullptr);
        refreshButton=CreateWindowW(L"BUTTON",ui::refreshAll.get(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
            0,0,1,1,hwnd,(HMENU)(INT_PTR)refreshId,GetModuleHandleW(nullptr),nullptr);
        progressButton=CreateWindowW(L"BUTTON",ui::progressLabel.get(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
            0,0,1,1,hwnd,(HMENU)(INT_PTR)progressId,GetModuleHandleW(nullptr),nullptr);
        sidebarToggle=CreateWindowW(L"BUTTON",ui::sidebarToggle.get(),WS_CHILD|WS_TABSTOP|BS_OWNERDRAW,
            0,0,1,1,hwnd,(HMENU)(INT_PTR)sidebarId,GetModuleHandleW(nullptr),nullptr);
        require(refreshButton&&progressButton&&sidebarToggle);
        for(auto button:{progressButton,refreshButton})
            require(SetWindowSubclass(button,actionProc,1,reinterpret_cast<DWORD_PTR>(this)));
        refreshTip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,
            CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,hwnd,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(refreshTip){
            SendMessageW(refreshTip,TTM_SETMAXTIPWIDTH,0,MulDiv(440,dpi,96));
            TOOLINFOW tip{sizeof tip};tip.uFlags=TTF_SUBCLASS;tip.hwnd=hwnd;
            tip.uId=1;tip.lpszText=LPSTR_TEXTCALLBACKW;
            SendMessageW(refreshTip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip));
            tip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
            tip.uId=reinterpret_cast<UINT_PTR>(sidebarToggle);tip.lpszText=const_cast<wchar_t*>(ui::sidebarToggle.get());
            SendMessageW(refreshTip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip));
            tip.uId=reinterpret_cast<UINT_PTR>(refreshButton);tip.lpszText=const_cast<wchar_t*>(ui::refreshAll.get());
            SendMessageW(refreshTip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip));
            tip.uId=reinterpret_cast<UINT_PTR>(progressButton);tip.lpszText=const_cast<wchar_t*>(ui::progressLabel.get());
            SendMessageW(refreshTip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip));
            for(int i=0;i<ui::pageCount;++i){tip.uId=reinterpret_cast<UINT_PTR>(tabs[i]);
                tip.lpszText=const_cast<wchar_t*>(ui::sections[i].get());SendMessageW(refreshTip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip));}
        }
        clip=CreateWindowExW(WS_EX_CONTROLPARENT,L"STATIC",L"",WS_CHILD|WS_CLIPCHILDREN,0,0,1,1,hwnd,nullptr,GetModuleHandleW(nullptr),nullptr);
    }
    void draw(HDC h,RECT r) {
        c=palette(dark);
        hits.clear();details.clear();
        begin(h,r,float(dpi));
        dc->Clear(D2D1::ColorF(c.bg));
        auto bounds=frameBounds(r.right-r.left);
        const float dip=96.f/dpi;
        const float width=bounds.usablePx*dip,height=(r.bottom-r.top)*dip;
        side=bounds.navDip;
        float pageWidth=bounds.columnWidthPx*dip;
        origin=bounds.navPx*dip;
        pad=compact?ui::compactInset:ui::inset;
        right=pageWidth-pad;
        showRowIcons=(r.right-r.left)*dip>=ui::rowIconMinWidth;
        labelX=pad+(showRowIcons?(compact?48:54):10);
        // Native share controls are separate HWNDs. Only translate the Direct2D pages.
        const float entering=page==ui::Page::Shares?1.f:amount(80+int(page),true);
        pageOffset=std::round(6*(1-entering)/dip)*dip;
        dc->SetTransform(D2D1::Matrix3x2F::Translation(origin,float(bar-scroll)+pageOffset));
        if(page==ui::Page::Home)home();
        else if(page==ui::Page::Network||page==ui::Page::Settings)ui::section(*this,ui::groups(page),compact);
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        if(entering<1){
            auto veil=paint(c.bg);
            veil->SetOpacity(.55f*(1-entering));
            dc->FillRectangle({origin,float(bar),origin+pageWidth,height},veil);
            veil->SetOpacity(1);
        }
        dc->FillRectangle({0,0,float(side),height},paint(c.sidebar));
        line(float(side)-.5f,0,float(side)-.5f,height,c.line);
        dc->FillRectangle({float(side),0,width,float(bar)},paint(c.bg));
        line(float(side),bar-.5f,width,bar-.5f,c.line);
        if(side>=ui::navWide-16){
            text(L"TailNova",{50,0,float(side)-6,float(bar)},c.ink,Heading);
            if(height>=290)text(ui::appVersion(),{14,height-28,float(side)-8,height-3},c.muted,Small);
        }
        const bool narrow=MulDiv(r.right-r.left,96,dpi)<ui::navCompactBelow;
        const float titleX=narrow?origin+pad:float(side)+56;
        text(ui::sections[(int)page].get(),{titleX,0,width-(narrow?90:250),float(bar)},blend(c.muted,c.ink,amount(80+int(page),true)),compact?Heading:Title);
        if(FAILED(dc->EndDraw())){dc.Reset();return;}
        int pixels=MulDiv(28,dpi,96);
        if(brandPixels!=pixels){
            if(brandIcon)DestroyIcon(brandIcon);
            brandPixels=pixels;
            brandIcon=static_cast<HICON>(LoadImageW(fixtureResources?fixtureResources:GetModuleHandleW(nullptr),
                 MAKEINTRESOURCEW(101),IMAGE_ICON,pixels,pixels,LR_DEFAULTCOLOR));
        }
        if(brandIcon)DrawIconEx(h,r.left+MulDiv(14,dpi,96),r.top+(MulDiv(bar,dpi,96)-pixels)/2,
            brandIcon,pixels,pixels,0,nullptr,DI_NORMAL);
    }
