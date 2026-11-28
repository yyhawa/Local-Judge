#include "app.hpp"
#include "ui_dialogs.hpp"
#include <commdlg.h>
#include <richedit.h>
#include <shlobj.h>
#include <algorithm>

namespace lj {

namespace {
constexpr int SettingsHeadingTop=74;
constexpr int SettingsToolTop=116, SettingsToolHeight=78, SettingsToolStride=88;
constexpr int SettingsFontTop=SettingsToolTop+SettingsToolStride*(int)std::size(languages);
constexpr int SettingsDifficultyTop=SettingsFontTop+58;
constexpr int SettingsLanguageTop=SettingsDifficultyTop+58;
constexpr int SettingsFormatTop=SettingsLanguageTop+58, SettingsOptionHeight=46;
constexpr int SettingsGuideTop=SettingsFormatTop+58;
constexpr int SettingsFontWidth=250, SettingsCardGap=12;
struct ThemeChoice { const char* key; const wchar_t* label; };
constexpr ThemeChoice themeChoices[ThemeCount]={
    {"blue",L"浅蓝"}, {"green",L"浅绿"}, {"gray",L"灰白"}, {"dark",L"暗黑"}, {"midnight",L"蓝黑"}
};
}

void App::restoreTheme() {
    auto savedTheme=db.sql("SELECT value FROM settings WHERE key='theme'");
    for (int i=0;!savedTheme.empty() && i<ThemeCount;++i)
        if (savedTheme[0][0]==themeChoices[i].key && activeTheme()!=static_cast<Theme>(i)) {
            setUiTheme(static_cast<Theme>(i));
            break;
        }
}

void App::createSettingsControls() {
    HWND hwnd=window;
    auto button = [&](const wchar_t* text, int id) { return control(hwnd, L"BUTTON", text, WS_TABSTOP, id); };
    compilerHeading=control(hwnd,L"STATIC",uiText(L"编译器与解释器"),SS_LEFTNOWORDWRAP,904);
    editorFontLabel=control(hwnd,L"STATIC",uiText(L"编辑器字号"),SS_LEFT | SS_CENTERIMAGE,900);
    editorFontValue=control(hwnd,L"STATIC",L"",SS_CENTER | SS_CENTERIMAGE,900);
    smallerFont=button(L"−",SmallerEditorFont);
    largerFont=button(L"+",LargerEditorFont);
    notebookFontLabel=control(hwnd,L"STATIC",uiText(L"笔记字号"),SS_LEFT|SS_CENTERIMAGE,900);
    notebookFontValue=control(hwnd,L"STATIC",L"",SS_CENTER|SS_CENTERIMAGE,900);
    smallerNotebookFont=button(L"−",SmallerNotebookFont);
    largerNotebookFont=button(L"+",LargerNotebookFont);
    formatLabel=control(hwnd,L"STATIC",uiText(L"将格式声明文件添加至桌面"),SS_LEFT|SS_CENTERIMAGE,900);
    formatStatus=control(hwnd,L"STATIC",L"",SS_RIGHT|SS_CENTERIMAGE|SS_ENDELLIPSIS,903);
    addFormat=button(uiText(L"添加"),AddFormatToDesktop);
    usageGuide=button(uiText(L"使用指南"),UsageGuide);
    difficultyLabelControl=control(hwnd,L"STATIC",uiText(L"主页显示题目难度值"),SS_LEFT|SS_CENTERIMAGE,900);
    difficultyToggle=button(showDifficulty ? uiText(L"关闭主页题目难度显示") : uiText(L"开启主页题目难度显示"),DifficultyToggle);
    if (showDifficulty) SetPropW(difficultyToggle,L"LJOn",(HANDLE)1);
    languageLabel=control(hwnd,L"STATIC",englishUi() ? L"Display language" : L"显示语言",SS_LEFT|SS_CENTERIMAGE,900);
    chineseUi=button(L"中文",ChineseUi);
    englishUiButton=button(L"English",EnglishUi);
    themeLabel=control(hwnd,L"STATIC",uiText(L"主题色"),SS_LEFT|SS_CENTERIMAGE,900);
    for (int i=0;i<ThemeCount;++i) themeButtons[i]=button(uiText(themeChoices[i].label),ThemeOption+i);
    for (size_t i=0; i<std::size(languages); ++i) {
        auto& row=toolRows[i];
        row.name=control(hwnd,L"STATIC",languages[i].label,SS_LEFTNOWORDWRAP,900);
        row.mode=control(hwnd,L"STATIC",L"",SS_CENTER|SS_CENTERIMAGE,901);
        row.path=control(hwnd,L"EDIT",L"",WS_TABSTOP | ES_READONLY | ES_AUTOHSCROLL,902);
        row.browse=button(uiText(L"自定义"),CompilerAction+2*(int)i);
        row.reset=button(uiText(L"恢复自带版本"),CompilerAction+2*(int)i+1);
    }
}

void App::refreshNotebookFontSetting() {
    put(notebookFontValue,std::to_wstring(notebookPoints)+L" pt");
    EnableWindow(smallerNotebookFont,notebookPoints>MinEditorPoints);
    EnableWindow(largerNotebookFont,notebookPoints<MaxEditorPoints);
}

void App::layoutSettings(int w,int margin,int width) {
    show(compilerHeading,settingsVisible);
    for (auto c : {editorFontLabel,editorFontValue,smallerFont,largerFont,notebookFontLabel,notebookFontValue,smallerNotebookFont,largerNotebookFont,formatLabel,formatStatus,addFormat,usageGuide,themeLabel,difficultyLabelControl,difficultyToggle,languageLabel,chineseUi,englishUiButton})
        show(c,settingsVisible);
    for (auto c:themeButtons) show(c,settingsVisible);
    if (settingsVisible) {
        place(compilerHeading,margin+18,SettingsHeadingTop+5,width-36,26);
        place(difficultyLabelControl,margin+18,SettingsDifficultyTop+7,280,32);
        int right=w-margin,fontLeft=right-SettingsFontWidth;
        place(difficultyToggle,fontLeft-SettingsCardGap-66,SettingsDifficultyTop+10,48,26);
        place(notebookFontLabel,fontLeft+18,SettingsDifficultyTop+7,104,32);
        place(smallerNotebookFont,right-124,SettingsDifficultyTop+7,32,32);
        place(notebookFontValue,right-92,SettingsDifficultyTop+7,46,32);
        place(largerNotebookFont,right-46,SettingsDifficultyTop+7,32,32);
        place(languageLabel,margin+18,SettingsLanguageTop+7,180,32);
        place(chineseUi,right-182,SettingsLanguageTop+7,78,32);
        place(englishUiButton,right-96,SettingsLanguageTop+7,78,32);
        place(themeLabel,margin+18,SettingsFontTop+7,70,32);
        constexpr int choiceWidth=82, choiceGap=5;
        int choiceRight=fontLeft-SettingsCardGap-14;
        for (int i=ThemeCount-1;i>=0;--i) {
            place(themeButtons[i],choiceRight-choiceWidth,SettingsFontTop+7,choiceWidth,32);
            choiceRight-=choiceWidth+choiceGap;
        }
        place(editorFontLabel,fontLeft+18,SettingsFontTop+7,104,32);
        place(smallerFont,right-124,SettingsFontTop+7,32,32);
        place(editorFontValue,right-92,SettingsFontTop+7,46,32);
        place(largerFont,right-46,SettingsFontTop+7,32,32);
        place(formatLabel,margin+18,SettingsFormatTop+7,280,32);
        place(formatStatus,margin+310,SettingsFormatTop+7,width-426,32);
        place(addFormat,margin+width-106,SettingsFormatTop+6,90,34);
        place(usageGuide,(w-112)/2,SettingsGuideTop,112,32);
    }
    for (size_t i=0; i<std::size(toolRows); ++i) {
        auto& row=toolRows[i];
        for (HWND c : {row.name,row.path,row.browse,row.reset}) show(c,settingsVisible);
        show(row.mode,settingsVisible && GetWindowTextLengthW(row.mode)>0);
        if (!settingsVisible) continue;
        int y=SettingsToolTop+SettingsToolStride*(int)i+4;
        place(row.name,margin+18,y+5,92,26);
        place(row.mode,margin+122,y+5,180,21);
        place(row.path,margin+24,y+42,width-274,23);
        place(row.browse,margin+width-226,y+37,76,34);
        place(row.reset,margin+width-142,y+37,126,34);
    }
}

std::wstring App::getTool(const Language& lang) {
    auto rows = db.sql("SELECT value FROM settings WHERE key=" + literal(lang.id));
    if (rows.empty() || wide(rows[0][0])==lang.defaultTool) return bundledTool(lang);
    return wide(rows[0][0]);
}

void App::refreshTools() {
    for (size_t i=0; i<std::size(languages); ++i) {
        auto configured=getTool(languages[i]);
        auto& row=toolRows[i];
        bool automatic=configured==bundledTool(languages[i]);
        std::wstring path;
        std::wstring mode=automatic ? L"" : uiText(L"手动指定");
        try { path=findTool(configured); }
        catch (const std::exception&) {
            mode=uiText(L"未找到程序");
            path=configured;
        }
        put(row.mode,mode);
        show(row.mode,settingsVisible && !mode.empty());
        put(row.path,path);
        EnableWindow(row.reset,!automatic);
    }
    if (settingsVisible) InvalidateRect(window,nullptr,FALSE);
}

void App::configureTool(size_t i,bool reset) {
    auto key=literal(languages[i].id);
    if (reset) db.sql("DELETE FROM settings WHERE key="+key);
    else {
        wchar_t path[32768]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize=sizeof(dialog);
        dialog.hwndOwner=window;
        dialog.lpstrFilter=englishUi() ? L"Executables (*.exe)\0*.exe\0" : L"可执行文件 (*.exe)\0*.exe\0";
        dialog.lpstrTitle=std::string_view(languages[i].id)=="python" ? uiText(L"选择 Python 解释器") : uiText(L"选择编译器");
        dialog.lpstrFile=path;
        dialog.nMaxFile=std::size(path);
        dialog.Flags=OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (!GetOpenFileNameW(&dialog)) {
            if (CommDlgExtendedError()) throw std::runtime_error("Cannot open compiler picker");
            return;
        }
        db.sql("INSERT OR REPLACE INTO settings(key,value) VALUES("+key+","+literal(utf8(findTool(path)))+")");
    }
    refreshTools();
}

void App::copyFormatToDesktop() {
    put(formatStatus,L"");
    auto directory=executableDirectory();
    auto source=directory/L"FORMAT.md";
    std::error_code error;
    if (!fs::is_regular_file(source,error) && directory.filename()==L"build" &&
        !fs::is_regular_file(directory/L"LocalJudge.installation.ini",error))
        source=directory.parent_path()/L"FORMAT.md";
    if (!fs::is_regular_file(source,error)) {
        put(formatStatus,uiText(L"找不到 FORMAT.md"));
        return;
    }
    wchar_t desktop[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(window,CSIDL_DESKTOPDIRECTORY,nullptr,SHGFP_TYPE_CURRENT,desktop)) || !desktop[0]) {
        put(formatStatus,uiText(L"找不到桌面目录"));
        return;
    }
    auto target=fs::path(desktop)/L"FORMAT.md";
    bool exists=fs::exists(target,error);
    if (error || (exists && !fs::is_regular_file(target,error))) {
        put(formatStatus,uiText(L"无法使用桌面上的同名路径"));
        return;
    }
    bool alreadyOnDesktop=exists && fs::equivalent(source,target,error);
    const wchar_t* prompt=alreadyOnDesktop ? uiText(L"FORMAT.md 已在桌面") :
                          exists ? uiText(L"桌面已有 FORMAT.md，是否替换？") : uiText(L"要将 FORMAT.md 复制到桌面吗？");
    if (!confirmAction(window,uiText(L"将 FORMAT.md 添加至桌面"),prompt,exists && !alreadyOnDesktop ? uiText(L"替换") : uiText(L"确定"))) return;
    if (alreadyOnDesktop || CopyFileW(source.c_str(),target.c_str(),!exists)) {
        put(formatStatus,uiText(L"FORMAT.md 已添加到桌面"));
    } else {
        auto failure=GetLastError();
        put(formatStatus,(!exists && (failure==ERROR_FILE_EXISTS || failure==ERROR_ALREADY_EXISTS)) ?
                         uiText(L"桌面已有 FORMAT.md，请重试") : uiText(L"无法将 FORMAT.md 复制到桌面"));
    }
}

