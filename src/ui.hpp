#pragma once
#include <windows.h>
#include <string>
#include <functional>
#include <vector>

struct Problem;

namespace ljui {
bool englishUi();
void setEnglishUi(bool enabled);
const wchar_t* uiText(const wchar_t* text);

enum class Theme { Blue, Green, Gray, Dark, Midnight, Count };
constexpr int ThemeCount=static_cast<int>(Theme::Count);
enum Id { Sets = 100, Problems, AddSet, Import, LanguageBox,
          Editor, Toggle, Custom, Samples, Submit, History, Settings, Back, EditList, OutputSplitter, OutputText, VerdictTitle, OutputSurface,
          SmallerEditorFont, LargerEditorFont, Statement, UndoEdit, RedoEdit, SaveVersion, ShowVersions, VersionRows, ProblemNotebook, ProblemsLabel, ProblemStar,
          UsageGuide, UsageGuideText, Stopwatch, StopwatchCapsule, StopwatchPause, StopwatchStop, CollectionTimerToggle, LibraryTools, ToolsCapsule, RecycleBin, RecycleList, RecycleRestore, RecycleDelete, RecycleSelect, SmallerNotebookFont, LargerNotebookFont, InsertNotebookCode, DeleteNotebookCode, NotebookText, AllNotebooks, NotebookSets, NotebookProblems, NotebookRemark, SaveNotebook, NotebookSetsToggle, NotebookProblemsToggle, TaskDifficulty, AddCollectionCapsule, CreateCollection, CancelCollection, ImportCollection, RunMore, ThemeOption, AddFormatToDesktop=ThemeOption+ThemeCount, DifficultyToggle, ChineseUi, EnglishUi, CompilerAction };
struct Palette {
    COLORREF background, panel, paper;
    COLORREF ink, heading, muted, secondary;
    COLORREF banner, field, border, gutter, guide;
    COLORREF button, selected, primary, onPrimary;
};
const Palette& palette();
COLORREF pageCardColor();
Theme activeTheme();
void setUiTheme(Theme theme);
COLORREF blend(COLORREF base,COLORREF other,int percent);
inline bool isDarkTheme() { return activeTheme()==Theme::Dark || activeTheme()==Theme::Midnight; }
inline COLORREF successInk() { return isDarkTheme() ? RGB(134,220,175) : RGB(18,100,60); }
inline COLORREF errorInk() { return isDarkTheme() ? RGB(255,155,163) : RGB(178,43,49); }
inline bool isThemeOption(UINT id) { return id>=ThemeOption && id<ThemeOption+ThemeCount; }
enum class FontRole { Normal, Heading, LibraryHeading, LibraryTab, Code, Masthead, Verdict, ProblemTitle, Difficulty, CollectionTitle, ProblemNote, RecycleDate, GuideText };

inline constexpr int ActionCapsuleWidth=71, ActionCapsuleHeight=34, ActionCircleSize=26;
inline constexpr int LibraryToolsWidth=103, NotebookRowHeight=48;
inline constexpr int StopwatchIdleWidth=34, StopwatchRunningWidth=96, StopwatchGap=8;
inline constexpr int ActionCircleInset=(ActionCapsuleHeight-ActionCircleSize)/2;

inline constexpr UINT DeleteRow = WM_APP + 2;
inline constexpr UINT RenameRow = WM_APP + 3;
inline constexpr UINT ResizeOutput = WM_APP + 4;
inline constexpr UINT OutputDragState = WM_APP + 5;
inline constexpr UINT SelectRecycleRow=WM_APP+10;
RECT recycleSelectionBounds(RECT row,UINT dpi);
inline constexpr UINT ToolsHover=WM_APP+9;
inline constexpr UINT DeleteVersionRow=WM_APP+12, LoadVersionRow=WM_APP+13;
struct VersionHint { RECT anchor; bool load; };
inline constexpr UINT VersionHover=WM_APP+14;
inline constexpr UINT OpenNotebookRow=WM_APP+15, NotebookHover=WM_APP+16;
inline constexpr UINT NoteHover=WM_APP+11, DifficultyHover=WM_APP+17;
inline constexpr UINT HasProblemStopwatch=WM_APP+8;
inline constexpr UINT EditProblemNote = WM_APP + 7;
inline constexpr UINT ToggleRowStar = WM_APP + 6;
enum class Completion { Unsolved, Failed, Accepted };
struct CollectionProgress { int passed, total, failed; };
extern HBRUSH backgroundBrush, paperBrush, libraryPanelBrush;
extern HINSTANCE instance;

int pixels(int units, UINT dpi);
HFONT fontAt(UINT dpi, FontRole role, int points = 12);
void setFont(HWND hwnd, FontRole role);
void releaseFonts();
void suggestedBounds(HWND hwnd, LPARAM lp);
void applyTitleBar(HWND window);
void themeScrollBars(HWND hwnd);
HWND control(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int id = 0, DWORD ex = 0);
HWND edit(HWND parent, int id, bool readOnly);
std::wstring getText(HWND hwnd);
void put(HWND hwnd, const std::wstring& value);
void renderStatement(HWND view, const Problem& p);
void place(HWND hwnd, int x, int y, int w, int h, UINT flags = 0);
void show(HWND hwnd, bool visible);
struct PopupItem {
    int id;
    const wchar_t* label;
    bool enabled=true;
    bool checked=false;
};
void showPopupMenu(HWND anchor,const RECT& screenAnchor,std::vector<PopupItem> items,
                   std::function<void(int)> select,bool aboveRight=false);
void drawBuffered(HDC target,const RECT& bounds,const std::function<void(HDC)>& draw);
void paintBufferedClient(HWND hwnd,const std::function<void(HDC)>& draw,bool dirtyOnly=false);
LRESULT CALLBACK listActions(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
enum class TriangleDirection { Up, Down, Left, Right };
void drawTriangle(HDC dc,float cx,float cy,int halfBase,TriangleDirection direction,COLORREF color,bool equilateral=false);
void drawRoundRect(HDC dc, int left, int top, int right, int bottom, int diameter, int);
void drawTabbedPanel(HDC dc,const RECT& panel,int tabTop,int tabRight,UINT dpi);
inline constexpr int DifficultyWidth=82, DifficultyHeight=28;
void drawDifficulty(HDC dc,RECT bounds,UINT dpi,int hundredths);
LRESULT CALLBACK difficultyHoverProc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
int collectionTitleWidth(int listWidth,UINT dpi);
RECT problemStarBounds(HDC dc,RECT& title,const std::wstring& name,UINT dpi);
void drawStar(HDC dc,const RECT& bounds,UINT dpi,bool starred,bool hot=false);
void drawItem(const DRAWITEMSTRUCT& item, Completion status = Completion::Unsolved, int difficulty = 0,
              const CollectionProgress* progress = nullptr,bool starred=false,const std::wstring& note={},const std::wstring& timer={});

} // namespace ljui
