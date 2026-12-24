/**
 * @file win32_window.c
 * @brief Resizable window that shows a picture, see win32_window.h.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#include "win32_window.h"

#include <windows.h>

#include <stdlib.h>
#include <string.h>

#define CLASS_NAME "KgPictureWindow"

struct kg_window {
    HWND handle; /**< NULL while closed */
    char title[128];
    BITMAPINFO info;
    uint8_t *pixels; /**< Copy of the picture; every row is a multiple of 4 bytes */
    size_t capacity;
    int key;
};

static void paint(kg_window_t *w)
{
    PAINTSTRUCT ps;
    RECT area;
    HDC dc = BeginPaint(w->handle, &ps);
    const BITMAPINFOHEADER *h = &w->info.bmiHeader;

    if (h->biWidth > 0 && GetClientRect(w->handle, &area)) {
        (void)SetStretchBltMode(dc, COLORONCOLOR);
        (void)StretchDIBits(dc, 0, 0, area.right, area.bottom, 0, 0, h->biWidth, -h->biHeight,
                            w->pixels, &w->info, DIB_RGB_COLORS, SRCCOPY);
    }
    (void)EndPaint(w->handle, &ps);
}

static LRESULT CALLBACK on_message(HWND handle, UINT message, WPARAM wp, LPARAM lp)
{
    if (message == WM_NCCREATE) {
        const CREATESTRUCTA *create = (const CREATESTRUCTA *)lp;
        (void)SetWindowLongPtrA(handle, GWLP_USERDATA, (LONG_PTR)create->lpCreateParams);
    }
    kg_window_t *w = (kg_window_t *)GetWindowLongPtrA(handle, GWLP_USERDATA);
    if (w != NULL && w->handle != NULL) {
        switch (message) {
        case WM_PAINT:
            paint(w);
            return 0;
        case WM_ERASEBKGND: /* the picture covers everything: no flicker */
            return 1;
        case WM_CHAR:
            w->key = (int)wp;
            return 0;
        case WM_DESTROY:
            w->handle = NULL;
            return 0;
        default:
            break;
        }
    }
    return DefWindowProcA(handle, message, wp, lp);
}

/* Opens the window at the size of the picture, or smaller on a small screen. */
static bool open_window(kg_window_t *w, int width, int height)
{
    const DWORD style = WS_OVERLAPPEDWINDOW;
    const HINSTANCE program = GetModuleHandleA(NULL);
    WNDCLASSA type;
    RECT screen, size;

    memset(&type, 0, sizeof type);
    type.lpfnWndProc = on_message;
    type.hInstance = program;
    type.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    type.lpszClassName = CLASS_NAME;
    (void)RegisterClassA(&type); /* fails harmlessly the second time */

    if (SystemParametersInfoA(SPI_GETWORKAREA, 0, &screen, 0)) {
        const double room_x = 0.9 * (screen.right - screen.left) / width;
        const double room_y = 0.9 * (screen.bottom - screen.top) / height;
        const double scale = room_x < room_y ? room_x : room_y;
        if (scale < 1.0) {
            width = (int)(width * scale);
            height = (int)(height * scale);
        }
    }
    size.left = size.top = 0;
    size.right = width;
    size.bottom = height;
    (void)AdjustWindowRect(&size, style, FALSE);
    w->handle = CreateWindowExA(0, CLASS_NAME, w->title, style, CW_USEDEFAULT, CW_USEDEFAULT,
                                size.right - size.left, size.bottom - size.top, NULL, NULL,
                                program, w);
    if (w->handle == NULL) {
        return false;
    }
    (void)ShowWindow(w->handle, SW_SHOWNORMAL);
    return true;
}

kg_window_t *kg_window_create(const char *title)
{
    kg_window_t *w = calloc(1, sizeof *w);
    if (w != NULL) {
        strncpy(w->title, title, sizeof w->title - 1);
        w->key = -1;
    }
    return w;
}

bool kg_window_show(kg_window_t *w, const uint8_t *bgr, int width, int height, size_t stride)
{
    const size_t row = (size_t)width * 3, padded = (row + 3) / 4 * 4;
    const size_t size = padded * (size_t)height;

    if (size > w->capacity) {
        uint8_t *larger = realloc(w->pixels, size);
        if (larger == NULL) {
            return false;
        }
        w->pixels = larger;
        w->capacity = size;
    }
    for (int y = 0; y < height; y++) {
        memcpy(w->pixels + padded * (size_t)y, bgr + stride * (size_t)y, row);
    }
    w->info.bmiHeader.biSize = sizeof w->info.bmiHeader;
    w->info.bmiHeader.biWidth = width;
    w->info.bmiHeader.biHeight = -height; /* negative: rows from top to bottom */
    w->info.bmiHeader.biPlanes = 1;
    w->info.bmiHeader.biBitCount = 24;
    w->info.bmiHeader.biCompression = BI_RGB;
    if (w->handle == NULL && !open_window(w, width, height)) {
        return false;
    }
    (void)InvalidateRect(w->handle, NULL, FALSE);
    (void)UpdateWindow(w->handle);
    return true;
}

int kg_window_poll_key(kg_window_t *w)
{
    MSG message;

    w->key = -1;
    while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE)) {
        (void)TranslateMessage(&message);
        (void)DispatchMessageA(&message);
    }
    return w->key;
}

void kg_window_destroy(kg_window_t *w)
{
    if (w != NULL) {
        if (w->handle != NULL) {
            (void)DestroyWindow(w->handle);
        }
        free(w->pixels);
        free(w);
    }
}
