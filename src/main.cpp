#define WIN32_LEAN_AND_MEAN
#include "panel.h"
#include "selection.h"
#include "startup.h"
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <cstdio>

namespace mirra {
constexpr wchar_t MainClass[]=L"Mirra.Main.1";
constexpr wchar_t SelectClass[]=L"Mirra.Select.1";
constexpr UINT TrayEvent=WM_APP+10, RestoreRequest=WM_APP+11;
constexpr UINT Refresh=21, RetryTray=22;
enum Menu { OpenPanel=1, ChooseArea, XAxis, YAxis, ClearMirror, ExitProgram };
constexpr DWORD panelStyle=WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX;
constexpr DWORD panelEx=WS_EX_LAYERED | WS_EX_APPWINDOW;

struct App {
    HINSTANCE instance;
    HWND main=nullptr, selector=nullptr, previous=nullptr;
    Graphics graphics;
    Canvas panelCanvas{graphics}, selectCanvas{graphics};
    Shortcut key;
    Startup startup;
    Session session;
    Selection pick;
    Panel panel;
    HICON icon=nullptr, smallIcon=nullptr;
    UINT taskbarCreated=0;
    bool selecting=false, returnToPanel=false, trayAdded=false, tracking=false;
    bool inShutdown=false;
    float scale=1;
    POINT panelStart{};
    ULONGLONG launched=GetTickCount64();
    explicit App(HINSTANCE handle) : instance(handle) {}
    ~App() {
        if (smallIcon) DestroyIcon(smallIcon);
        if (icon) DestroyIcon(icon);
    }

