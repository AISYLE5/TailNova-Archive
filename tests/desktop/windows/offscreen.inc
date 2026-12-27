// SPDX-License-Identifier: BSD-3-Clause
// Top-down 32-bit surface shared by the Direct2D layout and pixel tests.
struct Offscreen {
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap = nullptr;
    HGDIOBJ previous = nullptr;
    void* data = nullptr;
    BITMAPINFO info{};

    Offscreen(int width, int height) {
        require(dc, L"create offscreen DC");
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB};
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &data, nullptr, 0);
        if (bitmap) previous = SelectObject(dc, bitmap);
        if (!previous) {
            if (bitmap) DeleteObject(bitmap);
            DeleteDC(dc);
            require(false, L"create offscreen surface");
        }
    }
    Offscreen(const Offscreen&) = delete;
    Offscreen& operator=(const Offscreen&) = delete;
    ~Offscreen() {
        SelectObject(dc, previous);
        DeleteObject(bitmap);
        DeleteDC(dc);
    }
    const DWORD* pixels() const {
        GdiFlush();
        return static_cast<const DWORD*>(data);
    }
};
