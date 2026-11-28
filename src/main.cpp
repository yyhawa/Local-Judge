#include <windows.h>

int runLocalJudge(HINSTANCE instance, int showCommand);

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    // Child toolchains and submissions inherit this mode.
    SetErrorMode(GetErrorMode() | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    return runLocalJudge(instance, showCommand);
}
