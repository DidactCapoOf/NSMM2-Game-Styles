// captura2.dll (captura.dll measured the window in scaled pixels; request file captura3.txt): test helper (2026-12-22). When mods-code\captura.txt appears, the game window's client area is copied
// from the screen to mods-code\captura.bmp (24-bit), and the request file is deleted. Used to compare the game's
// distant views with renders of the same files, pixel for pixel.
#include <windows.h>
#include <stdio.h>
#include <string.h>

static HWND game_win;
static BOOL CALLBACK find_win(HWND h, LPARAM lp) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == (DWORD)lp && IsWindowVisible(h) && !GetWindow(h, GW_OWNER)) {
        RECT r;
        GetClientRect(h, &r);
        if (r.right > 320 && r.bottom > 180) { game_win = h; return FALSE; }
    }
    return TRUE;
}

static void shot(void) {
    game_win = NULL;
    EnumWindows(find_win, (LPARAM)GetCurrentProcessId());
    if (!game_win) return;
    RECT r;
    GetClientRect(game_win, &r);
    POINT o = {0, 0};
    ClientToScreen(game_win, &o);
    int w = r.right, h = r.bottom;
    HDC sdc = GetDC(NULL), mdc = CreateCompatibleDC(sdc);
    HBITMAP bm = CreateCompatibleBitmap(sdc, w, h);
    HGDIOBJ old = SelectObject(mdc, bm);
    PrintWindow(game_win, mdc, PW_CLIENTONLY | PW_RENDERFULLCONTENT);
    SelectObject(mdc, old);
    int stride = (w * 3 + 3) & ~3;
    BITMAPINFOHEADER bi = {sizeof bi, w, h, 1, 24, BI_RGB, (DWORD)(stride * h), 0, 0, 0, 0};
    unsigned char *px = malloc((size_t)stride * h);
    if (px && GetDIBits(mdc, bm, 0, (UINT)h, px, (BITMAPINFO *)&bi, DIB_RGB_COLORS)) {
        BITMAPFILEHEADER fh = {0x4D42, (DWORD)(sizeof fh + sizeof bi + stride * h), 0, 0, sizeof fh + sizeof bi};
        FILE *f = fopen("mods-code\\captura.tmp", "wb");
        if (f) {
            fwrite(&fh, sizeof fh, 1, f), fwrite(&bi, sizeof bi, 1, f), fwrite(px, 1, (size_t)stride * h, f);
            fclose(f);
            MoveFileExA("mods-code\\captura.tmp", "mods-code\\captura.bmp", MOVEFILE_REPLACE_EXISTING);
        }
    }
    free(px);
    DeleteObject(bm), DeleteDC(mdc), ReleaseDC(NULL, sdc);
}

static DWORD WINAPI watch(LPVOID unused) {
    (void)unused;
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);  // (real pixels, not the scaled ones)
    for (;;) {
        Sleep(250);
        if (GetFileAttributesA("mods-code\\captura3.txt") == INVALID_FILE_ATTRIBUTES) continue;
        DeleteFileA("mods-code\\captura3.txt");
        shot();
    }
    return 0;
}

static int started;
__declspec(dllexport) void mod_init(void) {
    if (!started) started = 1, CreateThread(NULL, 0, watch, NULL, 0, NULL);
}
