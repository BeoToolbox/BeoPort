// C++ port of BeoMessageWindow.cs.
#include "BeoMessageWindow.h"

#include "DotNet.h"

#include <format>
#include <map>
#include <stdexcept>

namespace BeoIpcML {

namespace {

constexpr UINT WmClose = 0x0010;
constexpr UINT WmApp = 0x8000;
constexpr wchar_t ClassName[] = L"TBeoMessageWindow";

// C#: ConcurrentDictionary<nint, TBeoMessageWindow>.
std::mutex windowsLock;
std::map<HWND, TBeoMessageWindow*> windows;

std::mutex registerLock;
bool registered = false;

TBeoMessageWindow* Find(HWND window)
{
    std::lock_guard<std::mutex> lock(windowsLock);
    const auto it = windows.find(window);
    return it == windows.end() ? nullptr : it->second;
}

} // namespace

TBeoMessageWindow::~TBeoMessageWindow()
{
    Dispose();
}

void TBeoMessageWindow::Open()
{
    if (handle != nullptr)
        return;
    const auto instance = GetModuleHandleW(nullptr);
    {
        std::lock_guard<std::mutex> lock(registerLock);
        if (!registered)
        {
            WNDCLASSW windowClass{};
            windowClass.lpfnWndProc = &WindowProcedure;
            windowClass.hInstance = instance;
            windowClass.lpszClassName = ClassName;
            if (RegisterClassW(&windowClass) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
                throw std::logic_error(std::format("RegisterClass schlug fehl ({}).", GetLastError()));
            registered = true;
        }
    }
    const auto created = CreateWindowExW(0, ClassName, L"", 0, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    if (created == nullptr)
        throw std::logic_error(std::format("CreateWindowEx schlug fehl ({}).", GetLastError()));
    {
        std::lock_guard<std::mutex> lock(windowsLock);
        windows[created] = this;
    }
    handle = created;
}

void TBeoMessageWindow::Close()
{
    if (handle == nullptr)
        return;
    const auto window = handle;
    handle = nullptr;
    DestroyWindow(window);
    std::lock_guard<std::mutex> lock(windowsLock);
    windows.erase(window);
}

void TBeoMessageWindow::Run()
{
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0)
        DispatchMessageW(&message);
}

void TBeoMessageWindow::ProcessMessages()
{
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        DispatchMessageW(&message);
}

void TBeoMessageWindow::Post(std::function<void()> action)
{
    {
        std::lock_guard<std::mutex> lock(postedLock);
        posted.push_back(std::move(action));
    }
    PostMessageW(handle, WmApp, 0, 0);
}

void TBeoMessageWindow::Stop()
{
    PostMessageW(handle, WmClose, 0, 0);
}

LRESULT CALLBACK TBeoMessageWindow::WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    const auto self = Find(window);
    if (self == nullptr)
        return DefWindowProcW(window, message, wParam, lParam);

    // Like Application.HandleException: an exception in the handler is reported, the program keeps running
    // (an exception through the window procedure would end the .NET process).
    try
    {
        if (message == WmClose)
        {
            PostQuitMessage(0);
            return 0;
        }

        if (message == WmApp)
        {
            while (true)
            {
                std::function<void()> action;
                {
                    std::lock_guard<std::mutex> lock(self->postedLock);
                    if (self->posted.empty())
                        break;
                    action = std::move(self->posted.front());
                    self->posted.pop_front();
                }
                action();
            }
            return 0;
        }

        TMessage msg{message, wParam, lParam, 0};
        auto handled = false;
        if (self->OnMessage)
            self->OnMessage(msg, handled);
        if (handled)
            return msg.Result;

        if (self->OnForeignMessage)
        {
            if (const auto result = self->OnForeignMessage(message, wParam))
                return *result;
        }
    }
    catch (const std::exception& ex)
    {
        DotNet::ConsoleWriteLine(std::format("Exception: {}: {}", DotNet::TypeName(ex), ex.what()));
    }

    return DefWindowProcW(window, message, wParam, lParam);
}

} // namespace BeoIpcML
