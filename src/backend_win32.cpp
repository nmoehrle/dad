/*
 * Copyright (C) 2018, Nils Moehrle
 * All rights reserved.
 *
 * This software may be modified and distributed under the terms
 * of the BSD 3-Clause license. See the LICENSE.txt file for details.
 */

#include "backend.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objidl.h>
#include <oleidl.h>
#include <shlobj.h>

#include <cwchar>
#include <string>
#include <vector>

namespace {

std::wstring toWide(const std::string &s)
{
    if (s.empty())
    {
        return std::wstring();
    }
    int size = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring result(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), result.data(), size);
    return result;
}

/* Minimal IDropSource: keeps the drag alive while the left button is held
 * and lets the OS pick the default cursor feedback. */
class DropSource : public IDropSource
{
    LONG refCount = 1;

public:
    HRESULT __stdcall QueryInterface(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IDropSource)
        {
            *ppv = this;
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG __stdcall AddRef() override { return InterlockedIncrement(&refCount); }

    ULONG __stdcall Release() override
    {
        LONG remaining = InterlockedDecrement(&refCount);
        if (remaining == 0)
        {
            delete this;
        }
        return remaining;
    }

    HRESULT __stdcall QueryContinueDrag(BOOL escapePressed, DWORD keyState) override
    {
        if (escapePressed)
        {
            return DRAGDROP_S_CANCEL;
        }
        if (!(keyState & MK_LBUTTON))
        {
            return DRAGDROP_S_DROP;
        }
        return S_OK;
    }

    HRESULT __stdcall GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
};

/* Minimal IDataObject exposing a single CF_HDROP (file list) format. */
class DataObject : public IDataObject
{
    LONG refCount = 1;
    FORMATETC format;
    HGLOBAL hGlobal = nullptr;

public:
    explicit DataObject(const std::vector<std::filesystem::path> &paths)
    {
        format = { CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };

        std::vector<std::wstring> widePaths;
        size_t bufSize = sizeof(DROPFILES) + 2 * sizeof(wchar_t);
        for (const auto &path : paths)
        {
            widePaths.push_back(path.wstring());
            bufSize += (widePaths.back().size() + 1) * sizeof(wchar_t);
        }

        hGlobal = GlobalAlloc(GHND, bufSize);
        if (!hGlobal)
        {
            return;
        }

        auto *dropFiles = static_cast<DROPFILES *>(GlobalLock(hGlobal));
        if (!dropFiles)
        {
            GlobalFree(hGlobal);
            hGlobal = nullptr;
            return;
        }
        dropFiles->pFiles = sizeof(DROPFILES);
        dropFiles->fWide = TRUE;

        auto *dest = reinterpret_cast<wchar_t *>(reinterpret_cast<BYTE *>(dropFiles) + sizeof(DROPFILES));
        for (const auto &wide : widePaths)
        {
            wcscpy_s(dest, wide.size() + 1, wide.c_str());
            dest += wide.size() + 1;
        }
        // Terminate the list with two NUL characters, as CF_HDROP requires.
        dest[0] = L'\0';
        dest[1] = L'\0';

        GlobalUnlock(hGlobal);
    }

    ~DataObject()
    {
        if (hGlobal)
        {
            GlobalFree(hGlobal);
        }
    }

    HRESULT __stdcall QueryInterface(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IDataObject)
        {
            *ppv = this;
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG __stdcall AddRef() override { return InterlockedIncrement(&refCount); }

    ULONG __stdcall Release() override
    {
        LONG remaining = InterlockedDecrement(&refCount);
        if (remaining == 0)
        {
            delete this;
        }
        return remaining;
    }

    HRESULT __stdcall GetData(FORMATETC *requested, STGMEDIUM *medium) override
    {
        if (requested->cfFormat != CF_HDROP || !(requested->tymed & TYMED_HGLOBAL))
        {
            return DV_E_FORMATETC;
        }

        medium->tymed = TYMED_HGLOBAL;
        medium->pUnkForRelease = nullptr;
        medium->hGlobal = static_cast<HGLOBAL>(OleDuplicateData(hGlobal, CF_HDROP, 0));
        return medium->hGlobal ? S_OK : E_OUTOFMEMORY;
    }

    HRESULT __stdcall GetDataHere(FORMATETC *, STGMEDIUM *) override { return E_NOTIMPL; }

    HRESULT __stdcall QueryGetData(FORMATETC *requested) override
    {
        return requested->cfFormat == CF_HDROP ? S_OK : DV_E_FORMATETC;
    }

    HRESULT __stdcall GetCanonicalFormatEtc(FORMATETC *, FORMATETC *out) override
    {
        out->ptd = nullptr;
        return DATA_S_SAMEFORMATETC;
    }

    HRESULT __stdcall SetData(FORMATETC *, STGMEDIUM *, BOOL) override { return E_NOTIMPL; }

    HRESULT __stdcall EnumFormatEtc(DWORD direction, IEnumFORMATETC **result) override
    {
        if (direction != DATADIR_GET)
        {
            *result = nullptr;
            return E_NOTIMPL;
        }
        return SHCreateStdEnumFmtEtc(1, &format, result);
    }

    HRESULT __stdcall DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }

    HRESULT __stdcall DUnadvise(DWORD) override { return E_NOTIMPL; }

    HRESULT __stdcall EnumDAdvise(IEnumSTATDATA **) override { return OLE_E_ADVISENOTSUPPORTED; }
};

/* Per-window state, handed in via CreateWindowExW's lpParam and stashed in
 * GWLP_USERDATA on WM_NCCREATE, so WndProc needs no global/static state. */
struct WindowState
{
    const FileSelection *selection;
};

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_NCCREATE)
    {
        auto *createStruct = reinterpret_cast<CREATESTRUCTW *>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(createStruct->lpCreateParams));
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    auto *state = reinterpret_cast<WindowState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg)
    {
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rect;
        GetClientRect(hwnd, &rect);
        SetBkMode(hdc, TRANSPARENT);
        const std::wstring label = toWide(state->selection->label);
        DrawTextW(hdc, label.c_str(), -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
    {
        auto *dataObject = new DataObject(state->selection->paths);
        auto *dropSource = new DropSource();

        DWORD effect = 0;
        DoDragDrop(dataObject, dropSource, DROPEFFECT_COPY | DROPEFFECT_LINK, &effect);

        dataObject->Release();
        dropSource->Release();
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int runBackend(int, char **, const FileSelection &selection)
{
    WindowState state{ &selection };

    OleInitialize(nullptr);

    HINSTANCE hInstance = GetModuleHandleW(nullptr);

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"DadWindow";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassW(&wc);

    const std::wstring label = toWide(selection.label);
    HWND hwnd = CreateWindowExW(0, L"DadWindow", label.c_str(), WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 160, 80, nullptr, nullptr, hInstance, &state);

    if (!hwnd)
    {
        OleUninitialize();
        return 1;
    }

    ShowWindow(hwnd, SW_SHOW);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    OleUninitialize();
    return static_cast<int>(msg.wParam);
}
