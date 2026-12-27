// SPDX-License-Identifier: BSD-3-Clause
static void captureClient(HWND wnd, const wstring &file, DWORD creation = CREATE_NEW) {
    RedrawWindow(wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    RECT r{};
    require(GetClientRect(wnd, &r));
    auto screen = GetDC(wnd);
    require(screen);
    Finally release{[&] { ReleaseDC(wnd, screen); }};
    auto dc = CreateCompatibleDC(screen);
    require(dc);
    Finally cleanup{[&] { DeleteDC(dc); }};
    Payload png;
    auto bitmap = CreateCompatibleBitmap(screen, r.right, r.bottom);
    require(bitmap);
    png.bitmap = {bitmap, [](void *image) { DeleteObject(image); }};
    auto previous = SelectObject(dc, bitmap);
    require(previous);
    bool printed = PrintWindow(wnd, dc, PW_CLIENTONLY);
    SelectObject(dc, previous);
    require(printed);
    encodeImage(png);
    Handle output(
        CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, creation, FILE_ATTRIBUTE_NORMAL, nullptr));
    require(output);
    writeAll(output, png.png.data(), png.png.size());
}
