#include "ui_dialogs.hpp"
#include "ui_internal.hpp"
#include "problem_import.hpp"
#include "editor_notebook.hpp"
#include "problem.hpp"
#include <windowsx.h>
#include <commdlg.h>
#include <commctrl.h>
#include <richedit.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <memory>
#include <dwmapi.h>
#include <algorithm>
#include <filesystem>
#include <stdexcept>

namespace ljui {

static void layoutNotebook(HWND hwnd,Form& form) {
    RECT area{};
    GetClientRect(hwnd,&area);
    int width=MulDiv(area.right,96,form.dpi), height=MulDiv(area.bottom,96,form.dpi);
    place(form.a,24,62,width-52,height-138);
    place(GetDlgItem(hwnd,InsertNotebookCode),24,height-52,142,34);
    place(GetDlgItem(hwnd,DeleteNotebookCode),174,height-52,142,34);
    place(form.error,326,height-48,width-544,26);
    place(GetDlgItem(hwnd,IDCANCEL),width-212,height-52,90,34);
    place(GetDlgItem(hwnd,IDOK),width-112,height-52,90,34);
    InvalidateRect(hwnd,nullptr,FALSE);
}

LRESULT CALLBACK formProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* form = reinterpret_cast<Form*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        return DefWindowProcW(hwnd,msg,wp,lp);
    }
    if (!form) return DefWindowProcW(hwnd,msg,wp,lp);
    if (msg==WM_ERASEBKGND) {
        RECT area{};
        GetClientRect(hwnd,&area);
        FillRect((HDC)wp,&area,backgroundBrush);
        return 1;
    }
    if (form && form->notebookEditor) {
        if (msg==WM_GETMINMAXINFO) {
            RECT frame{0,0,pixels(570,form->dpi),pixels(300,form->dpi)};
            AdjustWindowRectExForDpi(&frame,GetWindowLongW(hwnd,GWL_STYLE),FALSE,
                                     GetWindowLongW(hwnd,GWL_EXSTYLE),form->dpi);
            reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize={frame.right-frame.left,frame.bottom-frame.top};
            return 0;
        }
        if (msg==WM_SIZE && form->notebook && wp!=SIZE_MINIMIZED) {
            layoutNotebook(hwnd,*form);
            return 0;
        }
        if (msg==WM_DPICHANGED) {
            form->dpi=HIWORD(wp);
            for (HWND child=GetWindow(hwnd,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))
                if (child!=form->a) setFont(child,FontRole::Normal);
            suggestedBounds(hwnd,lp);
            if (form->notebook) layoutNotebook(hwnd,*form);
            return 0;
        }
    }
    bool naming=form && form->validateFirst;
    if (msg == WM_DPICHANGED && form) {
        UINT dpi = HIWORD(wp);
        for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            RECT r{};
            GetWindowRect(child, &r);
            MapWindowPoints(nullptr, hwnd, (POINT*)&r, 2);
            MoveWindow(child, MulDiv(r.left,dpi,form->dpi), MulDiv(r.top,dpi,form->dpi),
                       MulDiv(r.right-r.left,dpi,form->dpi), MulDiv(r.bottom-r.top,dpi,form->dpi), TRUE);
            FontRole role=child==form->heading ? FontRole::LibraryHeading :
                          form->readOnly && child==form->a ? FontRole::GuideText :
                          form->multiline && (child==form->a || child==form->b) ? FontRole::Code : FontRole::Normal;
            SendMessageW(child,WM_SETFONT,(WPARAM)fontAt(dpi,role),TRUE);
            if (GetDlgCtrlID(child)==VersionRows)
                SendMessageW(child,LB_SETITEMHEIGHT,0,pixels(52,dpi));
        }
        form->dpi = dpi;
        suggestedBounds(hwnd, lp);
        return 0;
    }
    if (msg==WM_CTLCOLORSTATIC && form && (form->multiline || !form->confirmation.empty())) {
        SetTextColor((HDC)wp,palette().ink);
        SetBkColor((HDC)wp,palette().background);
        return (LRESULT)backgroundBrush;
    }
    if (msg==WM_CTLCOLORSTATIC && form && (HWND)lp==form->error) {
        SetTextColor((HDC)wp,errorInk());
        SetBkColor((HDC)wp,palette().background);
        return (LRESULT)backgroundBrush;
    }
    if (naming && msg==WM_CTLCOLORSTATIC) {
        SetTextColor((HDC)wp,palette().heading);
        SetBkColor((HDC)wp,palette().background);
        return (LRESULT)backgroundBrush;
    }
    if (naming && msg==WM_CTLCOLOREDIT && (HWND)lp==form->a) {
        SetTextColor((HDC)wp,palette().ink);
        SetBkColor((HDC)wp,palette().paper);
        return (LRESULT)paperBrush;
    }
    if (naming && msg==WM_COMMAND && (HWND)lp==form->a &&
        (HIWORD(wp)==EN_SETFOCUS || HIWORD(wp)==EN_KILLFOCUS)) {
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
    }
    if (naming && msg==WM_PAINT) {
        paintBufferedClient(hwnd,[&](HDC dc) {
            RECT area{};
            GetClientRect(hwnd,&area);
            FillRect(dc,&area,backgroundBrush);
            if (!form->a) return;
            RECT box{};
            GetWindowRect(form->a,&box);
            MapWindowPoints(nullptr,hwnd,(POINT*)&box,2);
            InflateRect(&box,pixels(12,form->dpi),pixels(8,form->dpi));
            auto pen=CreatePen(PS_SOLID,pixels(1,form->dpi),GetFocus()==form->a ? palette().primary : palette().border);
            auto oldPen=SelectObject(dc,pen);
            auto oldBrush=SelectObject(dc,paperBrush);
            drawRoundRect(dc,box.left,box.top,box.right,box.bottom,pixels(18,form->dpi),0);
            SelectObject(dc,oldBrush);
            SelectObject(dc,oldPen);
            DeleteObject(pen);
        });
        return 0;
    }
    if (form && (form->readOnly || form->notebookEditor) && msg==WM_PAINT) {
        paintBufferedClient(hwnd,[&](HDC dc) {
            RECT area{};
            GetClientRect(hwnd,&area);
            FillRect(dc,&area,backgroundBrush);
            auto pen=SelectObject(dc,GetStockObject(NULL_PEN));
            auto brush=SelectObject(dc,paperBrush);
            int inset=pixels(16,form->dpi);
            RECT panel{inset,inset,area.right-inset,area.bottom-pixels(64,form->dpi)};
            if (form->notebookEditor) {
                auto font=SelectObject(dc,fontAt(form->dpi,FontRole::LibraryTab));
                SIZE name{};
                GetTextExtentPoint32W(dc,form->notebookTitle.c_str(),(int)form->notebookTitle.size(),&name);
                int tabRight=std::clamp((int)panel.left+(int)name.cx+pixels(32,form->dpi),
                                        (int)panel.left+pixels(80,form->dpi),(int)panel.right-pixels(48,form->dpi));
                panel.top=pixels(48,form->dpi);
                drawTabbedPanel(dc,panel,inset,tabRight,form->dpi);
                RECT title{panel.left+pixels(16,form->dpi),inset,tabRight-pixels(12,form->dpi),panel.top};
                SetBkMode(dc,TRANSPARENT);
                SetTextColor(dc,palette().heading);
                DrawTextW(dc,form->notebookTitle.c_str(),-1,&title,
                          DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
                SelectObject(dc,font);
            } else {
                drawRoundRect(dc,panel.left,panel.top,panel.right,panel.bottom,pixels(18,form->dpi),0);
            }
            if (form->emptyHistory || (form->versionList && SendMessageW(form->a,LB_GETCOUNT,0,0)==0)) {
                auto font=SelectObject(dc,fontAt(form->dpi,FontRole::Normal));
                SetBkMode(dc,TRANSPARENT);
                SetTextColor(dc,palette().muted);
                const wchar_t* label=form->emptyHistory ? form->first.c_str() :
                    (englishUi() ? L"No saved versions" : L"暂无历史版本");
                DrawTextW(dc,label,-1,&panel,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
                SelectObject(dc,font);
            }
            SelectObject(dc,brush);
            SelectObject(dc,pen);
        });
        return 0;
    }
    if (msg==WM_PAINT && form && form->multiline) {
        PAINTSTRUCT ps{};
        HDC dc=BeginPaint(hwnd,&ps);
        FillRect(dc,&ps.rcPaint,backgroundBrush);
        auto pen=CreatePen(PS_SOLID,pixels(1,form->dpi),palette().border);
        auto oldPen=SelectObject(dc,pen);
        auto oldBrush=SelectObject(dc,GetStockObject(DC_BRUSH));
        for (auto field : {form->a,form->b}) {
            if (!field) continue;
            RECT box{};
            GetWindowRect(field,&box);
            MapWindowPoints(nullptr,hwnd,(POINT*)&box,2);
            InflateRect(&box,pixels(8,form->dpi),pixels(6,form->dpi));
            SetDCBrushColor(dc,palette().paper);
            drawRoundRect(dc,box.left,box.top,box.right,box.bottom,pixels(14,form->dpi),pixels(14,form->dpi));
            if (field==form->b && form->optional && !form->checked) {
                auto font=SelectObject(dc,fontAt(form->dpi,FontRole::Normal));
                SetBkMode(dc,TRANSPARENT);
                SetTextColor(dc,palette().muted);
                DrawTextW(dc,englishUi() ? L"Not enabled" : L"未开启",-1,&box,
                          DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
                SelectObject(dc,font);
            }
        }
        SelectObject(dc,oldBrush);
        SelectObject(dc,oldPen);
        DeleteObject(pen);
        EndPaint(hwnd,&ps);
        return 0;
    }
    if (msg==VersionHover) return SendMessageW(GetWindow(hwnd,GW_OWNER),msg,wp,lp);
    if (msg==WM_ACTIVATE && LOWORD(wp)==WA_INACTIVE && form->versionList && form->a)
        SendMessageW(GetWindow(hwnd,GW_OWNER),VersionHover,reinterpret_cast<WPARAM>(form->a),0);
    if (form->versionList && (msg==DeleteVersionRow || msg==LoadVersionRow)) {
        int index=(int)lp;
        if (form->versionAction && form->versionAction(hwnd,index,msg==LoadVersionRow)) {
            if (msg==LoadVersionRow) form->closed=true;
            else if (SendMessageW(form->a,LB_DELETESTRING,index,0)==0) {
                show(form->a,false);
                InvalidateRect(hwnd,nullptr,FALSE);
            }
        }
        return 0;
    }
    if (msg==WM_MEASUREITEM && form->versionList) {
        reinterpret_cast<MEASUREITEMSTRUCT*>(lp)->itemHeight=pixels(52,form->dpi);
        return TRUE;
    }
    if (msg == WM_DRAWITEM) { drawItem(*reinterpret_cast<DRAWITEMSTRUCT*>(lp)); return TRUE; }
    if (msg==WM_COMMAND && form->closed) return 0;
    if (msg==WM_NOTIFY && form->notebook) {
        auto* header=reinterpret_cast<const NMHDR*>(lp);
        if (header->hwndFrom==form->a && header->code==EN_SELCHANGE) {
            InvalidateRect(form->a,nullptr,FALSE);
        }
    }
    if (msg==WM_COMMAND && form->notebook) {
        if (LOWORD(wp)==InsertNotebookCode) {
            form->notebook->insertCodeLine();
            return 0;
        }
        if (LOWORD(wp)==DeleteNotebookCode) {
            form->notebook->deleteCodeLine();
            return 0;
        }
        if ((HWND)lp==form->a && HIWORD(wp)==EN_CHANGE) {
            form->notebook->changed();
            return 0;
        }
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(wp) == IDCANCEL)) { form->closed = true; return 0; }
    if (msg==WM_COMMAND && !form->confirmation.empty() &&
        LOWORD(wp)==(form->confirmationAction ? IDOK : ConfirmRemoval)) {
        form->accepted=form->closed=true;
        return 0;
    }
    if (msg==WM_COMMAND && HIWORD(wp)==EN_CHANGE && (HWND)lp==form->a &&
        form->error && GetWindowTextLengthW(form->error)) {
        auto first=getText(form->a);
        const auto* error=form->validateFirst ? form->validateFirst(first) : nullptr;
        put(form->error,error ? error : L"");
        return 0;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == IDOK && form->a) {
        if (form->readOnly) {
            form->closed=true;
            return 0;
        }
        auto first=form->notebook ? form->notebook->contents() : getText(form->a);
        if (form->notebook) form->notebookLayout=form->notebook->codeLayout();
        const wchar_t* error=form->validateFirst ? form->validateFirst(first) : nullptr;
        if (!error && form->saveFirst) error=form->saveFirst(first);
        if (error) {
            put(form->error,error);
            SetFocus(form->a);
            return 0;
        }
        form->first=std::move(first);
        if (form->b) form->second = getText(form->b);
        
        form->accepted = form->closed = true;
        return 0;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == 99) {
        form->checked = !form->checked;
        if (form->checked) SetPropW(form->check,L"LJOn",(HANDLE)1);
        else RemovePropW(form->check,L"LJOn");
        show(form->b,form->checked);
        InvalidateRect(hwnd,nullptr,FALSE);
        InvalidateRect(form->check,nullptr,FALSE);
        EnableWindow(form->b, form->checked);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
bool ask(HWND owner, const wchar_t* caption, Form& form) {
    RECT rect{};
    GetWindowRect(owner, &rect);
    const bool confirming=!form.confirmation.empty();
    const bool naming=bool(form.validateFirst);
    const bool reading=form.readOnly;
    const int width=form.notebookEditor ? 760 : form.versionList ? 620 : form.submissionHistory ? 760 : reading ? 620 : naming ? 420 : 560;
    const int height=form.notebookEditor ? 540 : form.versionList ? 440 : form.submissionHistory ? 480 : reading ? 330 : naming ? 182 : confirming ? 245 : form.multiline ? 470 : form.secondLabel ? 212 : 158;
    const DWORD style=WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN|
                      (form.notebookEditor ? WS_THICKFRAME|WS_MAXIMIZEBOX : 0);
    constexpr DWORD exStyle=WS_EX_DLGMODALFRAME;
    form.dpi = GetDpiForWindow(owner);
    int pw = pixels(width,form.dpi), ph = pixels(height,form.dpi);
    if (naming || reading || form.notebookEditor) {
        RECT frame{0,0,pw,ph};
        AdjustWindowRectExForDpi(&frame,style,FALSE,exStyle,form.dpi);
        pw=frame.right-frame.left;
        ph=frame.bottom-frame.top;
    }
    HWND hwnd = CreateWindowExW(exStyle,L"LJForm",L"",style,(rect.left + rect.right - pw) / 2,
        (rect.top + rect.bottom - ph) / 2, pw, ph, owner, nullptr, instance, &form);
    if (!hwnd) throw std::runtime_error("Cannot create dialog");
    NotebookEditor notebook;
    try {
        if (form.notebookEditor) {
            form.a=edit(hwnd,NotebookText,false);
            themeScrollBars(form.a);
            control(hwnd,L"BUTTON",englishUi() ? L"Insert code line" : L"插入代码行",
                    WS_TABSTOP,InsertNotebookCode);
            control(hwnd,L"BUTTON",englishUi() ? L"Delete code line" : L"删除代码行",
                    WS_TABSTOP,DeleteNotebookCode);
            form.error=control(hwnd,L"STATIC",L"",SS_LEFTNOWORDWRAP|SS_NOPREFIX);
            NotebookEditor::setText(form.a,form.first,form.notebookPoints);
            SendMessageW(form.a,EM_EMPTYUNDOBUFFER,0,0);
            notebook.attach(form.a,form.notebookLayout,form.notebookPython,
                            form.notebookPoints);
            form.notebook=&notebook;
        } else if (form.versionList) {
            form.a=control(hwnd,L"LISTBOX",L"",WS_TABSTOP|WS_VSCROLL|LBS_OWNERDRAWFIXED|
                           LBS_HASSTRINGS|LBS_NOINTEGRALHEIGHT,VersionRows);
            SetWindowSubclass(form.a,listActions,1,0);
            themeScrollBars(form.a);
            place(form.a,28,27,width-56,height-102);
            if (form.versionNames.empty()) show(form.a,false);
            for (const auto& entry:form.versionNames)
                SendMessageW(form.a,LB_ADDSTRING,0,(LPARAM)entry.c_str());
        } else if (reading) {
            form.a=edit(hwnd,UsageGuideText,false);
            themeScrollBars(form.a);
            setFont(form.a,FontRole::GuideText);
            place(form.a,28,27,width-56,height-102);
            put(form.a,form.first);
            PARAFORMAT paragraph{};
            paragraph.cbSize=sizeof(paragraph);
            paragraph.dwMask=PFM_STARTINDENT|PFM_OFFSET;
            paragraph.dxStartIndent=2*GuideFontTwips;
            if (HDC dc=GetDC(form.a)) {
                auto old=SelectObject(dc,fontAt(form.dpi,FontRole::GuideText));
                SIZE fullWidth{};
                if (GetTextExtentPoint32W(dc,L"\u3000\u3000",2,&fullWidth))
                    paragraph.dxStartIndent=MulDiv(fullWidth.cx,1440,form.dpi);
                SelectObject(dc,old);
                ReleaseDC(form.a,dc);
            }
            paragraph.dxOffset=-paragraph.dxStartIndent;
            if (form.submissionHistory) {
                paragraph.dxStartIndent=paragraph.dxOffset=0;
                paragraph.dwMask|=PFM_TABSTOPS;
                paragraph.cTabCount=2;
                paragraph.rgxTabs[0]=3450;
                paragraph.rgxTabs[1]=5050;

            }
            CHARFORMATW textFormat{};
            textFormat.cbSize=sizeof(textFormat);
            textFormat.dwMask=CFM_SIZE|CFM_COLOR;
            textFormat.yHeight=GuideFontTwips;
            textFormat.crTextColor=form.emptyHistory ? palette().muted : palette().ink;
            SendMessageW(form.a,EM_SETCHARFORMAT,SCF_ALL,(LPARAM)&textFormat);
            SendMessageW(form.a,EM_SETSEL,0,-1);
            SendMessageW(form.a,EM_SETPARAFORMAT,0,(LPARAM)&paragraph);
            SendMessageW(form.a,EM_SETSEL,0,0);
            SendMessageW(form.a,EM_SETREADONLY,TRUE,0);
            if (form.emptyHistory) show(form.a,false);
        } else if (confirming) {
            auto heading=control(hwnd,L"STATIC",caption,SS_LEFT|SS_NOPREFIX);
            setFont(heading,FontRole::Heading);
            place(heading,20,15,510,34);
            place(control(hwnd,L"STATIC",form.confirmation.c_str(),SS_LEFT|SS_NOPREFIX),20,58,510,100);
        } else if (naming) {
            form.heading=control(hwnd,L"STATIC",form.firstLabel,SS_LEFT|SS_NOPREFIX);
            setFont(form.heading,FontRole::LibraryHeading);
            place(form.heading,22,17,width-44,30);
            form.a=control(hwnd,L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL);
            place(form.a,34,61,width-68,24);
            put(form.a,form.first);
            form.error=control(hwnd,L"STATIC",L"",SS_LEFTNOWORDWRAP|SS_NOPREFIX);
            place(form.error,24,99,width-48,23);
        } else {
            place(control(hwnd, L"STATIC", form.firstLabel, 0), 18, 14, 500, 23);
            form.a = form.multiline ? edit(hwnd, 0, false) : control(hwnd, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, 0, WS_EX_CLIENTEDGE);
            if (form.multiline) {
                place(form.a,26,48,492,126);
                setFont(form.a,FontRole::Code);
            } else place(form.a,18,40,508,28);
            put(form.a, form.first);
            if (form.secondLabel) {
                int y = form.multiline ? 200 : 76;
                if (form.optional) {
                    place(control(hwnd,L"STATIC",form.secondLabel,0),18,y,395,25);
                    form.check=control(hwnd,L"BUTTON",uiText(L"比较预期输出"),WS_TABSTOP,99);
                    place(form.check,484,y,42,22);
                } else place(control(hwnd, L"STATIC", form.secondLabel, 0), 18, y, 500, 23);
                form.b = form.multiline ? edit(hwnd, 0, false) : control(hwnd, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, 0, WS_EX_CLIENTEDGE);
                if (form.multiline) {
                    place(form.b,26,y+38,492,121);
                    setFont(form.b,FontRole::Code);
                    SendMessageW(form.b,EM_SETBKGNDCOLOR,0,palette().paper);
                } else place(form.b,18,y+26,508,28);
                put(form.b, form.second);
                if (form.optional) {
                    EnableWindow(form.b,FALSE);
                    if (form.multiline) show(form.b,false);
                }
            }
        }
        HWND cancel=reading ? nullptr : control(hwnd,L"BUTTON",uiText(L"取消"),WS_TABSTOP,IDCANCEL);
        const wchar_t* action=reading ? uiText(L"关闭") : confirming ? (form.confirmationAction ? form.confirmationAction : uiText(L"删除")) :
                              form.notebookEditor ? (englishUi() ? L"Save" : L"保存") : form.multiline ? uiText(L"运行") : uiText(L"确定");
        auto accept=control(hwnd,L"BUTTON",action,WS_TABSTOP|BS_DEFPUSHBUTTON,
                            confirming && !form.confirmationAction ? ConfirmRemoval : IDOK);
        if (naming || reading || form.notebookEditor) {
            if (form.notebookEditor) layoutNotebook(hwnd,form);
            else {
                if (cancel) place(cancel,width-212,height-52,90,34);
                place(accept,width-112,height-52,90,34);
            }
            DWM_WINDOW_CORNER_PREFERENCE corner=DWMWCP_ROUND;
            DwmSetWindowAttribute(hwnd,DWMWA_WINDOW_CORNER_PREFERENCE,&corner,sizeof(corner));
        } else {
            place(cancel,334,height-78,90,32);
            place(accept,436,height-78,90,32);
        }
        EnableWindow(owner, FALSE);
        applyTitleBar(hwnd);
        ShowWindow(hwnd, SW_SHOW);
        SetFocus(confirming ? cancel : IsWindowVisible(form.a) ? form.a : accept);
        MSG message{};
        while (!form.closed) {
            int result = GetMessageW(&message, nullptr, 0, 0);
            if (result <= 0) {
                if (!result) PostQuitMessage((int)message.wParam);
                break;
            }
            if ((confirming || reading) && message.message==WM_KEYDOWN && message.wParam==VK_ESCAPE) {
                form.closed=true;
            } else if (confirming && message.message==WM_KEYDOWN && message.wParam==VK_RETURN) {
                SendMessageW(GetFocus()==accept ? accept : cancel,BM_CLICK,0,0);
            } else if (form.notebook && !form.notebook->isComposing() && message.hwnd==form.a &&
                       message.message==WM_KEYDOWN && message.wParam==VK_RETURN) {
                DispatchMessageW(&message);
            } else if (!IsDialogMessageW(hwnd, &message)) { TranslateMessage(&message); DispatchMessageW(&message); }
        }
    } catch (...) {
        form.notebook=nullptr;
        EnableWindow(owner, TRUE);
        DestroyWindow(hwnd);
        throw;
    }
    form.notebook=nullptr;
    EnableWindow(owner, TRUE);
    DestroyWindow(hwnd);
    SetActiveWindow(owner);
    return form.accepted;
}
bool confirmRemoval(HWND owner,const wchar_t* caption,const std::wstring& prompt) {
    return confirmAction(owner,caption,prompt,nullptr);
}
bool confirmAction(HWND owner,const wchar_t* caption,const std::wstring& prompt,const wchar_t* action) {
    Form form{};
    form.confirmation=prompt;
    form.confirmationAction=action;
    return ask(owner,caption,form);
}

namespace {
std::wstring browseImportFolder(HWND owner) {
    auto failed=[] {
        return std::runtime_error(englishUi() ? "Unable to open the folder picker" : "无法打开文件夹浏览器");
    };
    if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE))) throw failed();
    struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
    auto release=[](auto* object) { object->Release(); };
    IFileOpenDialog* raw=nullptr;
    if (FAILED(CoCreateInstance(__uuidof(FileOpenDialog),nullptr,CLSCTX_INPROC_SERVER,
                                __uuidof(IFileOpenDialog),reinterpret_cast<void**>(&raw)))) throw failed();
    std::unique_ptr<IFileOpenDialog,decltype(release)> picker(raw,release);
    DWORD flags=0;
    if (FAILED(picker->GetOptions(&flags)) ||
        FAILED(picker->SetOptions(flags|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST))) throw failed();
    picker->SetTitle(englishUi() ? L"Select collection folder" : L"选择题集文件夹");
    auto result=picker->Show(owner);
    if (result==HRESULT_FROM_WIN32(ERROR_CANCELLED)) return {};
    if (FAILED(result)) throw failed();
    IShellItem* rawItem=nullptr;
    if (FAILED(picker->GetResult(&rawItem))) throw failed();
    std::unique_ptr<IShellItem,decltype(release)> item(rawItem,release);
    PWSTR rawPath=nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&rawPath))) throw failed();
    std::unique_ptr<wchar_t,decltype(&CoTaskMemFree)> path(rawPath,CoTaskMemFree);
    return path.get();
}

