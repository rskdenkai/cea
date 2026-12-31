#include "pch.h"
#include "App.xaml.h"
#include "MainWindow.xaml.h"
#include "../../src/core/diag_log.h"
#include "../../src/core/single_instance.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;


namespace winrt::CEA_modern::implementation
{
    App::App()
    {

#if defined _DEBUG && !defined DISABLE_XAML_GENERATED_BREAK_ON_UNHANDLED_EXCEPTION
        UnhandledException([](IInspectable const&, UnhandledExceptionEventArgs const& e)
        {
            if (IsDebuggerPresent())
            {
                auto errorMessage = e.Message();
                __debugbreak();
            }
        });
#endif
    }

    void App::OnLaunched([[maybe_unused]] LaunchActivatedEventArgs const& e)
    {
        cea::InstallCrashHandler();
        cea::WaitForPredecessor();
        cea::DiagLogf("MODERN", "OnLaunched cmd=%ls", ::GetCommandLineW());
        if (!cea::AcquireSingleInstance(L"Modern")) {
            cea::DiagLogf("MODERN", "single instance busy");
            // An elevated replacement waits briefly for the retiring instance's mutex.
            const wchar_t* cmd = ::GetCommandLineW();
            if (cmd && ::wcsstr(cmd, L"--cea-elevated-restart=1") &&
                cea::WaitForSingleInstance(L"Modern", 5000)) {
                window = make<MainWindow>();
                window.Activate();
                return;
            }
            cea::ActivateExistingInstance(L"Modern");
            ::ExitProcess(0);
            return;
        }
        window = make<MainWindow>();
        window.Activate();
    }
}
