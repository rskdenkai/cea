#ifndef CEA_CORE_UAC_SIGN_H
#define CEA_CORE_UAC_SIGN_H

#include <string>

namespace cea {

struct UacSampleOptions {
  std::string display_name;
  std::string publisher;
  std::string icon_path;
  int icon_index;
  std::string file_name;
  bool sign;
  bool launch;

  UacSampleOptions() : icon_index(0), sign(false), launch(true) {}
};

struct UacSampleResult {
  std::string exe_path;
  std::string error;
  bool trusted;

  UacSampleResult() : trusted(false) {}
};

// UAC consent UI exists from Vista onwards.
bool IsUacSupported();

// Builds a requireAdministrator copy of CEA.exe with custom VERSIONINFO,
// optionally signed by a freshly generated self-signed code-signing key.
bool GenerateUacSample(const UacSampleOptions& options, UacSampleResult* result);

// Removes generated samples from the per-user temp folder; call on startup and shutdown.
void CleanupUacSamples();

// True when CEA can write LocalMachine\Root without an extra elevation prompt.
bool IsCeaElevated();

// Trusts the reusable signing certificate in the background when elevated.
void PrepareUacCertificate();

// Removes CEA's temporary signing certificates from the root / personal stores.
// Call on startup and shutdown; only certificates carrying our marker are touched.
void CleanupUacCertificates();

// Removes temporary certificates on a background timer, without relying on a clean shutdown.
void ScheduleUacCertificateCleanup();

// Vista+ without elevation: the admin hint and restart button must stay visible.
bool UacNeedsElevation();

// Starts an elevated copy of this front end, then retires the current instance
// (releasing the single-instance mutex) so the replacement can own the UI.
// "line" is the product line ("Win32" / "Relive" / "Modern") whose front end
// must come back; it is forwarded to the universal launcher when needed.
// Returns false only when elevation was refused or failed.
bool RestartSelfElevated(void* owner_hwnd, const wchar_t* line = nullptr,
                         const wchar_t* page = nullptr);

// The owner-drawn Win32/Relive window registers a hook to remove its tray icon
// and hide itself during an elevation handoff. Unused by the WinUI front end.
typedef void (*ElevationHandoffHook)(void* hwnd);
void SetElevationHandoffHook(ElevationHandoffHook hook);

// Signs one PE file with a self-signed CN=rskdenkai code-signing certificate.
bool SignExecutable(const std::string& exe_path, const std::string& publisher,
                    std::string* error);

}

#endif