void App::showUsageGuide() {
    auto resource=FindResourceW(instance,MAKEINTRESOURCEW(englishUi() ? 103 : 102),RT_RCDATA);
    auto size=resource ? SizeofResource(instance,resource) : 0;
    auto content=resource ? LoadResource(instance,resource) : nullptr;
    auto bytes=content ? static_cast<const char*>(LockResource(content)) : nullptr;
    if (!bytes || !size) throw std::runtime_error(englishUi() ? "User guide not found" : "找不到使用指南");
    Form form{};
    form.first=wide(std::string(bytes,size));
    form.readOnly=true;
    ask(window,uiText(L"使用指南"),form);
}

void App::chooseUiLanguage(bool english) {
    if (english==englishUi()) return;
    db.sql(std::string("INSERT OR REPLACE INTO settings(key,value) VALUES('ui_language','")+
           (english ? "en')" : "zh')"));
    setEnglishUi(english);
    lastResult=uiText(L"运行结果将显示在这里");
    refreshResult();
    for (HWND child : {back,taskStar,setsLabel,editList,add,import,settings,history,
                       title,outputSplitter,toggle,custom,samples,submit,undoEdit,redoEdit,
                       compilerHeading,editorFontLabel,notebookFontLabel,formatLabel,formatStatus,addFormat,usageGuide,
                       difficultyLabelControl,difficultyToggle,themeLabel}) {
        auto text=getText(child);
        put(child,uiText(text.c_str()));
    }
    for (int i=0;i<ThemeCount;++i) put(themeButtons[i],uiText(themeChoices[i].label));
    for (auto& row:toolRows) {
        put(row.browse,uiText(L"自定义"));
        put(row.reset,uiText(L"恢复自带版本"));
    }
    put(notebook,english ? L"Notebook" : L"笔记");
    put(saveVersion,english ? L"Save as Version" : L"存为历史版本");
    put(versions,english ? L"Versions" : L"历史版本");
    put(toolsButton,english ? L"Tools" : L"工具");
    put(collectionActions,uiText(L"关闭"));
    put(cancelCollection,uiText(L"取消"));
    put(createCollection,english ? L"Create" : L"自建");
    put(importCollectionButton,english ? L"Import" : L"导入");
    put(allNotebooks,english ? L"All notebooks" : L"所有笔记");
    put(recycleButton,libraryEditing ? uiText(L"完成") : (english ? L"Recycle Bin" : L"回收站"));
    updateStopwatch();
    put(stopwatchStop,english ? L"Stop timer" : L"结束计时");
    put(languageLabel,english ? L"Display language" : L"显示语言");
    InvalidateRect(chineseUi,nullptr,FALSE);
    InvalidateRect(englishUiButton,nullptr,FALSE);
    refreshTools();
    layout();
}

