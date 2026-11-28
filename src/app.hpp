#pragma once
#include "editor_ui.hpp"
#include "editor_notebook.hpp"
#include "judge.hpp"
#include "problem.hpp"
#include "storage.hpp"
#include "ui.hpp"
#include <thread>
#include <initializer_list>
#include <array>
#include <map>
#include <set>

namespace lj {
using namespace ljui;

inline constexpr UINT_PTR StopwatchTimer=2, StopwatchAnimationTimer=3, CollectionActionsTimer=4, ActionCapsulesTimer=5, PanelTransitionTimer=6;
inline constexpr UINT Finished = WM_APP + 1;
inline constexpr int MinimumWindowWidth=900;

class App {
    const fs::path data = appData();
    Database db{data / L"library.sqlite3"};
    HWND window{}, editList{}, back{}, brand{}, setsLabel{}, sets{}, add{}, problemsLabel{}, problems{},
         import{}, settings{}, title{}, statement{}, language{}, editor{},
         gutter{}, toggle{}, custom{}, samples{}, submit{}, history{}, result{}, outputSplitter{}, outputSurface{}, verdictTitle{};
    HWND notebook{}, undoEdit{}, redoEdit{}, saveVersion{}, versions{}, taskStar{}, taskDifficulty{}, runMore{};
    void editNotebook(const std::string& id);
    void writeNotebook(const std::string& id,const std::wstring& text,const std::string& layout);
    std::optional<std::wstring> editNote(const std::string& id,const std::wstring& initial);
    HWND allNotebooks{}, notebookSets{}, notebookProblems{}, notebookField{}, notebookRemark{},
         notebookInsert{}, notebookDelete{}, notebookSave{};
    HWND notebookSetsToggle{}, notebookProblemsToggle{};
    struct PanelGeometry {
        RECT area{};
        std::array<int,4> edges{};
        std::array<RECT,2> toggles{};
        int slices=0;
    };
    struct PanelImage {
        HDC dc{};
        HBITMAP bitmap{};
        HGDIOBJ previous{};
        PanelGeometry geometry{};
        ~PanelImage();
        void reset();
        bool allocate(HWND owner,const PanelGeometry& newGeometry);
        void swap(PanelImage& other);
    };
    HWND panelOverlay{};
    PanelImage panelFrom, panelTo;
    ULONGLONG panelStarted=0;
    PanelGeometry notebookPanelGeometry(UINT dpi,const RECT& area) const;
    PanelGeometry panelGeometry() const;
    PanelGeometry displayedPanelGeometry(ULONGLONG now) const;
    void capturePanel(PanelImage& image);
    void drawPanelFrame(HDC dc,const PanelGeometry& frame) const;
    void drawPanelToggles(HDC dc,const PanelGeometry& frame) const;
    void transitionPanel(int id);
    static LRESULT CALLBACK panelOverlayProc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
    bool notebookPage=false, notebookSetsCollapsed=false, notebookProblemsCollapsed=false;
    NotebookEditor notebookDocument;
    std::string notebookSetId, notebookProblemId, savedNotebookLayout;
    std::wstring notebookTitle, notebookNote, savedNotebookText;
    void createNotebookPage(DWORD listStyle);
    void openNotebookPage();
    void layoutNotebookPage(int width,int height);
    void changeNotebookSet(const std::string& id);
    void changeNotebookProblem(const std::string& id);
    void closeNotebookField();
    void notebookCommand(int id,int code);
public:
    void paintNotebookPage(HDC dc) const;
    void paintPage(HDC dc);
    void finishPanelAnimation();
    void tickPanelAnimation();
    void flushNotebook();
private:
    void saveCodeVersion();
    void showCodeVersions();
    HWND toolsButton{}, toolsCapsule{}, recycleButton{}, toolsTooltip{};
    std::wstring toolsHintLabel;
    SIZE toolsHintSize{};
    UINT toolsHintDpi=0;
    Theme toolsHintTheme=Theme::Blue;
    bool toolsExpanded=false, recycleVisible=false;
    static constexpr int ActionCapsuleDuration=130;
    struct CapsuleMotion {
        ULONGLONG started=0;
        int from=0, direction=1, shown=0;
        int phase(ULONGLONG now) const;
        bool visible(bool expanded) const { return expanded || (started && direction<0); }
    };
    CapsuleMotion toolsMotion, stopwatchControlsMotion;
    void setActionCapsule(bool& expanded,CapsuleMotion& motion,bool open);
    static int animatedCapsuleTravel(int distance,int phase);
    static int actionCapsuleWidth(int full,const CapsuleMotion& motion);
    void layoutActionCapsule(HWND shell,int x,int y,int width,std::initializer_list<HWND> actions);
    void layoutLibraryActions();
    void layoutLibraryHeaderFrame();
    struct LibraryHeaderLayout {
        int divider=0, toolsButtonLeft=0, desiredTabWidth=0, toolbarTop=0;
        int tabRight=0;
        bool hasSelection=false, valid=false;
    } libraryHeader;
    std::vector<std::vector<std::string>> recycleEntries;
    HWND recycleList{}, recycleRestore{}, recycleDelete{}, recycleEmpty{}, recycleSelect{};
    bool recycleSelecting=false;
    std::set<std::string> recycleSelected;
    RECT recyclePanel{};
    RECT pageCard{};
    void setRecycleSelecting(bool selecting);
public:
    void toggleRecycleRow(int index);
    void paintRecyclePanel(HDC dc) const;
    void paintPageCard(HDC dc) const;
private:
    void refreshRecycleActions();
    void recycleAction(bool permanent);
    void showRecycleBin();
public:
    void showToolsHint(HWND button,bool show,const RECT* rowAnchor=nullptr,const wchar_t* rowLabel=nullptr);
private:
    HWND collectionTimerToggle{};
    bool collectionTimerVisible=false;
    HWND stopwatch{}, stopwatchCapsule{}, stopwatchPause{}, stopwatchStop{};
    struct ProblemStopwatch {
        ULONGLONG elapsed=0, started=0, limit=0;
        bool paused=false;
        ULONGLONG milliseconds(ULONGLONG now) const {
            return elapsed+(paused ? 0 : now-started);
        }
    };
    std::map<std::string,ProblemStopwatch> stopwatches;
    bool stopwatchExpanded=false;
    int stopwatchWidth=StopwatchIdleWidth, stopwatchFromWidth=StopwatchIdleWidth, stopwatchTargetWidth=StopwatchIdleWidth;
    ULONGLONG stopwatchTransitionStart=0;
    std::string stopwatchWidthKey;
    POINT stopwatchAnchor{};
    void updateStopwatchWidth(const std::string& key,bool running);
    ULONGLONG libraryTimerSecond=~0ULL;
    unsigned stopwatchShown=~0u;
    std::string stopwatchKey() const;
    void stopwatchCommand(int id);
    void layoutStopwatch(int x,int y,bool task);
    editor_ui::Folding folding;
    RECT hintBounds{};
    std::wstring hintText;
    struct ToolRow { HWND name{}, mode{}, path{}, browse{}, reset{}; };
    ToolRow toolRows[std::size(languages)]{};
    HWND compilerHeading{};
    HWND notebookFontLabel{}, notebookFontValue{}, smallerNotebookFont{}, largerNotebookFont{};
    HWND editorFontLabel{}, editorFontValue{}, smallerFont{}, largerFont{};
    bool showDifficulty=true;
    HWND languageLabel{}, chineseUi{}, englishUiButton{};
    void chooseUiLanguage(bool english);
    HWND difficultyLabelControl{}, difficultyToggle{};
    HWND formatLabel{}, formatStatus{}, addFormat{}, usageGuide{}, themeLabel{}, themeButtons[ThemeCount]{};
    static constexpr int DefaultEditorPoints=12, MinEditorPoints=9, MaxEditorPoints=28;
    int editorPoints=DefaultEditorPoints, notebookPoints=DefaultEditorPoints;
    bool settingsVisible = false;
    bool libraryEditing=false;
    std::string originalEditSet;
    std::map<std::string,std::string> pendingNames;
    std::set<std::string> pendingCollections,pendingProblems;
    void finishLibraryEditing(bool commit);
    static constexpr int LibraryPanelTop=156;
    int libraryTabTimerWidth=0;
    int libraryPanelTop=LibraryPanelTop;
    std::wstring libraryTabTitle;
    unsigned expansionOrder=0, toolsOrder=0, collectionTimerOrder=0, stopwatchOrder=0;
    struct ProblemRow { std::string id; Completion completion; int difficulty; bool starred; std::wstring note; };
    std::vector<ProblemRow> problemRows, notebookRows;
    std::vector<std::vector<std::string>> queryProblems(const std::string& collection);
    static std::vector<ProblemRow> describeProblems(const std::vector<std::vector<std::string>>& rows);
    std::vector<CollectionProgress> collectionProgress;
    std::string setId, problemId;
    std::optional<Problem> problem;
    bool taskStarred=false;
    int taskTitleRight=0;
    int languageIndex = 0;
    bool editorVisible = true, loading = false, dirty = false, running = false;
    bool foldingDirty=false;
    std::wstring lastResult = uiText(L"运行结果将显示在这里");
    std::optional<int> customOutputHeight;
    bool outputDragging=false;
    POINT dragScroll{};
    editor_ui::DragFrame dragFrame;
    static constexpr int WorkTop=54;
    static constexpr int OutputBottomInset=64, ProblemTimerOffset=155;
    void layoutProblemToolbar(int left,int right,int y);
    void showRunMenu();
    static int clampOutputHeight(int height,int available);
    static int defaultOutputHeight(int available);
    std::thread worker;
    Judgment finished;
    std::string submissionId;

