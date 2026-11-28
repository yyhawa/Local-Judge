.DEFAULT_GOAL := all
.DELETE_ON_ERROR:

CPPFLAGS := -DUNICODE -D_UNICODE -DNOMINMAX
CXXFLAGS := -std=c++17 -Wall -Wextra -O2
LDFLAGS := -municode -mwindows -static -static-libgcc -static-libstdc++
LDLIBS := -lcomdlg32 -lgdi32 -lcomctl32 -ldwmapi -lgdiplus -lshell32 -luxtheme -lole32 -lz

TOOL_BIN := toolchains/mingw64/bin
CXX := $(TOOL_BIN)/g++.exe
WINDRES := $(TOOL_BIN)/windres.exe
SOURCES := main.cpp app.cpp app_library.cpp app_notebooks.cpp app_panel_animation.cpp app_problem.cpp app_settings.cpp \
           ui.cpp ui_dialogs.cpp ui_items.cpp ui_popup.cpp ui_scrollbars.cpp ui_statement.cpp \
           editor_ui.cpp editor_notebook.cpp editor_document.cpp editor_folding.cpp editor_highlight.cpp \
           judge.cpp judge_process.cpp problem.cpp problem_import.cpp storage.cpp
OBJECTS := $(SOURCES:%.cpp=build/%.o)
RESOURCE := build/lj-resource.o

.PHONY: all
all: build/lj.exe

build/lj.exe: $(OBJECTS) $(RESOURCE) Makefile
	$(CXX) $(LDFLAGS) $(OBJECTS) $(RESOURCE) -o "$@" $(LDLIBS)

build/%.o: src/%.cpp Makefile
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c "$<" -o "$@"

$(RESOURCE): assets/lj.rc assets/lj.ico assets/usage-guide.txt assets/usage-guide-en.txt Makefile
	$(WINDRES) --preprocessor=gcc.exe --preprocessor-arg=-E --preprocessor-arg=-xc --preprocessor-arg=-DRC_INVOKED --include-dir assets -i "$<" -o "$@"

-include $(OBJECTS:.o=.d)