void App::chooseTheme(Theme theme) {
    if (theme==activeTheme()) return;
    db.sql("INSERT OR REPLACE INTO settings(key,value) VALUES('theme',"+
           literal(themeChoices[(int)theme].key)+")");
    setUiTheme(theme);
    applyTitleBar(window);
    for (HWND view : {editor,statement}) SendMessageW(view,EM_SETBKGNDCOLOR,0,palette().paper);
    CHARFORMATW text{};
    text.cbSize=sizeof(text);
    text.dwMask=CFM_COLOR;
    text.crTextColor=palette().ink;
    SendMessageW(editor,EM_SETCHARFORMAT,SCF_DEFAULT,(LPARAM)&text);
    RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_FRAME|RDW_ALLCHILDREN);
}

void App::paintSettings(HDC dc) {
    if (!settingsVisible) return;
    RECT area{};
    GetClientRect(window,&area);
    UINT dpi=GetDpiForWindow(window);
    int w=MulDiv(area.right,96,dpi), margin=SidePageMargin;
    auto oldPen=SelectObject(dc,GetStockObject(NULL_PEN));
    auto oldBrush=SelectObject(dc,paperBrush);
    for (size_t i=0;i<std::size(toolRows);++i) {
        SelectObject(dc,paperBrush);
        int top=SettingsToolTop+SettingsToolStride*(int)i;
        drawRoundRect(dc,pixels(margin,dpi),pixels(top,dpi),pixels(w-margin,dpi),
                  pixels(top+SettingsToolHeight,dpi),pixels(16,dpi),pixels(16,dpi));
        SelectObject(dc,GetStockObject(DC_BRUSH));
        if (GetWindowTextLengthW(toolRows[i].mode)>0) {
            SetDCBrushColor(dc,palette().button);
            drawRoundRect(dc,pixels(margin+112,dpi),pixels(top+12,dpi),pixels(margin+312,dpi),
                          pixels(top+39,dpi),pixels(18,dpi),pixels(18,dpi));
        }
        SetDCBrushColor(dc,palette().field);
        drawRoundRect(dc,pixels(margin+14,dpi),pixels(top+39,dpi),pixels(w-margin-240,dpi),
                  pixels(top+71,dpi),pixels(12,dpi),pixels(12,dpi));
    }
    SelectObject(dc,paperBrush);
    auto optionCard=[&](int left,int right,int top) {
        drawRoundRect(dc,pixels(left,dpi),pixels(top,dpi),pixels(right,dpi),
                      pixels(top+SettingsOptionHeight,dpi),pixels(16,dpi),pixels(16,dpi));
    };
    int right=w-margin,fontLeft=right-SettingsFontWidth;
    optionCard(margin,fontLeft-SettingsCardGap,SettingsFontTop);
    optionCard(fontLeft,right,SettingsFontTop);
    optionCard(margin,fontLeft-SettingsCardGap,SettingsDifficultyTop);
    optionCard(fontLeft,right,SettingsDifficultyTop);
    optionCard(margin,right,SettingsLanguageTop);
    optionCard(margin,right,SettingsFormatTop);
    SelectObject(dc,GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc,palette().button);
    drawRoundRect(dc,pixels(margin,dpi),pixels(SettingsHeadingTop,dpi),pixels(right,dpi),
                  pixels(SettingsHeadingTop+36,dpi),pixels(16,dpi),0);
    SelectObject(dc,oldBrush);
    SelectObject(dc,oldPen);
}

} // namespace lj
