#pragma once
#include <windowsx.h>

struct Panel final:IPlugView {
    COUNT(Panel)
    Clean& fx;
    HWND win=nullptr;
    static constexpr int W=728,H=452;
    static constexpr int sliderIDs[3]={Reduce,Profile,Protect};
    static constexpr COLORREF red=RGB(239,72,75),white=RGB(239,239,239);
    static constexpr COLORREF muted=RGB(181,181,181),surface=RGB(30,30,30);
    static constexpr COLORREF amber=RGB(255,153,121),bg=RGB(20,20,20);
    static constexpr RECT buttons[Count]={
        {},{},{24,252,159,288},{623,17,704,49},{},
        {169,252,296,288},{306,252,404,288},{416,252,552,288},{562,252,704,288}
    };
    int drag=-1;
    float db=0;
    Curve lines[2]{};
    Panel(Clean& f):fx(f){fx.addRef();}
    ~Panel(){removed();fx.release();}
    tresult PLUGIN_API queryInterface(const TUID iid,void** out)override{
        if(!out)return kInvalidArgument;
        *out=nullptr;
        MATCH(IPlugView);else if(!memcmp(iid,FUnknown_iid,16))*out=this;
        if(!*out)return kNoInterface;
        addRef();return kResultOk;
    }
    void change(int id,float value){
        auto host=fx.handler;
        if(host&&drag<0)host->beginEdit(id);
        fx.setParamNormalized(id,value);
        if(host){
            host->performEdit(id,value);
            if(drag<0)host->endEdit(id);
            if(id==Live)host->restartComponent(kLatencyChanged);
        }
    }
    void finishDrag(){
        if(drag>=0&&fx.handler)fx.handler->endEdit(drag);
        drag=-1;
    }
    void slide(int x){
        int col=drag==Reduce?0:drag==Profile?1:2;
        change(drag,clamp((x-40-col*230)/188.f,0.f,1.f));
    }
    void click(int x,int y,bool reset){
        for(int id=0;id<Count;id++){
            if(!PtInRect(&buttons[id],POINT{x,y}))continue;
            change(id,fx.dsp.enabled(id)?0:1);
            return;
        }
        if(y<345||y>383||x<24||x>=704)return;
        int col=(x-24)/230;
        int id=sliderIDs[col];
        if(reset){change(id,defaults[id]);return;}
        drag=id;
        if(fx.handler)fx.handler->beginEdit(id);
        SetCapture(win);
        slide(x);
    }
    void draw(HDC dc){
        auto& dsp=fx.dsp;
        SetBkMode(dc,TRANSPARENT);
        auto box=[&](int x,int y,int w,int h,COLORREF color,int radius=0){
            auto brush=CreateSolidBrush(color);
            auto old=SelectObject(dc,brush);
            auto pen=SelectObject(dc,GetStockObject(NULL_PEN));
            RoundRect(dc,x,y,x+w+1,y+h+1,radius,radius);
            SelectObject(dc,pen);SelectObject(dc,old);DeleteObject(brush);
        };
        auto label=[&](int x,int y,const char* text,COLORREF color,int height=15,int weight=500,int align=TA_LEFT){
            auto font=CreateFontA(-height,0,0,0,weight,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,"Segoe UI");
            auto old=SelectObject(dc,font);
            SetTextColor(dc,color);SetTextAlign(dc,align|TA_TOP);
            TextOutA(dc,x,y,text,int(strlen(text)));
            SelectObject(dc,old);DeleteObject(font);
        };
        box(0,0,W,H,bg);
        auto card=[&](int x,int y,int width,int height){
            box(x,y,width,height,RGB(54,54,54),10);
            box(x+1,y+1,width-2,height-2,surface,9);
        };
        // Draw the ear from two open cubic paths at four times display resolution.
        auto logoDC=CreateCompatibleDC(dc);
        auto bmp=CreateCompatibleBitmap(dc,144,160);
        auto previous=SelectObject(logoDC,bmp);
        RECT bounds={0,0,144,160};
        auto backdrop=CreateSolidBrush(bg);
        FillRect(logoDC,&bounds,backdrop);DeleteObject(backdrop);
        auto stroke=CreatePen(PS_SOLID,11,red);
        auto saved=SelectObject(logoDC,stroke);
        POINT outer[]={{20,67},{14,0},{126,-6},{125,61},{124,94},{94,91},{88,122},{82,156},{40,157},{36,124}};
        POINT inner[]={{47,63},{46,29},{97,29},{97,61},{97,80},{74,79},{70,99},{66,116},{49,110},{49,96}};
        PolyBezier(logoDC,outer,10);PolyBezier(logoDC,inner,10);
        SelectObject(logoDC,saved);DeleteObject(stroke);
        int mode=SetStretchBltMode(dc,HALFTONE);
        SetBrushOrgEx(dc,0,0,nullptr);
        StretchBlt(dc,24,13,34,38,logoDC,0,0,144,160,SRCCOPY);
        SetStretchBltMode(dc,mode);
        SelectObject(logoDC,previous);DeleteObject(bmp);DeleteDC(logoDC);
        label(66,16,"MShush",white,22,650);
        label(160,26,"1.0",muted,12);
        char text[96];
        float rate=dsp.sampleRate;
        int size=dsp.latency();
        snprintf(text,sizeof text,"%.1f kHz    /    %.1f ms",rate/1000,1000*size/rate);
        label(605,22,text,muted,15,500,TA_RIGHT);
        card(24,64,528,171);
        box(35,100,506,125,RGB(23,23,23),5);
        label(42,76,"Spectrum",white,13,500);
        box(421,84,15,2,muted);box(480,84,15,2,red);
        label(442,76,"Input",muted,13);
        label(501,76,"Clean",white,13);
        for(int y=105;y<=201;y+=24)box(42,y,488,1,RGB(41,41,41));
        int width=488;
        auto freqX=[&](float hz){return 42+int(width*log(hz/50)/log(400.f));};
        for(int hz:{100,500,1000,5000,10000}){
            int x=freqX(hz);
            box(x,105,1,96,RGB(41,41,41));
            if(hz>=1000)snprintf(text,sizeof text,"%dk",hz/1000);
            else snprintf(text,sizeof text,"%d",hz);
            label(x,207,text,muted,12,500,TA_CENTER);
        }
        for(int line=0;line<2;line++){
            POINT path[K+2];
            int count=0;
            for(int i=0;i<=size/2;i++){
                float hz=i*rate/size;
                float p=line?dsp.residual[i].load():dsp.meter[i].load();
                float v=clamp((10*log10(1e-14f+4*p/(size*size))+105)/100,0.f,1.f);
                float& sm=lines[line][i];
                sm+=(v-sm)*(v>sm?.85f:.27f);
                if(hz>20000)break;
                path[count++]={freqX(max(50.f,hz)),201-int(96*sm)};
            }
            if(line&&count>1){
                path[count]={path[count-1].x,201};
                path[count+1]={path[0].x,201};
                auto fill=CreateSolidBrush(RGB(58,33,34));
                auto brush=SelectObject(dc,fill);
                auto prior=SelectObject(dc,GetStockObject(NULL_PEN));
                Polygon(dc,path,count+2);
                SelectObject(dc,prior);SelectObject(dc,brush);DeleteObject(fill);
            }
            auto pen=CreatePen(PS_SOLID,1,line?red:muted);
            auto old=SelectObject(dc,pen);Polyline(dc,path,count);
            SelectObject(dc,old);DeleteObject(pen);
        }
        card(562,64,142,171);
        label(633,76,"Reduction",muted,13,650,TA_CENTER);
        float target=dsp.enabled(Bypass)?0.f:dsp.reduction.load();
        db+=(target-db)*.4f;
        snprintf(text,sizeof text,"%.1f dB",db);
        label(633,101,text,white,24,650,TA_CENTER);
        for(int i=0;i<18;i++)box(581+i*6,143,4,28,i<db*1.5f?red:RGB(56,56,56),3);
        if(dsp.detected>0)snprintf(text,sizeof text,"%.0f Hz hum",dsp.detected.load());
        else strcpy(text,"No hum lock");
        label(633,191,text,muted,14,500,TA_CENTER);
        const char* names[]={"","",dsp.enabled(Learn)?"Cancel":"Learn room","Bypass","","Auto Learn","Freeze","Noise only","Low latency"};
        for(int id:{Learn,AutoLearn,Freeze,Listen,Live,Bypass}){
            RECT r=buttons[id];
            bool on=dsp.enabled(id);
            if(id==AutoLearn && dsp.enabled(Freeze))on=false;
            COLORREF color=(id==Listen||id==Bypass)?amber:red;
            box(r.left,r.top,r.right-r.left,r.bottom-r.top,(on||id==Learn)?color:RGB(57,57,57),9);
            if(id!=Learn){
                box(r.left+1,r.top+1,r.right-r.left-2,r.bottom-r.top-2,on?RGB(49,32,32):RGB(25,25,25),8);
                if(on)box(r.left+12,r.bottom-2,r.right-r.left-24,2,color);
            }
            label((r.left+r.right)/2,r.top+(id==Bypass?6:8),names[id],white,14,600,TA_CENTER);
        }
        const char* sliders[]={"Reduce","Profile","Protect"};
        for(int i=0;i<3;i++){
            int x=24+230*i;
            int id=sliderIDs[i];
            float v=dsp.param[id];
            card(x,304,220,84);
            label(x+16,317,sliders[i],white,16,600);
            double value=fx.normalizedParamToPlain(id,v);
            snprintf(text,sizeof text,id==Protect?"%.0f%%":id==Profile?"%+.1f dB":"%.1f dB",value);
            label(x+204,318,text,white,15,550,TA_RIGHT);
            box(x+16,360,188,4,RGB(70,70,70),4);
            int travel=int(188*v);
            if(travel)box(x+16,360,travel,4,red,4);
            box(x+9+travel,355,14,14,white,14);
        }
        const char* states[]={"Click Learn room, then keep quiet for two seconds.","Learning room tone. Stay quiet for two seconds.",
            "Profile ready","No signal. Check the input and retry.","Too much activity. Try a quieter section.",
            "Cleaning and updating the room profile.","Cleaning with the current profile.",
            "Cleaning with a fixed profile.","Learning canceled"};
        int state=dsp.activity;
        const char* message=states[state];
        if(dsp.enabled(Bypass))message="Bypassed";
        else if(dsp.enabled(Listen))message="Listening to removed sound. Switch off Noise only to hear the clean signal.";
        else if(dsp.enabled(Learn)&&state!=Measuring)message="Waiting for audio. Play your room clip or enable the mic.";
        else if(dsp.enabled(Freeze)&&state!=Measuring&&state!=Waiting)message="Frozen. Automatic updates are paused.";
        box(24,401,680,1,RGB(53,53,53));
        box(26,415,8,8,dsp.enabled(Listen)?amber:red,8);
        label(45,409,message,muted,15);
        if(state==Measuring)box(24,441,int(6.8f*dsp.progress.load()),3,red);
    }
    static LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR obj){
        auto& p=*reinterpret_cast<Panel*>(obj);
        switch(msg){
            case WM_ERASEBKGND:return 1;
            case WM_PAINT:{
                PAINTSTRUCT ps;
                HDC dc=BeginPaint(w,&ps),buffer=CreateCompatibleDC(dc);
                HBITMAP bitmap=CreateCompatibleBitmap(dc,W,H);
                auto old=SelectObject(buffer,bitmap);
                p.draw(buffer);
                BitBlt(dc,0,0,W,H,buffer,0,0,SRCCOPY);
                SelectObject(buffer,old);DeleteObject(bitmap);DeleteDC(buffer);
                EndPaint(w,&ps);return 0;
            }
            case WM_TIMER:if(wp==1){InvalidateRect(w,nullptr,FALSE);return 0;}break;
            case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:
                p.click(GET_X_LPARAM(lp),GET_Y_LPARAM(lp),msg==WM_LBUTTONDBLCLK);return 0;
            case WM_MOUSEMOVE:if(p.drag>=0)p.slide(GET_X_LPARAM(lp));return 0;
            case WM_LBUTTONUP:if(GetCapture()==w)ReleaseCapture();p.finishDrag();return 0;
            case WM_CAPTURECHANGED:p.finishDrag();return 0;
            case WM_NCDESTROY:RemoveWindowSubclass(w,proc,1);p.win=nullptr;break;
        }
        return DefSubclassProc(w,msg,wp,lp);
    }
    tresult PLUGIN_API isPlatformTypeSupported(FIDString t)override{return t&&!strcmp(t,"HWND")?kResultOk:kResultFalse;}
    tresult PLUGIN_API attached(void* parent,FIDString type)override{
        if(!parent||win||isPlatformTypeSupported(type)!=kResultOk)return kResultFalse;
        win=CreateWindowExA(0,"STATIC","",WS_CHILD|SS_NOTIFY,0,0,W,H,(HWND)parent,nullptr,nullptr,nullptr);
        if(!win||!SetWindowSubclass(win,proc,1,DWORD_PTR(this))){removed();return kResultFalse;}
        SetTimer(win,1,40,nullptr);ShowWindow(win,SW_SHOWNA);return kResultOk;
    }
    tresult PLUGIN_API removed()override{
        if(win){KillTimer(win,1);DestroyWindow(win);win=nullptr;}
        return kResultOk;
    }
    tresult PLUGIN_API onWheel(float)override{return kResultFalse;}
    tresult PLUGIN_API onKeyDown(Steinberg::char16,int16,int16)override{return kResultFalse;}
    tresult PLUGIN_API onKeyUp(Steinberg::char16,int16,int16)override{return kResultFalse;}
    tresult PLUGIN_API getSize(ViewRect* r)override{
        if(!r)return kInvalidArgument;
        *r=ViewRect(0,0,W,H);return kResultOk;
    }
    tresult PLUGIN_API onSize(ViewRect*)override{return kResultOk;}
    tresult PLUGIN_API onFocus(TBool)override{return kResultOk;}
    tresult PLUGIN_API setFrame(IPlugFrame*)override{return kResultOk;}
    tresult PLUGIN_API canResize()override{return kResultFalse;}
    tresult PLUGIN_API checkSizeConstraint(ViewRect* r)override{return getSize(r);}
};


