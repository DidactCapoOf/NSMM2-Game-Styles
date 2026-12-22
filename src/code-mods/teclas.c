// teclas.dll: test helper for playing the game from outside (2026-12-22). The title screen wants L and R at the same
// time (keys Q and E), which the remote control can only press one after another. When mods-code\teclas.txt appears,
// its keys (scan names, one line, e.g. "q e") are pressed together for 0.3 s with SendInput, and the file is deleted.
#include <windows.h>
#include <stdio.h>
#include <string.h>

static DWORD WINAPI watch(LPVOID unused) {
    (void)unused;
    for (;;) {
        Sleep(300);
        FILE *f = fopen("mods-code\\teclas.txt", "rb");
        if (!f) continue;
        char line[128] = "";
        fread(line, 1, sizeof line - 1, f);
        fclose(f);
        DeleteFileA("mods-code\\teclas.txt");
        INPUT in[16];
        int n = 0;
        for (char *p = line; *p && n < 8; p++) {
            char c = *p;
            if (c >= 'a' && c <= 'z') c = (char)(c - 32);
            if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) continue;
            memset(&in[n], 0, sizeof in[n]);
            in[n].type = INPUT_KEYBOARD;
            in[n].ki.wScan = (WORD)MapVirtualKeyA((UINT)c, MAPVK_VK_TO_VSC);
            in[n].ki.dwFlags = KEYEVENTF_SCANCODE;
            n++;
        }
        if (!n) continue;
        SendInput((UINT)n, in, sizeof(INPUT));
        Sleep(300);
        for (int i = 0; i < n; i++) in[i].ki.dwFlags |= KEYEVENTF_KEYUP;
        SendInput((UINT)n, in, sizeof(INPUT));
    }
    return 0;
}

static int started;
__declspec(dllexport) void mod_init(void) {
    if (!started) started = 1, CreateThread(NULL, 0, watch, NULL, 0, NULL);
}
