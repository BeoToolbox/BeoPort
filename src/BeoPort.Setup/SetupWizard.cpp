// C++ port of SetupWizard.cs (Win32 window with child controls instead of WinForms).
#include "SetupWizard.h"

#include "Installer.h"
#include "SetupError.h"

#include <windows.h>
#include <shobjidl.h>
#include <shlobj.h>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace BeoPortSetup::SetupWizard {

namespace {

constexpr wchar_t Title[] = L"BeoPort Setup";
constexpr int IdBack = 101, IdNext = 102, IdCancel = 103, IdBrowseExe = 104, IdBrowseDir = 105, IdModeInstall = 106, IdModeDriver = 107;
constexpr UINT WmLog = WM_APP + 1, WmDone = WM_APP + 2;
constexpr int PageMode = 0, PageExe = 1, PageTarget = 2, PageInstall = 3, PageDone = 4, PageCount = 5;
constexpr COLORREF DarkRed = RGB(139, 0, 0);

std::wstring WindowText(HWND window)
{
    std::wstring text(static_cast<size_t>(GetWindowTextLengthW(window)) + 1, L'\0');
    text.resize(static_cast<size_t>(GetWindowTextW(window, text.data(), static_cast<int>(text.size()))));
    return text;
}

bool FileExists(const std::wstring& path)
{
    const auto attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::wstring Widen(const char* text)
{
    const int length = MultiByteToWideChar(CP_ACP, 0, text, -1, nullptr, 0);
    std::wstring result(static_cast<size_t>(length > 0 ? length : 1), L'\0');
    MultiByteToWideChar(CP_ACP, 0, text, -1, result.data(), length);
    result.resize(result.size() - 1);
    return result;
}

class Wizard
{
public:
    explicit Wizard(HINSTANCE instance) : instance(instance) {}

    int Run()
    {
        WNDCLASSEXW wc{sizeof wc};
        wc.lpfnWndProc = Proc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
        wc.lpszClassName = L"BeoPortSetupWizard";
        RegisterClassExW(&wc);

        dpi = GetDpiForSystem();
        const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        const DWORD exStyle = WS_EX_CONTROLPARENT;
        RECT rect{0, 0, S(560), S(360)};
        AdjustWindowRectExForDpi(&rect, style, FALSE, exStyle, dpi);
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        const int width = rect.right - rect.left, height = rect.bottom - rect.top;
        window = CreateWindowExW(exStyle, wc.lpszClassName, Title, style, work.left + (work.right - work.left - width) / 2,
            work.top + (work.bottom - work.top - height) / 2, width, height, nullptr, nullptr, instance, this);
        if (window == nullptr)
            return 1;
        ShowWindow(window, SW_SHOWNORMAL);

        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0)
        {
            if (!IsDialogMessageW(window, &msg))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        DeleteObject(font);
        DeleteObject(titleFont);
        return 0;
    }

private:
    HINSTANCE instance;
    HWND window = nullptr;
    UINT dpi = 96;
    HFONT font = nullptr;
    HFONT titleFont = nullptr;
    std::vector<HWND> pages[PageCount];
    HWND back = nullptr, next = nullptr, cancel = nullptr;
    HWND modeInstall = nullptr, modeDriver = nullptr;
    HWND setupExe = nullptr, targetDir = nullptr, logBox = nullptr, doneText = nullptr, driver = nullptr;
    std::vector<HWND> redTexts;
    int page = 0;
    bool busy = false;
    bool driverOnly = false;
    std::thread worker;
    std::optional<Installer> installer;
    std::optional<std::wstring> error;

    int S(int value) const { return MulDiv(value, static_cast<int>(dpi), 96); }

    static LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            auto* self = static_cast<Wizard*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->window = hwnd;
        }
        auto* self = reinterpret_cast<Wizard*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        return self != nullptr ? self->Handle(message, wParam, lParam) : DefWindowProcW(hwnd, message, wParam, lParam);
    }

    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_CREATE:
            Create();
            return 0;
        case WM_COMMAND:
            if (HIWORD(wParam) == BN_CLICKED)
                Command(LOWORD(wParam));
            return 0;
        case WM_CTLCOLORSTATIC:
        {
            const auto dc = reinterpret_cast<HDC>(wParam);
            const auto control = reinterpret_cast<HWND>(lParam);
            SetBkColor(dc, GetSysColor(COLOR_BTNFACE));
            SetTextColor(dc, std::find(redTexts.begin(), redTexts.end(), control) != redTexts.end() ? DarkRed : GetSysColor(COLOR_WINDOWTEXT));
            return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));
        }
        case WmLog:
            Append(*reinterpret_cast<const std::wstring*>(lParam));
            return 0;
        case WmDone:
            Done();
            return 0;
        case WM_CLOSE:
            if (!busy)
                DestroyWindow(window);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(window, message, wParam, lParam);
        }
    }

    HWND Control(int pageIndex, const wchar_t* className, const wchar_t* text, DWORD style, DWORD exStyle, int x, int y, int width, int height,
        int id = 0, HFONT controlFont = nullptr)
    {
        const HWND control = CreateWindowExW(exStyle, className, text, WS_CHILD | style, S(x), S(y), S(width), S(height), window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(controlFont != nullptr ? controlFont : font), FALSE);
        if (pageIndex >= 0)
            pages[pageIndex].push_back(control);
        return control;
    }

    // Height (in 96-dpi units) of a wrapped text of the given width.
    int TextHeight(const wchar_t* text, HFONT textFont, int width) const
    {
        const HDC dc = GetDC(window);
        const auto old = SelectObject(dc, textFont);
        RECT rect{0, 0, S(width), 0};
        DrawTextW(dc, text, -1, &rect, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, old);
        ReleaseDC(window, dc);
        return MulDiv(rect.bottom, 96, static_cast<int>(dpi)) + 1;
    }

    // Page: title, optional text; returns the y position for the page's controls (FlowLayoutPanel, padding 16).
    int Page(int index, const wchar_t* title, const wchar_t* text)
    {
        int y = 19;
        const int titleHeight = TextHeight(title, titleFont, 520);
        Control(index, L"STATIC", title, SS_LEFT | SS_NOPREFIX, 0, 19, y, 520, titleHeight, 0, titleFont);
        y += titleHeight + 3;
        if (*text != 0)
        {
            const int height = TextHeight(text, font, 520);
            Control(index, L"STATIC", text, SS_LEFT | SS_NOPREFIX, 0, 19, y + 8, 520, height);
            y += 8 + height + 8;
        }
        return y + 3;
    }

    HWND Label(int index, const wchar_t* text, int x, int& y, int width, bool red = false)
    {
        const int height = TextHeight(text, font, width);
        const HWND label = Control(index, L"STATIC", text, SS_LEFT | SS_NOPREFIX, 0, x, y, width, height);
        if (red)
            redTexts.push_back(label);
        y += height + 6;
        return label;
    }

    void Create()
    {
        NONCLIENTMETRICSW metrics{sizeof metrics};
        SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0, dpi);
        font = CreateFontIndirectW(&metrics.lfMessageFont);
        LOGFONTW bold = metrics.lfMessageFont;
        bold.lfHeight = -MulDiv(12, static_cast<int>(dpi), 72);
        bold.lfWeight = FW_BOLD;
        titleFont = CreateFontIndirectW(&bold);

        // Page 1 (C++ port): mode.
        int y = Page(PageMode, L"1. Choose setup", L"Choose what this setup should set up.");
        modeInstall = Control(PageMode, L"BUTTON", L"Install BeoPort software", BS_AUTORADIOBUTTON | WS_TABSTOP | WS_GROUP, 0, 19, y, 520, 20, IdModeInstall);
        y += 22;
        Label(PageMode, L"Extracts your own beoport.exe, installs the B&O software with the rebuilt BeoIpcML.exe "
            L"and optionally sets up the USB driver.", 37, y, 502);
        y += 6;
        modeDriver = Control(PageMode, L"BUTTON", L"Set up USB driver only", BS_AUTORADIOBUTTON, 0, 19, y, 520, 20, IdModeDriver);
        y += 22;
        Label(PageMode, L"Binds the connected box to the Windows WinUSB driver. The B&O software is not "
            L"changed, no beoport.exe is needed.", 37, y, 502);
        Label(PageMode, L"The box must be connected to USB now.", 37, y, 502, true);
        SendMessageW(modeInstall, BM_SETCHECK, BST_CHECKED, 0);

        y = Page(PageExe, L"2. Choose B&O setup",
            L"Choose your own beoport.exe (the original setup from Bang & Olufsen).\r\n"
            L"The B&O files are extracted from it; this setup contains no B&O files itself.");
        setupExe = Control(PageExe, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP | WS_GROUP, WS_EX_CLIENTEDGE, 19, y, 420, 23);
        Control(PageExe, L"BUTTON", L"Browse …", BS_PUSHBUTTON | WS_TABSTOP, 0, 19, y + 29, 110, 25, IdBrowseExe);

        std::wstring target;
        PWSTR programFiles = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFilesX86, 0, nullptr, &programFiles)))
            target = (std::filesystem::path(programFiles) / L"Bang & Olufsen\\BeoPort").wstring();
        CoTaskMemFree(programFiles);
        y = Page(PageTarget, L"3. Destination folder",
            L"Note: BeoIpcML.exe is replaced by the rebuild, mlsrv.dll and mlsrvcontrol.dll are added.\r\n"
            L"The original stays in the folder as BeoIpcML.exe.original.");
        targetDir = Control(PageTarget, L"EDIT", target.c_str(), ES_AUTOHSCROLL | WS_TABSTOP | WS_GROUP, WS_EX_CLIENTEDGE, 19, y, 420, 23);
        Control(PageTarget, L"BUTTON", L"Browse …", BS_PUSHBUTTON | WS_TABSTOP, 0, 19, y + 29, 110, 25, IdBrowseDir);
        y += 29 + 25 + 3 + 12;
        driver = Control(PageTarget, L"BUTTON", L"Set up USB driver (WinUSB) for the box", BS_AUTOCHECKBOX | WS_TABSTOP, 0, 19, y, 520, 20);
        SendMessageW(driver, BM_SETCHECK, BST_CHECKED, 0);
        y += 23;
        Label(PageTarget, L"The box must be connected to USB now.", 19, y, 520, true);

        y = Page(PageInstall, L"4. Installation", L"");
        logBox = Control(PageInstall, L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 19, y, 520, 240);
        SendMessageW(logBox, EM_SETLIMITTEXT, 0, 0);

        y = Page(PageDone, L"5. Finished", L"");
        doneText = Control(PageDone, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, 19, y, 520, 240);

        // Buttons at the bottom right (FlowLayoutPanel RightToLeft: cancel, next, back).
        cancel = Control(-1, L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP | WS_VISIBLE, 0, 459, 326, 90, 23, IdCancel);
        next = Control(-1, L"BUTTON", L"Next >", BS_PUSHBUTTON | WS_TABSTOP | WS_VISIBLE, 0, 363, 326, 90, 23, IdNext);
        back = Control(-1, L"BUTTON", L"< Back", BS_PUSHBUTTON | WS_TABSTOP | WS_VISIBLE, 0, 267, 326, 90, 23, IdBack);
        // Tab order: page controls first, then back, next, cancel.
        SetWindowPos(next, back, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(cancel, next, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

        const auto beside = (std::filesystem::path(Installer::BaseDirectory()) / L"beoport.exe").wstring();
        if (FileExists(beside))
            SetWindowTextW(setupExe, beside.c_str());
        Show(PageMode);
    }

    void Show(int index)
    {
        page = index;
        for (int i = 0; i < PageCount; i++)
            for (const auto control : pages[i])
                ShowWindow(control, i == index ? SW_SHOW : SW_HIDE);
        EnableWindow(back, index == PageExe || index == PageTarget);
        const wchar_t* nextText = L"Next >";
        if (index == PageMode && driverOnly)
            nextText = L"Set up";
        else if (index == PageTarget)
            nextText = L"Install";
        else if (index == PageDone)
            nextText = L"Close";
        SetWindowTextW(next, nextText);
        EnableWindow(next, index != PageInstall);
        EnableWindow(cancel, index < PageInstall);
        SetFocus(index == PageInstall ? logBox : next);
    }

    void Command(int id)
    {
        switch (id)
        {
        case IdBack:
            Show(page == PageTarget ? PageExe : PageMode);
            break;
        case IdNext:
            Next();
            break;
        case IdCancel:
            SendMessageW(window, WM_CLOSE, 0, 0);
            break;
        case IdBrowseExe:
            Browse(setupExe, true);
            break;
        case IdBrowseDir:
            Browse(targetDir, false);
            break;
        case IdModeInstall:
        case IdModeDriver:
            driverOnly = SendMessageW(modeDriver, BM_GETCHECK, 0, 0) == BST_CHECKED;
            Show(PageMode);
            SetFocus(id == IdModeDriver ? modeDriver : modeInstall);
            break;
        default:
            break;
        }
    }

    void Browse(HWND box, bool file)
    {
        IFileOpenDialog* dialog = nullptr;
        if (FAILED(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
            return;
        const auto current = WindowText(box);
        DWORD options = 0;
        dialog->GetOptions(&options);
        if (file)
        {
            const COMDLG_FILTERSPEC filter{L"B&O-Setup (beoport.exe)", L"*.exe"};
            dialog->SetFileTypes(1, &filter);
            dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
            const auto path = std::filesystem::path(current);
            IShellItem* folder = nullptr;
            if (path.has_parent_path() && SUCCEEDED(SHCreateItemFromParsingName(path.parent_path().c_str(), nullptr, IID_PPV_ARGS(&folder))))
            {
                dialog->SetFolder(folder);
                folder->Release();
            }
            dialog->SetFileName(path.filename().c_str());
        }
        else
        {
            dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
            IShellItem* folder = nullptr;
            if (SUCCEEDED(SHCreateItemFromParsingName(current.c_str(), nullptr, IID_PPV_ARGS(&folder))))
            {
                dialog->SetFolder(folder);
                folder->Release();
            }
        }
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->Show(window)) && SUCCEEDED(dialog->GetResult(&item)))
        {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
                SetWindowTextW(box, path);
            CoTaskMemFree(path);
            item->Release();
        }
        dialog->Release();
    }

    void Next()
    {
        switch (page)
        {
        case PageMode:
            if (driverOnly)
                Start();
            else
                Show(PageExe);
            break;
        case PageExe:
            if (!FileExists(WindowText(setupExe)))
            {
                MessageBoxW(window, L"The file was not found.", Title, MB_OK);
                return;
            }
            Show(PageTarget);
            break;
        case PageTarget:
            Start();
            break;
        case PageDone:
            SendMessageW(window, WM_CLOSE, 0, 0);
            break;
        default:
            break;
        }
    }

    void Start()
    {
        Show(PageInstall);
        busy = true;
        error.reset();
        const HWND target = window;
        installer.emplace(WindowText(setupExe), WindowText(targetDir), SendMessageW(driver, BM_GETCHECK, 0, 0) == BST_CHECKED,
            [target](const std::wstring& line) { SendMessageW(target, WmLog, 0, reinterpret_cast<LPARAM>(&line)); });
        worker = std::thread([this, target] {
            try
            {
                if (driverOnly)
                    installer->InstallDriver();
                else
                    installer->Run();
            }
            catch (const SetupError& ex)
            {
                error = ex.message;
            }
            catch (const std::exception& ex)
            {
                error = Widen(ex.what());
            }
            if (error)
            {
                const std::wstring line = L"Error: " + *error;
                SendMessageW(target, WmLog, 0, reinterpret_cast<LPARAM>(&line));
            }
            PostMessageW(target, WmDone, 0, 0);
        });
    }

    void Append(const std::wstring& line)
    {
        const auto length = GetWindowTextLengthW(logBox);
        SendMessageW(logBox, EM_SETSEL, length, length);
        SendMessageW(logBox, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>((line + L"\r\n").c_str()));
    }

    void Done()
    {
        worker.join();
        busy = false;
        const auto log = WindowText(logBox);
        const std::wstring what = driverOnly ? L"The setup" : L"The installation";
        const auto text = !error
            ? what + L" is complete.\r\n" + installer->DriverStatus + L"\r\n\r\n" + log
            : what + L" failed:\r\n" + *error + L"\r\n\r\n" + log;
        SetWindowTextW(doneText, text.c_str());
        Show(PageDone);
    }
};

} // namespace

int Run(HINSTANCE instance)
{
    Wizard wizard(instance);
    return wizard.Run();
}

} // namespace BeoPortSetup::SetupWizard
