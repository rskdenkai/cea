#include <windows.h>
#include <winrt/base.h>
#include <MddBootstrap.h>
#include <WindowsAppSDK-VersionInfo.h>

#include "../../src/core/diag_log.h"

/* DISABLE_XAML_GENERATED_MAIN renames the generated entry point. Taking over
   wWinMain lets CEA install its crash filter and log the bootstrap HRESULT
   before any Windows App SDK code runs, so the launcher can tell a missing
   runtime from a Modern startup crash. */
int __stdcall wXamlGeneratedMain();

int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    /* MddBootstrapInitialize2 requires COM on the calling thread. */
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    cea::InstallCrashHandler();
    cea::DiagLogf("MODERN", "bootstrap begin");
    const PACKAGE_VERSION min_version{WINDOWSAPPSDK_RUNTIME_VERSION_UINT64};
    const HRESULT hr = ::MddBootstrapInitialize2(
        WINDOWSAPPSDK_RELEASE_MAJORMINOR,
        WINDOWSAPPSDK_RELEASE_VERSION_TAG_W,
        min_version,
        MddBootstrapInitializeOptions_None);
    if (FAILED(hr)) {
        cea::DiagLogf("MODERN", "bootstrap failed hr=0x%08lx",
                      static_cast<unsigned long>(hr));
        ::ExitProcess(static_cast<unsigned int>(hr));
    }
    cea::DiagLogf("MODERN", "bootstrap ok");
    const int result = wXamlGeneratedMain();
    ::MddBootstrapShutdown();
    return result;
}