struct ImportDialog {
    const std::function<void(const std::wstring&)>& importPath;
    bool folder;
    HWND browse{}, cancel{};
    bool closed=false, imported=false;
    std::wstring failure{};

    void report(HWND hwnd,std::wstring message) {
        if (folder) {
            failure=std::move(message);
            InvalidateRect(hwnd,nullptr,TRUE);
        } else MessageBoxW(hwnd,message.c_str(),uiText(L"导入失败"),MB_OK|MB_ICONERROR);
    }
    void accept(HWND hwnd,const std::wstring& path) {
        try {
            if (!folder && !isProblemFile(path))
                throw std::runtime_error(englishUi() ? "Select a ZIP or JSON problem file" : "请选择 ZIP 或 JSON 题目文件");
            importPath(path);
            imported=closed=true;
        } catch (const std::exception& error) {
            report(hwnd,display(error.what()));
        }
    }
};
constexpr int BrowseProblem=1;
}

LRESULT CALLBACK importProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    auto* dialog=reinterpret_cast<ImportDialog*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (msg==WM_NCCREATE) {
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,(LONG_PTR)reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        return DefWindowProcW(hwnd,msg,wp,lp);
    }
    if (!dialog) return DefWindowProcW(hwnd,msg,wp,lp);
    switch (msg) {
        case WM_ERASEBKGND: {
            RECT area{};
            GetClientRect(hwnd,&area);
            FillRect((HDC)wp,&area,backgroundBrush);
            return 1;
        }
        case WM_DROPFILES: {
            auto drop=reinterpret_cast<HDROP>(wp);
            wchar_t path[32768]{};
            UINT count=DragQueryFileW(drop,0xffffffff,nullptr,0);
            UINT length=count==1 ? DragQueryFileW(drop,0,nullptr,0) : 0;
            if (length && length<std::size(path)) DragQueryFileW(drop,0,path,std::size(path));
            DragFinish(drop);
            if (path[0]) dialog->accept(hwnd,path);
            else if (dialog->folder) dialog->report(hwnd,englishUi() ? L"Drop one collection folder at a time" : L"请一次拖入一个题集文件夹");
            else MessageBoxW(hwnd,uiText(L"请一次拖入一个题目文件"),uiText(L"导入题目"),MB_OK|MB_ICONINFORMATION);
            return 0;
        }
        case WM_COMMAND:
            if (LOWORD(wp)==IDCANCEL) { dialog->closed=true; return 0; }
            if (LOWORD(wp)==BrowseProblem) {
                if (dialog->folder) {
                    try {
                        auto path=browseImportFolder(hwnd);
                        if (!path.empty()) dialog->accept(hwnd,path);
                    } catch (const std::exception& error) {
                        dialog->report(hwnd,display(error.what()));
                    }
                    return 0;
                }
                wchar_t path[32768]{};
                OPENFILENAMEW picker{};
                picker.lStructSize=sizeof(picker);
                picker.hwndOwner=hwnd;
                picker.lpstrFilter=englishUi() ? L"LJ problems (*.zip;*.json)\0*.zip;*.json\0" : L"LJ 题目 (*.zip;*.json)\0*.zip;*.json\0";
                picker.lpstrFile=path;
                picker.nMaxFile=std::size(path);
                picker.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
                if (GetOpenFileNameW(&picker)) dialog->accept(hwnd,path);
                else if (CommDlgExtendedError())
                    MessageBoxW(hwnd,uiText(L"无法打开文件浏览器"),uiText(L"导入失败"),MB_OK|MB_ICONERROR);
                return 0;
            }
            break;
        case WM_CLOSE: dialog->closed=true; return 0;
        case WM_DRAWITEM: drawItem(*reinterpret_cast<DRAWITEMSTRUCT*>(lp)); return TRUE;
        case WM_DPICHANGED: suggestedBounds(hwnd,lp); return 0;
        case WM_SIZE:
            if (dialog && dialog->browse && dialog->cancel) {
                RECT area{};
                GetClientRect(hwnd,&area);
                UINT dpi=GetDpiForWindow(hwnd);
                int width=MulDiv(area.right,96,dpi), height=MulDiv(area.bottom,96,dpi);
                place(dialog->cancel,width-216,height-55,82,34);
                place(dialog->browse,width-124,height-55,104,34);
                InvalidateRect(hwnd,nullptr,TRUE);
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc=BeginPaint(hwnd,&ps);
            UINT dpi=GetDpiForWindow(hwnd);
            RECT zone{};
            GetClientRect(hwnd,&zone);
            zone.left=zone.top=pixels(20,dpi);
            zone.right-=pixels(20,dpi);
            zone.bottom-=pixels(72,dpi);
            int saved=SaveDC(dc);
            auto pen=CreatePen(PS_SOLID,pixels(1,dpi),palette().border);
            SelectObject(dc,pen);
            SelectObject(dc,paperBrush);
            drawRoundRect(dc,zone.left,zone.top,zone.right,zone.bottom,pixels(20,dpi),0);
            SelectObject(dc,fontAt(dpi,FontRole::Heading));
            SetBkMode(dc,TRANSPARENT);
            SetTextColor(dc,palette().muted);
            RECT heading=zone;
            if (!dialog->failure.empty()) heading.bottom=(zone.top+zone.bottom)/2;
            const wchar_t* prompt=dialog->folder ?
                (englishUi() ? L"Drop a collection folder here" : L"将题集文件夹拖到这里") : uiText(L"将题目文件拖到这里");
            DrawTextW(dc,prompt,-1,&heading,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX);
            if (!dialog->failure.empty()) {
                RECT error{zone.left+pixels(14,dpi),heading.bottom,zone.right-pixels(14,dpi),zone.bottom-pixels(10,dpi)};
                SelectObject(dc,fontAt(dpi,FontRole::Normal));
                SetTextColor(dc,errorInk());
                DrawTextW(dc,dialog->failure.c_str(),-1,&error,DT_CENTER|DT_WORDBREAK|DT_EDITCONTROL|DT_NOPREFIX);
            }
            RestoreDC(dc,saved);
            DeleteObject(pen);
            EndPaint(hwnd,&ps);
            return 0;
        }
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
static bool askImport(HWND owner,const std::function<void(const std::wstring&)>& importPath,bool folder) {
    ImportDialog dialog{importPath,folder};
    RECT bounds{};
    GetWindowRect(owner,&bounds);
    UINT dpi=GetDpiForWindow(owner);
    int width=pixels(500,dpi), height=pixels(270,dpi);
    HWND hwnd=CreateWindowExW(WS_EX_ACCEPTFILES|WS_EX_DLGMODALFRAME,L"LJImport",L"",
        WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,(bounds.left+bounds.right-width)/2,
        (bounds.top+bounds.bottom-height)/2,width,height,owner,nullptr,instance,&dialog);
    if (!hwnd) throw std::runtime_error("Cannot create import dialog");
    try {
        dialog.cancel=control(hwnd,L"BUTTON",uiText(L"取消"),WS_TABSTOP,IDCANCEL);
        const wchar_t* browse=folder ? (englishUi() ? L"Browse" : L"浏览文件夹") : uiText(L"浏览文件");
        dialog.browse=control(hwnd,L"BUTTON",browse,WS_TABSTOP,BrowseProblem);
        SendMessageW(hwnd,WM_SIZE,0,0);
        applyTitleBar(hwnd);
        EnableWindow(owner,FALSE);
        ShowWindow(hwnd,SW_SHOW);
        SetFocus(dialog.browse);
        MSG message{};
        while (!dialog.closed) {
            int result=GetMessageW(&message,nullptr,0,0);
            if (result<=0) {
                if (!result) PostQuitMessage((int)message.wParam);
                break;
            }
            if (!IsDialogMessageW(hwnd,&message)) { TranslateMessage(&message); DispatchMessageW(&message); }
        }
    } catch (...) {
        EnableWindow(owner,TRUE);
        DestroyWindow(hwnd);
        throw;
    }
    EnableWindow(owner,TRUE);
    DestroyWindow(hwnd);
    SetActiveWindow(owner);
    return dialog.imported;
}
bool askProblemImport(HWND owner,const std::function<void(const std::wstring&)>& importFile) {
    return askImport(owner,importFile,false);
}
bool askCollectionImport(HWND owner,const std::function<void(const std::wstring&)>& importFolder) {
    return askImport(owner,importFolder,true);
}

} // namespace ljui