    static LRESULT CALLBACK route(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
        App* self=reinterpret_cast<App*>(GetWindowLongPtrW(w,GWLP_USERDATA));
        if (msg==WM_NCCREATE) {
            self=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        if (self && w==self->main) return self->mainMessage(msg,wp,lp);
        if (self && w==self->selector) return self->selectionMessage(msg,wp,lp);
        return DefWindowProcW(w,msg,wp,lp);
    }
    bool initialize() {
        if (!graphics.init()) return false;
        icon=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(1),IMAGE_ICON,
                                          GetSystemMetrics(SM_CXICON),GetSystemMetrics(SM_CYICON),0));
        smallIcon=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(1),IMAGE_ICON,
                                    GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),0));
        WNDCLASSEXW wc{sizeof(wc)};
        wc.hInstance=instance;
        wc.hIcon=icon;
        wc.hIconSm=smallIcon;
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        wc.lpfnWndProc=route;
        wc.lpszClassName=MainClass;
        if (!RegisterClassExW(&wc)) return false;
        wc.lpszClassName=SelectClass;
        wc.hCursor=LoadCursorW(nullptr,IDC_CROSS);
        if (!RegisterClassExW(&wc)) return false;
        HMONITOR display=MonitorFromPoint(cursor(),MONITOR_DEFAULTTOPRIMARY);
        auto bounds=monitorRect(display,true);
        scale=panelScale(display);
        int w=int(std::round(windowWidth*scale)), h=int(std::round(windowHeight*scale));
        main=CreateWindowExW(panelEx,MainClass,L"Mirra",panelStyle,
            (bounds.left+bounds.right-w)/2,(bounds.top+bounds.bottom-h)/2,
            w,h,nullptr,nullptr,instance,this);
        if (!main) return false;
        selector=CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, SelectClass,
            L"Mirra · Выбор области",WS_POPUP,0,0,1,1,nullptr,nullptr,instance,this);
        if (!selector) return false;
        key.load(main);
        startup.locate();
        taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
        tray();
        return paintPanel();
    }

    void tray() {
        NOTIFYICONDATAW data{sizeof(data)};
        data.hWnd=main; data.uID=1;
        data.uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE|NIF_SHOWTIP;
        data.uCallbackMessage=TrayEvent;
        data.hIcon=smallIcon;
        std::wstring tip=L"Mirra";
        if (session.active()) tip+=L" · Отражение включено";
        if (key.id) tip+=L"  ("+keyName(key.value)+L")";
        wcsncpy_s(data.szTip,tip.c_str(),_TRUNCATE);
        if (trayAdded && Shell_NotifyIconW(NIM_MODIFY,&data)) return;
        trayAdded=Shell_NotifyIconW(NIM_ADD,&data);
        if (trayAdded) {
            data.uVersion=NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION,&data);
            KillTimer(main,RetryTray);
        } else SetTimer(main,RetryTray,2000,nullptr);
    }
    void deleteTray() {
        NOTIFYICONDATAW data{sizeof(data)};
        data.hWnd=main; data.uID=1;
        Shell_NotifyIconW(NIM_DELETE,&data);
        trayAdded=false;
    }
    void menu(POINT p) {
        if (selecting) return;
        HMENU popup=CreatePopupMenu();
        AppendMenuW(popup,MF_STRING,OpenPanel,L"Открыть Mirra");
        SetMenuDefaultItem(popup,OpenPanel,FALSE);
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        AppendMenuW(popup,MF_STRING,ChooseArea,session.active()?L"Выбрать заново":L"Выбрать область");
        if (session.active()) {
            unsigned a=session.flags();
            AppendMenuW(popup,MF_STRING|((a&Horizontal)?MF_CHECKED:0),XAxis,L"По горизонтали");
            AppendMenuW(popup,MF_STRING|((a&Vertical)?MF_CHECKED:0),YAxis,L"По вертикали");
            AppendMenuW(popup,MF_STRING,ClearMirror,L"Убрать отражение");
        }
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        AppendMenuW(popup,MF_STRING,ExitProgram,L"Выйти из Mirra");
        SetForegroundWindow(main);
        int id=TrackPopupMenuEx(popup,TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_NONOTIFY,
                                p.x,p.y,main,nullptr);
        DestroyMenu(popup);
        PostMessageW(main,WM_NULL,0,0);
        switch(id) {
            case OpenPanel: showPanel(); break;
            case ChooseArea: beginPick(); break;
            case XAxis: toggle(Horizontal); break;
            case YAxis: toggle(Vertical); break;
            case ClearMirror: stop(); break;
            case ExitProgram: DestroyWindow(main); break;
        }
    }
    float panelScale(HMONITOR display) const {
        RECT r=monitorRect(display,true);
        return std::min({monitorScale(display),float(r.right-r.left)/windowWidth,
                         float(r.bottom-r.top)/windowHeight});
    }
    void fitPanel(RECT suggested) {
        HMONITOR d=MonitorFromRect(&suggested,MONITOR_DEFAULTTONEAREST);
        scale=panelScale(d);
        RECT work=monitorRect(d,true);
        LONG w=std::lround(windowWidth*scale), h=std::lround(windowHeight*scale);
        SetWindowPos(main,nullptr,std::clamp(suggested.left,work.left,work.right-w),
                     std::clamp(suggested.top,work.top,work.bottom-h),w,h,SWP_NOZORDER|SWP_NOACTIVATE);
    }
    void arrangePanel() {
        bool above=session.active() && IsWindowVisible(main);
        SetWindowDisplayAffinity(main,above?ExcludeFromCapture:WDA_NONE);
        SetWindowPos(main,above?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,
                     SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    }
    bool paintPanel() {
        RECT r{};
        GetWindowRect(main,&r);
        if (!panelCanvas.allocate(int(std::round(windowWidth*scale)),int(std::round(windowHeight*scale))))
            return false;
        panel.active=session.active();
        panel.displayAxes=session.active()?session.flags():panel.preview;
        panel.bound=key.id!=0;
        panel.binding=key.value;
        panel.time=float((GetTickCount64()-launched)%86400000)/1000.f;
        panel.draw(panelCanvas,scale);
        return panelCanvas.finish() && panelCanvas.show(main,{r.left,r.top});
    }
    void refresh() {
        if (IsWindowVisible(main)) paintPanel();
    }
    void showPanel() {
        if (selecting) endPick(0,false);
        panel.autostart=startup.read()==Startup::On;
        RECT r{}; GetWindowRect(main,&r);
        fitPanel(r);
        paintPanel();
        ShowWindow(main,SW_SHOWNORMAL);
        arrangePanel();
        SetForegroundWindow(main);
        SetFocus(main);
        SetTimer(main,Refresh,42,nullptr);
    }
    void hidePanel() {
        panel.listening=false;
        panel.hovered=panel.pressed=panel.focused=Nothing;
        panel.alert.clear();
        if (GetCapture()==main) ReleaseCapture();
        KillTimer(main,Refresh);
        ShowWindow(main,SW_HIDE);
        arrangePanel();
    }
    void stop() {
        session.stop();
        panel.preview=0;
        arrangePanel();
        tray();
        refresh();
    }
    void toggle(unsigned axis) {
        if (session.active()) {
            unsigned next=session.flags() ^ axis;
            if (!next) { stop(); return; }
            session.change(next);
        } else panel.preview^=axis;
        refresh();
    }
    void warn(const wchar_t* message) {
        MessageBoxW(nullptr,message,L"Mirra",MB_OK|MB_ICONWARNING|MB_TOPMOST|MB_SETFOREGROUND);
    }
    bool paintPick() {
        RECT r=pick.desktop;
        if (!selectCanvas.allocate(r.right-r.left,r.bottom-r.top)) return false;
        pick.draw(selectCanvas,panel.preview?panel.preview:Horizontal);
        return selectCanvas.finish() && selectCanvas.show(selector,{r.left,r.top});
    }
    void beginPick() {
        if (selecting) return;
        if (session.active()) stop();
        previous=GetForegroundWindow();
        returnToPanel=IsWindowVisible(main)!=FALSE;
        if (returnToPanel) hidePanel();
        pick.init(cursor());
        selecting=true;
        if (!paintPick()) {
            endPick(0);
            warn(L"Не удалось показать рамку. Проверьте разрешение и масштаб монитора.");
            return;
        }
        SetWindowPos(selector,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW);
        SetForegroundWindow(selector);
        SetFocus(selector);
        SetCursor(LoadCursorW(nullptr,IDC_CROSS));
    }
    void endPick(unsigned axes,bool restore=true) {
        if (!selecting) return;
        selecting=false;
        if (GetCapture()==selector) ReleaseCapture();
        ShowWindow(selector,SW_HIDE);
        selectCanvas.reset();
        if (restore && !axes && returnToPanel) showPanel();
        else if (restore && previous!=main && previous!=selector && IsWindowVisible(previous))
            SetForegroundWindow(previous);
        if (axes) {
            DwmFlush();
            session.start(main,pick.display,pick.screen,pick.area,axes);
            tray();
        }
    }
    void hotkey() {
        if (panel.listening) {
            panel.listening=false;
            panel.alert.clear();
            refresh();
        } else if (selecting) endPick(0);
        else if (session.active()) stop();
        else beginPick();
    }
    POINT screenPosition(HWND w,LPARAM lp) const {
        POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ClientToScreen(w,&p);
        return p;
    }
    LRESULT selectionMessage(UINT msg,WPARAM wp,LPARAM lp) {
        if (!selecting) return DefWindowProcW(selector,msg,wp,lp);
        switch(msg) {
            case WM_PAINT: {
                PAINTSTRUCT ps{};
                BeginPaint(selector,&ps);
                bool ok=paintPick();
                EndPaint(selector,&ps);
                if (!ok) endPick(0);
                return 0;
            }
            case WM_SETCURSOR: {
                POINT p=cursor();
                auto kind=pick.hit(p)?IDC_HAND:
                    pick.fixed() && PtInRect(&pick.area,p)?IDC_SIZEALL:IDC_CROSS;
                SetCursor(LoadCursorW(nullptr,kind));
                return TRUE;
            }
            case WM_MOUSEMOVE:
                if (pick.move(screenPosition(selector,lp))) InvalidateRect(selector,nullptr,FALSE);
                return 0;
            case WM_LBUTTONDOWN:
                pick.down(screenPosition(selector,lp));
                SetCapture(selector);
                InvalidateRect(selector,nullptr,FALSE);
                return 0;
            case WM_LBUTTONUP: {
                Choice choice=pick.up(screenPosition(selector,lp));
                if (GetCapture()==selector) ReleaseCapture();
                if (choice==Cancel) endPick(0);
                else if (choice!=None) endPick(unsigned(choice));
                else InvalidateRect(selector,nullptr,FALSE);
                return 0;
            }
            case WM_ACTIVATEAPP:
                if (!wp) endPick(0,false);
                return 0;
            case WM_CAPTURECHANGED:
                if (pick.dragging() || pick.pressed) endPick(0);
                return 0;
            case WM_RBUTTONDOWN:
            case WM_CLOSE: endPick(0); return 0;
            case WM_KEYDOWN:
                if (wp==VK_ESCAPE) endPick(0);
                else if (pick.fixed()) {
                    if (wp==VK_RETURN) endPick(panel.preview?panel.preview:Horizontal);
                    else if (wp==VK_LEFT || wp==VK_RIGHT) endPick(Horizontal);
                    else if (wp==VK_UP || wp==VK_DOWN) endPick(Vertical);
                }
                return 0;
        }
        return DefWindowProcW(selector,msg,wp,lp);
    }

    void record(UINT vk) {
        panel.alert.clear();
        if (vk==VK_ESCAPE) panel.listening=false;
        else if (modifier(vk)) panel.provisionalMods=heldModifiers();
        else if (vk==VK_F12) panel.alert=L"F12 зарезервирована Windows. Выберите другую.";
        else if (key.bind(main,(heldModifiers()<<16)|vk)) {
            panel.listening=false;
            if (!key.save()) panel.alert=L"Клавиша действует до выхода из Mirra.";
            tray();
        } else panel.alert=L"Клавиша занята. Попробуйте другую или нажмите Esc.";
        refresh();
    }
    void activate(Control id) {
        panel.alert.clear();
        if (id!=Record) panel.listening=false;
        switch(id) {
            case FlipX: toggle(Horizontal); return;
            case FlipY: toggle(Vertical); return;
            case Record:
                panel.listening=!panel.listening;
                panel.provisionalMods=0;
                break;
            case AtLogin: {
                bool ok=startup.set(!panel.autostart);
                auto state=startup.read();
                panel.autostart=state==Startup::On;
                if (!ok) panel.alert=state==Startup::Conflict ?
                    L"В автозагрузке уже есть другой ярлык Mirra." :
                    L"Не удалось изменить ярлык в папке автозагрузки.";
                break;
            }
            case Minimize:
            case Close: hidePanel(); return;
            case Start:
                if (session.active()) stop();
                else beginPick();
                return;
            default: break;
        }
        refresh();
    }
    Control hit(POINT p) const {
        return controlAt({p.x/scale-margin,p.y/scale-margin});
    }
    LRESULT keyboard(WPARAM wp,LPARAM lp,UINT msg) {
        if (lp & (1LL<<30)) return 0;
        if (panel.listening) { record(UINT(wp)); return 0; }
        if (msg==WM_SYSKEYDOWN) return DefWindowProcW(main,msg,wp,lp);
        if (wp==VK_ESCAPE) { hidePanel(); return 0; }
        if (wp==VK_RETURN || wp==VK_SPACE) {
            activate(panel.focused?panel.focused:Start);
            return 0;
        }
        if (wp==VK_TAB) {
            int step=(GetKeyState(VK_SHIFT)&0x8000)?-1:1;
            int next=panel.focused+step;
            if (!panel.focused) next=step>0?FlipX:Close;
            if (next>Close) next=FlipX;
            if (next<FlipX) next=Close;
            panel.focused=Control(next);
            refresh();
        }
        return 0;
    }
    LRESULT mainMessage(UINT msg,WPARAM wp,LPARAM lp) {
        if (msg==taskbarCreated && taskbarCreated) {
            trayAdded=false;
            tray();
            return 0;
        }
        switch(msg) {
            case WM_NCHITTEST: {
                POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
                ScreenToClient(main,&p);
                if (hit(p)==Nothing && p.y/scale<margin+64) return HTCAPTION;
                return HTCLIENT;
            }
            case WM_SETCURSOR:
                if (LOWORD(lp)==HTCLIENT) {
                    POINT p=cursor();
                    ScreenToClient(main,&p);
                    Control id=hit(p);
                    SetCursor(LoadCursorW(nullptr,id==Artwork?IDC_SIZEALL:id?IDC_HAND:IDC_ARROW));
                    return TRUE;
                }
                break;
            case WM_MOUSEMOVE: {
                if (!tracking) {
                    TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,main,0};
                    TrackMouseEvent(&t);
                    tracking=true;
                }
                POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
                auto was=panel.hovered;
                auto last=panel.gesture;
                panel.hovered=hit(p);
                if (panel.pressed==Artwork) panel.gesture=swipe(panelStart,p,int(13*scale));
                if (was!=panel.hovered || last!=panel.gesture) refresh();
                return 0;
            }
            case WM_MOUSELEAVE:
                tracking=false;
                panel.hovered=Nothing;
                refresh();
                return 0;
            case WM_LBUTTONDOWN:
                panelStart={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
                panel.focused=Nothing;
                panel.pressed=panel.hovered=hit(panelStart);
                panel.gesture=0;
                panel.alert.clear();
                if (panel.pressed!=Record) panel.listening=false;
                if (panel.pressed) SetCapture(main);
                refresh();
                return 0;
            case WM_LBUTTONUP: {
                Control was=panel.pressed;
                panel.pressed=Nothing;
                POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
                if (GetCapture()==main) ReleaseCapture();
                if (was==Artwork) {
                    unsigned direction=swipe(panelStart,p,int(13*scale));
                    if (direction) toggle(direction);
                } else if (was && was==hit(p)) activate(was);
                refresh();
                return 0;
            }
            case WM_CAPTURECHANGED:
                panel.pressed=Nothing;
                return 0;
            case WM_KEYDOWN:
            case WM_SYSKEYDOWN: return keyboard(wp,lp,msg);
            case WM_SYSKEYUP:
            case WM_KEYUP:
                if (panel.listening) {
                    panel.provisionalMods=heldModifiers();
                    refresh();
                    return 0;
                }
                break;
            case WM_KILLFOCUS:
                panel.listening=false;
                panel.focused=Nothing;
                panel.alert.clear();
                return 0;
            case WM_SETFOCUS:
                panel.autostart=startup.read()==Startup::On;
                return 0;
            case WM_HOTKEY:
                if (key.id && wp==WPARAM(key.id)) hotkey();
                return 0;
            case WM_DPICHANGED:
                fitPanel(*reinterpret_cast<RECT*>(lp));
                refresh();
                return 0;
            case WM_DISPLAYCHANGE: {
                if (selecting) endPick(0);
                if (session.active()) stop();
                RECT r{}; GetWindowRect(main,&r); fitPanel(r);
                refresh();
                return 0;
            }
            case RestoreRequest: showPanel(); return 0;
            case TrayEvent:
                switch(LOWORD(lp)) {
                    case WM_CONTEXTMENU: {
                        POINT p{GET_X_LPARAM(wp),GET_Y_LPARAM(wp)};
                        if (p.x==-1 && p.y==-1) p=cursor();
                        menu(p); break;
                    }
                    case NIN_SELECT:
                    case NIN_KEYSELECT: showPanel(); break;
                }
                return 0;
            case ProjectionShown:
                if (session.current(wp)) arrangePanel();
                return 0;
            case ProjectionStopped:
                if (session.current(wp)) {
                    stop();
                    wchar_t buffer[512]{};
                    swprintf_s(buffer,L"Не удалось получить изображение монитора (0x%08X).\n"
                        L"Попробуйте оконный режим или закройте другие программы захвата экрана.",
                        unsigned(lp));
                    warn(buffer);
                }
                return 0;
            case WM_TIMER:
                if (wp==Refresh) refresh();
                if (wp==RetryTray) tray();
                return 0;
            case WM_SYSCOMMAND:
                if ((wp&0xfff0)==SC_MINIMIZE || (wp&0xfff0)==SC_CLOSE) {
                    hidePanel(); return 0;
                }
                if ((wp&0xfff0)==SC_MAXIMIZE) return 0;
                break;
            case WM_CLOSE: hidePanel(); return 0;
            case WM_QUERYENDSESSION: return TRUE;
            case WM_ENDSESSION:
                if (wp && !inShutdown) DestroyWindow(main);
                return 0;
            case WM_DESTROY:
                inShutdown=true;
                if (selecting) endPick(0,false);
                session.stop();
                key.release(main);
                deleteTray();
                if (selector) DestroyWindow(selector);
                PostQuitMessage(0);
                return 0;
        }
        return DefWindowProcW(main,msg,wp,lp);
    }
};

