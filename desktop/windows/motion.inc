// SPDX-License-Identifier: BSD-3-Clause
    static constexpr UINT_PTR motionTimer=48;
    Motion motion;
    ULONGLONG frameTime=0;
    bool timerArmed=false;
    void finishMotion(){
        if(timerArmed)KillTimer(hwnd,motionTimer);
        timerArmed=false;
        motion.clear();
    }
    float amount(int id,bool target)const{return motion.sample(id,target,frameTime);}
    void animate(int id,bool target){
        if(!visibleStatus()||!animationsEnabled()){
            finishMotion();return;
        }
        if(!timerArmed)timerArmed=SetTimer(hwnd,motionTimer,16,nullptr)!=0;
        if(!timerArmed)return;
        frameTime=GetTickCount64();
        motion.change(id,target,frameTime,id==sidebarId?180:id>=firstId?120:150);
    }
    void frame(){
        if(!timerArmed)return;
        frameTime=GetTickCount64();
        bool resizing=motion.active(sidebarId),navigation=motion.active(80+int(page));
        motion.advance(frameTime);
        if(resizing){
            RECT r{};GetClientRect(hwnd,&r);
            if(side!=sidebarWidth(MulDiv(r.right,96,dpi)))SendMessageW(hwnd,WM_SIZE,SIZE_RESTORED,0);
        }
        if(motion.empty())finishMotion();
        if(resizing||navigation)for(auto tab:tabs)InvalidateRect(tab,nullptr,FALSE);
        InvalidateRect(hwnd,nullptr,FALSE);
    }