    std::string selected(HWND list);
    std::wstring selectedName(HWND list);
    void fill(HWND list, const std::vector<std::vector<std::string>>& rows, const std::string& selection);
    void loadDraft();
    void openProblem(const std::string& id);
    void setOutput(const std::wstring& text);
    void refreshResult();
    void showHistory();
    void loadCollections(const std::string& selectedId);
    void refreshSets(const std::string& id = {});
    void setLibraryEditing(bool editing);
    void selectSet(const std::string& id);
    void refreshProblems();
    void restoreTheme();
    void createSettingsControls();
    void layoutSettings(int w,int margin,int width);
    static constexpr int SidePageMargin=36;
    std::wstring getTool(const Language& lang);
    void refreshTools();
    void configureTool(size_t i,bool reset);
    void copyFormatToDesktop();
    void showUsageGuide();
    void chooseTheme(Theme theme);
    void run(Mode mode);
    void enable();
    void updateEditHistory();
    void importProblem();
    void importCollection();
    std::string importCollectionFolder(const fs::path& folder);
    HWND collectionActions{}, createCollection{}, cancelCollection{}, importCollectionButton{};
    bool collectionActionsExpanded=false, collectionActionsClosing=false;
    ULONGLONG collectionActionsStart=0;
    int collectionActionsFrom=0, collectionActionsShown=0;
    POINT collectionActionsAnchor{};
    void layoutCollectionActions();
public:
    void applyEditorFont(UINT dpi);
    void refreshNotebookFontSetting();
    void paintTaskHeader(HDC dc) const;
    void layoutTaskStar(UINT dpi,const RECT& area);
    void draw(const DRAWITEMSTRUCT& item) const;
    ~App();
    void create(HWND hwnd);
    void updateDpi(UINT dpi);
    void paintMasthead(HDC dc);
    void paintHint(HDC dc) const;
    void paintBackground(HDC dc,const RECT& dirty) const;
    void paintLibraryDetails(HDC dc) const;
    void layoutLibrary(int width,int height,bool visible);
    void paintSettings(HDC dc);
    bool waitingForOutput() const;
    void layoutOutput(int width,int height,UINT dpi,bool immediate=false);
    void layout();
    void resizeOutput(int divider);
    void setOutputDragging(bool dragging);
    void saveDraft();
    bool busy() const;
    void complete();
    COLORREF verdictColor() const;
    void selectionChanged(HWND source);
    void paintCode();
    void updateStopwatch();
    void animateStopwatch();
    void animateCollectionActions();
    void animateActionCapsules();
    void openNotebookRow(int index);
    std::wstring problemStopwatchText(int index) const;
    bool fitsCollectionName(const std::wstring& name,int widthMultiplier=1) const;
    std::optional<std::string> saveCollectionName(const wchar_t* caption,const std::wstring& initial={},std::string id={});
    void renameRow(HWND list,int index);
    void editProblemNote(HWND list,int index);
    void toggleProblemStar(HWND list,int index);
    void deleteRow(HWND list,int index);
    void command(int id, int code);
};

} // namespace lj
