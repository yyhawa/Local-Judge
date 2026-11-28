#include "app.hpp"
#include "editor_document.hpp"
#include "ui_dialogs.hpp"
#include <algorithm>
#include <cwchar>
#include <cstdio>

namespace lj {

int App::clampOutputHeight(int height,int available) {
    return std::clamp(height,0,std::max(0,available-96));
}

int App::defaultOutputHeight(int available) {
    return clampOutputHeight(std::clamp(available/5,108,174),available);
}

void App::loadDraft() {
    auto rows = db.sql("SELECT code FROM drafts WHERE problem=" + problemId +
                       " AND language=" + literal(languages[languageIndex].id));
    loading = true;
    put(editor, wide(rows.empty() ? languages[languageIndex].starter : rows[0][0]));
    bool python=std::string_view(languages[languageIndex].id)=="python";
    folding.reset(editor,python);
    foldingDirty=false;
    editor_ui::highlight(editor,python);
    SendMessageW(editor,EM_EMPTYUNDOBUFFER,0,0);
    updateEditHistory();
    InvalidateRect(gutter,nullptr,FALSE);
    loading = false;
    dirty = false;
}

void App::openProblem(const std::string& id) {
    finishPanelAnimation();
    saveDraft();
    problemId = id;
    stopwatchExpanded=false;
    stopwatchControlsMotion={};
    stopwatchShown=~0u;
    problem.reset();
    taskStarred=false;
    editorVisible = true;
    lastResult = uiText(L"运行结果将显示在这里");
    if (!id.empty()) {
        auto rows = db.sql("SELECT document,starred,EXISTS(SELECT 1 FROM problem_cases c WHERE c.problem=p.id) "
                           "FROM problems p WHERE deleted=0 AND id=" + id);
        if (!rows.empty()) {
            if (rows[0][2]=="1") {
                problem=parseProblemHeader(rows[0][0]);
                problem->samples=db.samplePreviews(id);
            } else problem=parseProblem(rows[0][0]);
            taskStarred=rows[0][1]=="1";
        }
    }
    if (problem) {
        const auto& p = *problem;
        put(title, wide(p.title));
        put(taskStar,taskStarred ? uiText(L"取消星标") : uiText(L"添加星标"));
        renderStatement(statement,p);
        loadDraft();
    } else {
        put(title, uiText(L"题库"));
        put(statement, L"");
    }
    updateStopwatch();
    refreshResult();
    layout();
    enable();
}

void App::setOutput(const std::wstring& text) {
    std::wstring normalized;
    normalized.reserve(text.size());
    for (size_t i=0;i<text.size();++i) {
        if (text[i]!=L'\n' && text[i]!=L'\r') { normalized+=text[i]; continue; }
        if (text[i]==L'\r' && i+1<text.size() && text[i+1]==L'\n') ++i;
        normalized+=L"\r\n";
    }
    put(result,normalized);
}

void App::refreshResult() {
    setOutput(lastResult);
}

void App::layoutProblemToolbar(int left,int right,int y) {
    constexpr int gap=8, submitWidth=88, samplesWidth=84, customWidth=100, moreWidth=34;
    const std::pair<HWND,int> editorButtons[]={{language,96},{versions,86},{saveVersion,34},{redoEdit,34},{undoEdit,34}};
    int fixedWidth=submitWidth;
    for (const auto& button:editorButtons) fixedWidth+=button.second+gap;
    // Reserve the timer's full width so it can expand without moving the other buttons.
    const int timerRight=left+ProblemTimerOffset+StopwatchRunningWidth+StopwatchGap+ActionCapsuleWidth;
    const int available=right-timerRight-gap;
    const bool showSamples=available>=fixedWidth+samplesWidth+customWidth+2*gap;
    const bool showCustom=showSamples || available>=fixedWidth+moreWidth+customWidth+2*gap;
    const HWND focus=GetFocus();
    auto placeFromRight=[&](HWND button,int width) {
        right-=width;
        place(button,right,y,width,34);
        right-=gap;
    };
    placeFromRight(submit,submitWidth);
    placeFromRight(showSamples ? samples : runMore,showSamples ? samplesWidth : moreWidth);
    if (showCustom) placeFromRight(custom,customWidth);
    for (const auto& [button,width]:editorButtons) placeFromRight(button,width);
    show(samples,showSamples);
    show(custom,showCustom);
    show(runMore,!showSamples);
    if ((!showSamples && focus==samples) || (!showCustom && focus==custom)) SetFocus(runMore);
    else if (showSamples && focus==runMore) SetFocus(samples);
}

void App::showRunMenu() {
    if (!IsWindowVisible(runMore)) return;
    std::vector<PopupItem> items{{Samples,uiText(L"样例测试")}};
    if (!IsWindowVisible(custom))
        items.push_back({Custom,englishUi() ? L"Custom Run" : L"自定义运行"});
    RECT anchor{};
    GetWindowRect(runMore,&anchor);
    showPopupMenu(runMore,anchor,std::move(items),[this](int choice) {
        SendMessageW(window,WM_COMMAND,MAKEWPARAM(choice,BN_CLICKED),0);
    },true);
}

static constexpr ULONGLONG StopwatchLimit=3*60*60*1000ULL;

std::string App::stopwatchKey() const {
    if (problem) return problemId;
    if (!settingsVisible && !recycleVisible && !notebookPage && !setId.empty()) return "collection:"+setId;
    return {};
}

void App::layoutStopwatch(int x,int y,bool visible) {
    const bool expanded=visible && stopwatchControlsMotion.visible(stopwatchExpanded);
    if (!visible) stopwatchControlsMotion={};
    for (auto control : {stopwatch,stopwatchCapsule,stopwatchPause,stopwatchStop}) {
        bool onLibrary=visible && !problem;
        if (onLibrary!=bool(GetPropW(control,L"LJLibraryTimer"))) {
            if (onLibrary) SetPropW(control,L"LJLibraryTimer",(HANDLE)1);
            else RemovePropW(control,L"LJLibraryTimer");
            InvalidateRect(control,nullptr,FALSE);
        }
    }
    if (visible) stopwatchAnchor={x,y};
    place(stopwatch,x,y,stopwatchWidth,ActionCapsuleHeight);
    if (expanded) {
        const int width=actionCapsuleWidth(ActionCapsuleWidth,stopwatchControlsMotion);
        layoutActionCapsule(stopwatchCapsule,x+stopwatchWidth+StopwatchGap,y,width,{stopwatchPause,stopwatchStop});
    }
    show(stopwatch,visible);
    show(stopwatchCapsule,expanded);
    show(stopwatchPause,expanded);
    show(stopwatchStop,expanded);
}

std::wstring App::problemStopwatchText(int index) const {
    if (index<0 || (size_t)index>=problemRows.size()) return {};
    auto timer=stopwatches.find(problemRows[index].id);
    if (timer==stopwatches.end()) return {};
    auto seconds=(unsigned)(std::min(timer->second.milliseconds(GetTickCount64()),StopwatchLimit)/1000);
    wchar_t label[16]{};
    std::swprintf(label,std::size(label),L"%02u:%02u:%02u",seconds/3600,seconds/60%60,seconds%60);
    return label;
}

void App::updateStopwatchWidth(const std::string& key,bool running) {
    const int target=running ? StopwatchRunningWidth : StopwatchIdleWidth;
    const bool sameTimer=key==stopwatchWidthKey;
    if (!sameTimer || (target!=stopwatchTargetWidth && !IsWindowVisible(stopwatch))) {
        KillTimer(window,StopwatchAnimationTimer);
        stopwatchWidthKey=key;
        stopwatchWidth=stopwatchFromWidth=stopwatchTargetWidth=target;
    } else if (target!=stopwatchTargetWidth) {
        stopwatchFromWidth=stopwatchWidth;
        stopwatchTargetWidth=target;
        stopwatchTransitionStart=GetTickCount64();
        if (!SetTimer(window,StopwatchAnimationTimer,15,nullptr)) stopwatchWidth=target;
    }
    const bool wasRunning=GetPropW(stopwatch,L"LJTimerRunning")!=nullptr;
    if (running!=wasRunning) {
        if (running) SetPropW(stopwatch,L"LJTimerRunning",(HANDLE)1);
        else RemovePropW(stopwatch,L"LJTimerRunning");
        InvalidateRect(stopwatch,nullptr,FALSE);
    }
}

void App::animateStopwatch() {
    constexpr ULONGLONG duration=140;
    const auto elapsed=std::min(duration,GetTickCount64()-stopwatchTransitionStart);
    const int remaining=(int)(duration-elapsed);
    const int next=stopwatchTargetWidth+MulDiv(stopwatchFromWidth-stopwatchTargetWidth,
                                              remaining*remaining,(int)(duration*duration));
    if (elapsed==duration) KillTimer(window,StopwatchAnimationTimer);
    if (next==stopwatchWidth) return;
    stopwatchWidth=next;
    if (!IsWindowVisible(stopwatch)) return;
    if (problem) {
        layoutStopwatch(stopwatchAnchor.x,stopwatchAnchor.y,true);
    } else if (!settingsVisible && !recycleVisible && !notebookPage && collectionTimerVisible) {
        layoutLibraryHeaderFrame();
    }
}

void App::updateStopwatch() {
    auto now=GetTickCount64();
    bool hadTimers=!stopwatches.empty();
    for (auto it=stopwatches.begin();it!=stopwatches.end();) {
        if (it->second.milliseconds(now)>=it->second.limit)
            it=stopwatches.erase(it);
        else ++it;
    }
    if (hadTimers && IsWindowVisible(problems) &&
        (libraryTimerSecond!=now/1000 || stopwatches.empty())) {
        libraryTimerSecond=now/1000;
        InvalidateRect(problems,nullptr,FALSE);
    }
    if (stopwatches.empty()) KillTimer(window,StopwatchTimer);
    const auto key=stopwatchKey();
    auto current=stopwatches.find(key);
    updateStopwatchWidth(key,current!=stopwatches.end());
    if (current==stopwatches.end()) {
        stopwatchShown=~0u;
        const wchar_t* label=englishUi() ? L"Timer" : L"计时";
        if (getText(stopwatch)!=label) put(stopwatch,label);
        const bool wasExpanded=stopwatchExpanded;
        if (wasExpanded) {
            if (IsWindowVisible(stopwatchCapsule)) setActionCapsule(stopwatchExpanded,stopwatchControlsMotion,false);
            else {
                stopwatchExpanded=false;
                stopwatchControlsMotion={};
            }
        }
        if (GetFocus()==stopwatchPause || GetFocus()==stopwatchStop) SetFocus(stopwatch);
        if (!stopwatchControlsMotion.visible(stopwatchExpanded))
            for (auto button : {stopwatchCapsule,stopwatchPause,stopwatchStop}) show(button,false);
        if (wasExpanded && !problem && !settingsVisible) layout();
        return;
    }
    auto& timer=current->second;
    const wchar_t* pauseLabel=timer.paused ? (englishUi() ? L"Resume timer" : L"继续计时")
                                         : (englishUi() ? L"Pause timer" : L"暂停计时");
    if (getText(stopwatchPause)!=pauseLabel) {
        if (timer.paused) SetPropW(stopwatchPause,L"LJPaused",(HANDLE)1);
        else RemovePropW(stopwatchPause,L"LJPaused");
        put(stopwatchPause,pauseLabel);
        InvalidateRect(stopwatchPause,nullptr,FALSE);
    }
    unsigned seconds=(unsigned)(std::min(timer.milliseconds(GetTickCount64()),timer.limit)/1000);
    if (seconds!=stopwatchShown) {
        wchar_t label[16]{};
        std::swprintf(label,std::size(label),L"%02u:%02u:%02u",seconds/3600,seconds/60%60,seconds%60);
        put(stopwatch,label);
        stopwatchShown=seconds;
    }
}

void App::stopwatchCommand(int id) {
    updateStopwatch();
    auto key=stopwatchKey();
    if (key.empty()) return;
    auto current=stopwatches.find(key);
    bool en=englishUi();
    bool collection=!problem;
    if (id==Stopwatch) {
        if (current!=stopwatches.end()) {
            setActionCapsule(stopwatchExpanded,stopwatchControlsMotion,!stopwatchExpanded);
            if (!problem && stopwatchExpanded) stopwatchOrder=++expansionOrder;
            if (problem) layoutStopwatch(stopwatchAnchor.x,stopwatchAnchor.y,true);
            else layoutLibraryHeaderFrame();
            return;
        }
        else {
            if (!confirmAction(window,en ? L"Start Timer" : L"开始计时",
                               collection ? (en ? L"Start timing this collection? The timer stops after 9 hours." : L"是否开始题集计时？最多计时 9 小时。")
                                          : (en ? L"Start timing? The timer stops after 3 hours." : L"是否开始计时？最多计时 3 小时。"),
                               en ? L"Start" : L"开始")) return;
            if (!SetTimer(window,StopwatchTimer,200,nullptr)) throw std::runtime_error("Could not start timer");
            stopwatches.emplace(key,ProblemStopwatch{0,GetTickCount64(),collection ? StopwatchLimit*3 : StopwatchLimit,false});
        }
    } else if (current!=stopwatches.end() && stopwatchExpanded && id==StopwatchPause) {
        auto& timer=current->second;
        auto now=GetTickCount64();
        if (timer.paused) timer.started=now;
        else timer.elapsed=timer.milliseconds(now);
        timer.paused=!timer.paused;
    } else if (current!=stopwatches.end() && stopwatchExpanded && id==StopwatchStop) {
        if (!confirmAction(window,en ? L"Stop Timer" : L"结束计时",
                           collection ? (en ? L"Stop timing this collection?" : L"是否结束本题集计时？")
                                      : (en ? L"Stop timing this problem?" : L"是否结束本题计时？"),
                           en ? L"Stop" : L"结束")) return;
        stopwatches.erase(key);
        SetFocus(stopwatch);
    }
    updateStopwatch();
    layout();
}

void App::saveCodeVersion() {
    bool en=englishUi();
    Form form{L"",L"",en ? L"Version name" : L"版本名称",nullptr,false,false};
    form.validateFirst=[en](std::wstring& name)->const wchar_t* {
        auto start=name.find_first_not_of(L" \t");
        if (start==std::wstring::npos) return en ? L"Enter a version name" : L"请输入版本名称";
        name=name.substr(start,name.find_last_not_of(L" \t")-start+1);
        return name.size()>40 ? (en ? L"Use at most 40 characters" : L"版本名称最多 40 个字符") : nullptr;
    };
    form.saveFirst=[this,en](const std::wstring& name)->const wchar_t* {
        try {
            db.sql("INSERT INTO code_versions(problem,language,name,code) VALUES("+problemId+","+
                   literal(languages[languageIndex].id)+","+literal(utf8(name))+","+literal(utf8(getText(editor)))+")");
            return nullptr;
        } catch (const std::exception&) {
            return en ? L"Unable to save the version" : L"无法保存历史版本";
        }
    };
    ask(window,en ? L"Save as Version" : L"存为历史版本",form);
}

void App::showCodeVersions() {
    bool en=englishUi();
    auto rows=db.sql("SELECT id,name FROM code_versions WHERE problem="+problemId+
                     " AND language="+literal(languages[languageIndex].id)+" ORDER BY id DESC");
    Form form{};
    form.readOnly=true;
    form.versionList=true;
    for (const auto& row:rows) form.versionNames.push_back(wide(row[1]));
    form.versionAction=[this,en,&rows](HWND dialog,int index,bool load) {
        if (index<0 || (size_t)index>=rows.size()) return false;
        auto& row=rows[index];
        auto name=wide(row[1]);
        auto prompt=load ? (en ? L"Replace the editor contents with “"+name+L"”?" : L"用「"+name+L"」替换编辑器中的代码？")
                         : (en ? L"Delete version “"+name+L"”?" : L"删除历史版本「"+name+L"」？");
        auto heading=load ? (en ? L"Load Version" : L"载入版本") : (en ? L"Delete Version" : L"删除版本");
        try {
            if (!confirmAction(dialog,heading,prompt,load ? (en ? L"Load" : L"载入") : uiText(L"删除"))) return false;
            if (!load) {
                db.sql("DELETE FROM code_versions WHERE problem="+problemId+" AND id="+row[0]);
                rows.erase(rows.begin()+index);
                return true;
            }
            saveDraft();
            db.sql("INSERT OR REPLACE INTO drafts(problem,language,code) "
                   "SELECT problem,language,code FROM code_versions WHERE problem="+problemId+" AND id="+row[0]);
            loadDraft();
            return true;
        } catch (const std::exception& error) {
            MessageBoxW(dialog,display(error.what()).c_str(),heading,MB_OK|MB_ICONERROR);
            return false;
        }
    };
    ask(window,en ? L"Code Versions" : L"历史版本",form);
    SetFocus(editor);
}

void App::openNotebookRow(int index) {
    if (problem || libraryEditing || settingsVisible || recycleVisible || index<0 || (size_t)index>=problemRows.size())
        return;
    editNotebook(problemRows[index].id);
}

void App::editNotebook(const std::string& id) {
    auto rows=db.sql("SELECT notebook,title,notebook_code FROM problems WHERE deleted=0 AND id="+id);
    if (rows.empty()) return;
    Form form{};
    form.first=wide(rows[0][0]);
    form.notebookEditor=true;
    form.notebookPoints=notebookPoints;
    form.notebookTitle=wide(rows[0][1]);
    form.notebookLayout=rows[0][2];
    form.notebookPython=std::string_view(languages[languageIndex].id)=="python";
    form.saveFirst=[this,&id,&form](const std::wstring& text)->const wchar_t* {
        try {
            writeNotebook(id,text,form.notebookLayout);
            return nullptr;
        } catch (const std::exception&) {
            return englishUi() ? L"Unable to save the note" : L"无法保存笔记";
        }
    };
    ask(window,englishUi() ? L"Notebook" : L"笔记",form);
}

void App::showHistory() {
    auto rows = db.sql("SELECT created,language,verdict FROM submissions WHERE problem=" + problemId + " ORDER BY id DESC");
    std::wstring text = uiText(L"提交时间\t语言\t结果\r\n");
    for (const auto& row : rows) {
        std::wstring label = row[1].empty() ? uiText(L"未知") : wide(row[1]);
        for (const auto& language : languages) {
            if (row[1] == language.id) { label = language.label; break; }
        }
        text += wide(row[0]) + L"\t" + label + L"\t" + wide(verdictText(row[2])) + L"\r\n";
    }
    Form form{};
    form.readOnly=true;
    form.submissionHistory=true;
    form.emptyHistory=rows.empty();
    form.first=rows.empty() ? uiText(L"暂无提交记录") : std::move(text);
    auto caption=wide(problem->title)+uiText(L" · 提交记录");
    ask(window,caption.c_str(),form);
}

void App::run(Mode mode) {
    if (!problem || running) return;
    std::string input;
    std::optional<std::string> expected;
    if (mode == Mode::Custom) {
        Form form{L"", L"", uiText(L"标准输入"), uiText(L"比较预期输出（留空仅运行）"), true, true};
        if (!ask(window, englishUi() ? L"Custom Run" : L"自定义运行", form)) return;
        input = utf8(form.first);
        if (form.checked && !form.second.empty()) expected = utf8(form.second);
    }
    saveDraft();
    auto lang = languages[languageIndex];
    auto tool = getTool(lang);
    auto source = utf8(getText(editor));
    auto task = *problem;
    const auto id=problemId;
    submissionId.clear();
    if (mode == Mode::Submit) {
        SYSTEMTIME now{};
        GetLocalTime(&now);
        char timestamp[32]{};
        std::snprintf(timestamp, sizeof(timestamp), "%04u-%02u-%02u %02u:%02u:%02u",
                      now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
        db.sql("INSERT INTO submissions(problem,title,language,source,created,verdict) VALUES(" +
               problemId + "," + literal(task.title) + "," + literal(lang.id) + "," + literal(source) +
               "," + literal(timestamp) + ",'PENDING')");
        submissionId = db.sql("SELECT last_insert_rowid()")[0][0];
    }
    lastResult = uiText(L"正在编译并评测");
    if (customOutputHeight) {
        RECT area{};
        GetClientRect(window,&area);
        int available=MulDiv(area.bottom,96,GetDpiForWindow(window))-OutputBottomInset-WorkTop;
        if (*customOutputHeight<defaultOutputHeight(available)) customOutputHeight.reset();
    }
    refreshResult();
    layout();
    running = true;
    enable();
    try {
        worker = std::thread([this, lang, tool, source=std::move(source), task=std::move(task), id, mode,
                              input=std::move(input), expected=std::move(expected)] {
            try {
                if (mode!=Mode::Custom && task.tests.empty()) {
                    Database cases(data/L"library.sqlite3",true);
                    finished=judge(data/L"runs",lang,tool,source,task,mode,input,expected,[&](size_t index) {
                        return cases.readCase(id,mode==Mode::Samples,index);
                    });
                } else finished=judge(data/L"runs",lang,tool,source,task,mode,input,expected);
            }
            catch (const std::exception& error) { finished = {"ERR", error.what()}; }
            PostMessageW(window, Finished, 0, 0);
        });
    } catch (...) {
        running = false;
        enable();
        if (!submissionId.empty()) db.sql("UPDATE submissions SET verdict='ERR' WHERE id=" + submissionId);
        throw;
    }
}

void App::updateEditHistory() {
    bool editable=problem.has_value() && !running;
    EnableWindow(saveVersion,editable);
    EnableWindow(versions,editable);
    EnableWindow(undoEdit,editable && SendMessageW(editor,EM_CANUNDO,0,0));
    EnableWindow(redoEdit,editable && SendMessageW(editor,EM_CANREDO,0,0));
}

void App::applyEditorFont(UINT dpi) {
    auto font=fontAt(dpi,FontRole::Code,editorPoints);
    SendMessageW(editor,EM_SETZOOM,0,0);
    CHARFORMAT2W size{};
    size.cbSize=sizeof(size);
    size.dwMask=CFM_SIZE;
    size.yHeight=editorPoints*20;
    editor_ui::Interface<ITextDocument> doc;
    bool suspend=editor_ui::textDocument(editor,doc);
    if (suspend) doc.ptr->Undo(tomSuspend,nullptr);
    SendMessageW(editor,WM_SETFONT,(WPARAM)font,FALSE);
    SendMessageW(editor,EM_SETCHARFORMAT,SCF_DEFAULT,(LPARAM)&size);
    SendMessageW(editor,EM_SETCHARFORMAT,SCF_ALL,(LPARAM)&size);
    if (suspend) doc.ptr->Undo(tomResume,nullptr);
    SendMessageW(gutter,WM_SETFONT,(WPARAM)font,TRUE);
    put(editorFontValue,std::to_wstring(editorPoints)+L" pt");
    EnableWindow(smallerFont,editorPoints>MinEditorPoints);
    EnableWindow(largerFont,editorPoints<MaxEditorPoints);
    InvalidateRect(editor,nullptr,TRUE);
    InvalidateRect(gutter,nullptr,TRUE);
}

void App::paintTaskHeader(HDC dc) const {
    if (!problem) return;
    UINT dpi=GetDpiForWindow(window);
    RECT bounds{};
    GetClientRect(window,&bounds);
    bounds.left=pixels(28+74,dpi);
    bounds.right-=pixels(28,dpi);
    bounds.top=pixels(13,dpi);
    bounds.bottom=pixels(41,dpi);
    int saved=SaveDC(dc);
    SetBkMode(dc,TRANSPARENT);
    SelectObject(dc,fontAt(dpi,FontRole::ProblemTitle));
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc,&metrics);
    int baseline=bounds.top+(bounds.bottom-bounds.top-metrics.tmHeight)/2+metrics.tmAscent;
    SetTextColor(dc,palette().heading);
    auto name=wide(problem->title);
    RECT nameBounds{bounds.left,baseline-metrics.tmAscent,taskTitleRight,bounds.bottom};
    DrawTextW(dc,name.c_str(),(int)name.size(),&nameBounds,DT_TOP|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
    RestoreDC(dc,saved);
}

void App::layoutTaskStar(UINT dpi,const RECT& area) {
    HDC dc=GetDC(window);
    auto old=SelectObject(dc,fontAt(dpi,FontRole::ProblemTitle));
    const int left=area.right-pixels(28+DifficultyWidth,dpi);
    RECT titleBounds{pixels(28+74,dpi),pixels(13,dpi),left-pixels(16,dpi),pixels(41,dpi)};
    SetWindowPos(taskDifficulty,nullptr,left,pixels(13,dpi),pixels(DifficultyWidth,dpi),pixels(DifficultyHeight,dpi),
                 SWP_NOZORDER|SWP_NOACTIVATE);
    InvalidateRect(taskDifficulty,nullptr,FALSE);
    auto star=problemStarBounds(dc,titleBounds,wide(problem->title),dpi);
    SelectObject(dc,old);
    ReleaseDC(window,dc);
    taskTitleRight=titleBounds.right;
    SetWindowPos(taskStar,nullptr,star.left,star.top,star.right-star.left,star.bottom-star.top,
                 SWP_NOZORDER|SWP_NOACTIVATE);
}

void App::paintHint(HDC dc) const {
    if (hintText.empty()) return;
    drawBuffered(dc,hintBounds,[&](HDC frame) {
        RECT bounds=hintBounds;
        FillRect(frame,&bounds,paperBrush);
        int saved=SaveDC(frame);
        SelectObject(frame,fontAt(GetDpiForWindow(window),FontRole::Normal));
        SetBkMode(frame,TRANSPARENT);
        SetTextColor(frame,palette().muted);
        DrawTextW(frame,hintText.c_str(),-1,&bounds,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
        RestoreDC(frame,saved);
    });
}

bool App::waitingForOutput() const {
    return lastResult==uiText(L"运行结果将显示在这里") || lastResult==uiText(L"正在编译并评测");
}

void App::layoutOutput(int width,int height,UINT dpi,bool immediate) {
    constexpr int margin=28;
    int left=(width-2*margin)*26/100;
    int x=margin+left+24, right=width-margin;
    int contentEnd=height-OutputBottomInset;
    int available=contentEnd-WorkTop;
    int resultHeight=clampOutputHeight(customOutputHeight.value_or(defaultOutputHeight(available)),available);
    int titleHeight=std::min(34,resultHeight);
    int padding=std::min(12,resultHeight-titleHeight);
    int detailsHeight=resultHeight-titleHeight-padding;
    int bottom=contentEnd-resultHeight;
    bool waiting=waitingForOutput();

    RECT previous{};
    GetWindowRect(outputSplitter,&previous);
    MapWindowPoints(nullptr,window,(POINT*)&previous,2);
    HDWP batch=BeginDeferWindowPos(6);
    auto move=[&](HWND control,int left,int top,int right,int bottom,bool visible) {
        UINT flags=SWP_NOZORDER|SWP_NOACTIVATE;
        if (control==result || control==verdictTitle) flags|=SWP_NOCOPYBITS;
        bool visibilityChanged=visible!=((GetWindowLongPtrW(control,GWL_STYLE)&WS_VISIBLE)!=0);
        if (visibilityChanged)
            flags|=visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW;
        int x=pixels(left,dpi),y=pixels(top,dpi);
        int w=std::max(0,pixels(right,dpi)-x),h=std::max(0,pixels(bottom,dpi)-y);
        if (!visibilityChanged && (control==editor || control==gutter)) {
            RECT current{};
            GetWindowRect(control,&current);
            MapWindowPoints(nullptr,window,(POINT*)&current,2);
            if (current.left==x && current.top==y && current.right==x+w && current.bottom==y+h) return;
        }
        if (batch) batch=DeferWindowPos(batch,control,nullptr,x,y,w,h,flags);
    };
    if (batch) {
        int editorBottom=(outputDragging ? contentEnd : bottom)-24;
        constexpr int gutterWidth=62;
        move(gutter,x,WorkTop,x+gutterWidth,editorBottom,true);
        move(editor,x+gutterWidth,WorkTop,right,editorBottom,true);
        move(outputSplitter,x,bottom-24,right,bottom,true);
        move(verdictTitle,x+10,bottom,right,bottom+titleHeight,!waiting && titleHeight>0);
        move(result,x,bottom+titleHeight,right,bottom+titleHeight+detailsHeight,!waiting && detailsHeight>0);
        move(outputSurface,x,bottom,right,contentEnd,resultHeight>0);
        if (batch) EndDeferWindowPos(batch);
    }
    if (outputDragging && !dragFrame.matches(editor)) {
        SendMessageW(editor,EM_SETSCROLLPOS,0,(LPARAM)&dragScroll);
        paintCode();
        dragFrame.capture(editor);
        if (dragFrame.bitmap) SetPropW(editor,L"LJDragFrame",(HANDLE)&dragFrame);
    }
    InvalidateRect(outputSurface,nullptr,FALSE);
    int newDivider=pixels(bottom-24,dpi);
    if (outputDragging && immediate && newDivider>previous.top) {
        for (auto control : {editor,gutter}) {
            RECT exposed{pixels(x,dpi),previous.top,pixels(right,dpi),newDivider};
            MapWindowPoints(window,control,(POINT*)&exposed,2);
            RedrawWindow(control,&exposed,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);
        }
    }
    RECT dirty{pixels(x,dpi),std::max(pixels(WorkTop,dpi),std::min((int)previous.top,pixels(bottom-24,dpi))),
               pixels(right,dpi),pixels(contentEnd,dpi)};
    UINT redraw=RDW_INVALIDATE|RDW_NOERASE|RDW_NOCHILDREN;
    if (immediate) {
        // Do not leave output text behind a queued editor repaint during a fast drag.
        for (auto control : {outputSurface,verdictTitle,result,outputSplitter})
            if (IsWindowVisible(control)) UpdateWindow(control);
        redraw|=RDW_UPDATENOW;
    }
    RedrawWindow(window,&dirty,nullptr,redraw);
}

void App::resizeOutput(int divider) {
    if (!problem || !editorVisible) return;
    RECT area{};
    GetClientRect(window,&area);
    UINT dpi=GetDpiForWindow(window);
    int bottom=MulDiv(area.bottom,96,dpi)-OutputBottomInset;
    int height=clampOutputHeight(bottom-MulDiv(divider,96,dpi),bottom-WorkTop);
    if (height==customOutputHeight) return;
    customOutputHeight=height;
    layoutOutput(MulDiv(area.right,96,dpi),MulDiv(area.bottom,96,dpi),dpi,true);
}

void App::setOutputDragging(bool dragging) {
    if (dragging==outputDragging) return;
    if (dragging && (!problem || !editorVisible)) return;
    outputDragging=dragging;
    if (dragging) SendMessageW(editor,EM_GETSCROLLPOS,0,(LPARAM)&dragScroll);
    else {
        RemovePropW(editor,L"LJDragFrame");
        dragFrame.clear();
    }
    if (!problem || !editorVisible) return;
    RECT area{};
    GetClientRect(window,&area);
    UINT dpi=GetDpiForWindow(window);
    layoutOutput(MulDiv(area.right,96,dpi),MulDiv(area.bottom,96,dpi),dpi,true);
    if (!dragging) {
        SendMessageW(editor,EM_SETSCROLLPOS,0,(LPARAM)&dragScroll);
        InvalidateRect(gutter,nullptr,FALSE);
        InvalidateRect(editor,nullptr,FALSE);
    }
}

void App::saveDraft() {
    if (!dirty || problemId.empty()) return;
    db.sql("INSERT OR REPLACE INTO drafts(problem,language,code) VALUES(" + problemId + "," +
           literal(languages[languageIndex].id) + "," + literal(utf8(getText(editor))) + ")");
    dirty = false;
}

void App::complete() {
    worker.join();
    running = false;
    enable();
    put(verdictTitle,wide(verdictText(finished.verdict)));
    lastResult = display(finished.detail);
    if (!submissionId.empty()) {
        db.sql("UPDATE submissions SET verdict=" + literal(finished.verdict) + " WHERE id=" + submissionId);
        submissionId.clear();
    }
    refreshResult();
    layout();
}

COLORREF App::verdictColor() const {
    if (finished.verdict=="AC") return successInk();
    if (finished.verdict=="OK") return palette().ink;
    return errorInk();
}

void App::selectionChanged(HWND source) {
    if (notebookField && source==notebookField) {
        InvalidateRect(source,nullptr,FALSE);
        return;
    }
    if (source==editor && gutter) {
        InvalidateRect(gutter,nullptr,FALSE);
        InvalidateRect(editor,nullptr,FALSE);
    }
}

void App::paintCode() {
    if (!problem || !IsWindowVisible(editor)) return;
    loading=true;
    if (foldingDirty) {
        folding.sync(editor);
        foldingDirty=false;
    }
    editor_ui::highlight(editor, std::string_view(languages[languageIndex].id)=="python");
    loading=false;
    updateEditHistory();
    InvalidateRect(gutter,nullptr,FALSE);
}

} // namespace lj