int run(HINSTANCE instance,bool trayMode) {
    App app(instance);
    if (!app.initialize()) {
        MessageBoxW(nullptr,L"Mirra не удалось открыть окно приложения.",L"Mirra",MB_ICONERROR);
        return 1;
    }
    if (!trayMode || !app.key.id) app.showPanel();
    MSG message{};
    while (GetMessageW(&message,nullptr,0,0)>0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return int(message.wParam);
}
}

#ifndef MIRRA_TEST_APP
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR commandLine,int) {
    using namespace mirra;
    const bool trayMode=commandLine && wcscmp(commandLine,Startup::argument)==0;
    HANDLE singleton=CreateMutexW(nullptr,FALSE,L"Local\\Mirra.Desktop.2FA0E7DB");
    if (singleton && GetLastError()==ERROR_ALREADY_EXISTS) {
        for (int i=0;i<20;i++) {
            HWND existing=FindWindowW(MainClass,nullptr);
            if (existing) {
                if (!trayMode) {
                    DWORD pid=0;
                    GetWindowThreadProcessId(existing,&pid);
                    AllowSetForegroundWindow(pid);
                    PostMessageW(existing,RestoreRequest,0,0);
                }
                CloseHandle(singleton);
                return 0;
            }
            Sleep(25);
        }
    }
    OSVERSIONINFOEXW os{sizeof(os)};
    os.dwMajorVersion=10; os.dwMinorVersion=0; os.dwBuildNumber=19041;
    DWORDLONG mask=0;
    VER_SET_CONDITION(mask,VER_MAJORVERSION,VER_GREATER_EQUAL);
    VER_SET_CONDITION(mask,VER_MINORVERSION,VER_GREATER_EQUAL);
    VER_SET_CONDITION(mask,VER_BUILDNUMBER,VER_GREATER_EQUAL);
    if (!VerifyVersionInfoW(&os,VER_MAJORVERSION|VER_MINORVERSION|VER_BUILDNUMBER,mask)) {
        MessageBoxW(nullptr,L"Для Mirra нужна Windows 10 версии 2004 или новее.",L"Mirra",MB_ICONINFORMATION);
        return 1;
    }
    HRESULT init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    int result=run(instance,trayMode);
    if (SUCCEEDED(init)) CoUninitialize();
    if (singleton) CloseHandle(singleton);
    return result;
}
#endif
