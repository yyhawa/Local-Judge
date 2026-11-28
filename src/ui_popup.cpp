#include "ui.hpp"
#include <algorithm>
#include <commctrl.h>
#include <memory>
#include <windowsx.h>

namespace ljui {
namespace {
constexpr wchar_t PopupProperty[]=L"LJPopupMenu";

struct Popup {
    HWND anchor;
    std::vector<PopupItem> items;
    std::function<void(int)> select;
    int rowHeight, padding;
    int hot=-1;
    bool closing=false;
};

LRESULT CALLBACK anchorProc(HWND anchor,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
    const auto menu=reinterpret_cast<HWND>(data);
    if (msg==WM_GETDLGCODE) return DefSubclassProc(anchor,msg,wp,lp)|DLGC_WANTALLKEYS;
    if (msg==WM_KEYDOWN) return SendMessageW(menu,msg,wp,lp);
    if (msg==WM_CHAR || msg==WM_SYSCHAR) return 0;
    if (msg==WM_KILLFOCUS || msg==WM_NCDESTROY || msg==WM_CANCELMODE || msg==WM_WINDOWPOSCHANGING ||
        (!wp && (msg==WM_SHOWWINDOW || msg==WM_ENABLE)))
        SendMessageW(menu,WM_CANCELMODE,0,0);
    return DefSubclassProc(anchor,msg,wp,lp);
}

void paintMenu(HWND menu,const Popup& popup) {
    paintBufferedClient(menu,[&](HDC dc) {
        const int saved=SaveDC(dc);
        RECT client{};
        GetClientRect(menu,&client);
        const UINT dpi=GetDpiForWindow(menu);
        const COLORREF background=isDarkTheme() ? blend(palette().panel,palette().ink,17) : palette().button;
        SelectObject(dc,GetStockObject(DC_BRUSH));
        SelectObject(dc,GetStockObject(NULL_PEN));
        SetDCBrushColor(dc,background);
        FillRect(dc,&client,(HBRUSH)GetStockObject(DC_BRUSH));
        SelectObject(dc,fontAt(dpi,FontRole::Normal));
        SetBkMode(dc,TRANSPARENT);
        for (int i=0;i<(int)popup.items.size();++i) {
            const auto& item=popup.items[i];
            const int top=popup.padding+i*popup.rowHeight;
            RECT row{popup.padding,top,client.right-popup.padding,top+popup.rowHeight};
            if (item.enabled && (i==popup.hot || item.checked)) {
                SetDCBrushColor(dc,blend(background,palette().selected,i==popup.hot ? 80 : 43));
                drawRoundRect(dc,row.left,row.top,row.right,row.bottom,popup.padding*2,0);
            }
            row.left+=popup.padding+pixels(4,dpi);
            SetTextColor(dc,item.enabled ? palette().ink : palette().muted);
            RECT label=row;
            if (item.checked) label.right-=pixels(24,dpi);
            DrawTextW(dc,item.label,-1,&label,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
            if (item.checked) {
                row.right-=popup.padding;
                DrawTextW(dc,L"\u2713",1,&row,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
            }
        }
        RestoreDC(dc,saved);
    });
}

LRESULT CALLBACK menuProc(HWND menu,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
    auto& popup=*reinterpret_cast<Popup*>(data);
    if (msg==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg==WM_ERASEBKGND) return 1;
    if (msg==WM_NCDESTROY) {
        RemoveWindowSubclass(menu,menuProc,1);
        RemoveWindowSubclass(popup.anchor,anchorProc,1);
        HWND owner=GetWindow(menu,GW_OWNER);
        if (GetPropW(owner,PopupProperty)==menu) RemovePropW(owner,PopupProperty);
        delete &popup;
        return DefSubclassProc(menu,msg,wp,lp);
    }
    if (msg==WM_DESTROY) popup.closing=true;
    auto close=[&](int index) {
        if (popup.closing) return;
        popup.closing=true;
        const int id=index>=0 ? popup.items[index].id : 0;
        auto select=std::move(popup.select);
        HWND anchor=popup.anchor;
        if (GetCapture()==menu) ReleaseCapture();
        DestroyWindow(menu);
        if (index>=0 && IsWindow(anchor)) select(id);
    };
    if (msg==WM_CANCELMODE || (msg==WM_CAPTURECHANGED && reinterpret_cast<HWND>(lp)!=menu)) {
        close(-1);
        return 0;
    }
    if (msg==WM_PAINT) {
        paintMenu(menu,popup);
        return 0;
    }
    const int count=(int)popup.items.size();
    auto hover=[&](int index) {
        if (popup.hot==index) return;
        popup.hot=index;
        InvalidateRect(menu,nullptr,FALSE);
    };
    if (msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP || msg==WM_LBUTTONDOWN ||
        msg==WM_RBUTTONDOWN || msg==WM_MBUTTONDOWN) {
        RECT client{};
        GetClientRect(menu,&client);
        InflateRect(&client,-popup.padding,-popup.padding);
        const POINT point{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        const int hit=PtInRect(&client,point) ? (point.y-client.top)/popup.rowHeight : -1;
        if (msg==WM_LBUTTONUP && hit>=0 && popup.items[hit].enabled) close(hit);
        else if ((msg==WM_LBUTTONDOWN && hit<0) || msg==WM_RBUTTONDOWN || msg==WM_MBUTTONDOWN) close(-1);
        else if (msg==WM_MOUSEMOVE) hover(hit);
        return 0;
    }
    if (msg==WM_KEYDOWN) {
        if (wp==VK_ESCAPE || wp==VK_TAB) close(-1);
        else if (wp==VK_RETURN || wp==VK_SPACE) {
            if (popup.hot>=0 && popup.items[popup.hot].enabled) close(popup.hot);
        } else if (wp==VK_UP || wp==VK_DOWN) {
            const int step=wp==VK_UP ? -1 : 1;
            int item=popup.hot<0 ? (step<0 ? 0 : count-1) : popup.hot;
            for (int i=0;i<count;++i) {
                item=(item+step+count)%count;
                if (popup.items[item].enabled) { hover(item); break; }
            }
        }
        return 0;
    }
    return DefSubclassProc(menu,msg,wp,lp);
}
} // namespace

void showPopupMenu(HWND anchor,const RECT& screenAnchor,std::vector<PopupItem> items,
                   std::function<void(int)> select,bool aboveRight) {
    if (items.empty() || !IsWindowVisible(anchor) || !IsWindowEnabled(anchor)) return;
    HWND owner=GetAncestor(anchor,GA_ROOT);
    if (auto current=reinterpret_cast<HWND>(GetPropW(owner,PopupProperty)))
        SendMessageW(current,WM_CANCELMODE,0,0);
    const UINT dpi=GetDpiForWindow(anchor);
    const int row=pixels(30,dpi), pad=pixels(6,dpi);
    const int width=pixels(156,dpi), height=(int)items.size()*row+2*pad;
    MONITORINFO monitor{};
    monitor.cbSize=sizeof(monitor);
    if (!GetMonitorInfoW(MonitorFromRect(&screenAnchor,MONITOR_DEFAULTTONEAREST),&monitor)) return;
    const auto& work=monitor.rcWork;
    const int x=std::max((int)work.left,std::min(aboveRight ? (int)screenAnchor.right-width : (int)screenAnchor.left,
                                              (int)work.right-width));
    const int above=screenAnchor.top-height;
    const int below=screenAnchor.bottom;
    const bool fitsAbove=above>=work.top;
    const int y=std::max((int)work.top,(fitsAbove && (aboveRight || below+height>work.bottom)) ? above :
                                     std::min(below,(int)work.bottom-height));
    auto popup=std::make_unique<Popup>(Popup{anchor,std::move(items),std::move(select),row,pad});
    HWND menu=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"STATIC",L"",WS_POPUP,
                             x,y,width,height,owner,nullptr,instance,nullptr);
    if (!menu) return;
    if (!SetWindowSubclass(menu,menuProc,1,reinterpret_cast<DWORD_PTR>(popup.get()))) {
        DestroyWindow(menu);
        return;
    }
    popup.release();
    if (!SetPropW(owner,PopupProperty,menu) ||
        !SetWindowSubclass(anchor,anchorProc,1,reinterpret_cast<DWORD_PTR>(menu))) {
        DestroyWindow(menu);
        return;
    }
    auto region=CreateRoundRectRgn(0,0,width+1,height+1,pad*3,pad*3);
    if (region && !SetWindowRgn(menu,region,FALSE)) DeleteObject(region);
    ShowWindow(menu,SW_SHOWNOACTIVATE);
    SetCapture(menu);
    if (GetCapture()!=menu) DestroyWindow(menu);
}
} // namespace ljui
