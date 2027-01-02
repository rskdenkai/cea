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
  // Optional output folder for any sample (empty = temp CEA_UAC folder).
  std::string output_dir;
  // Command line shown by the consent UI; empty means no arguments at all.
  std::string parameters;
  bool sign;
  bool launch;
  // Ask the real consent.exe for its red "program blocked" refusal.
  bool blocked_prompt;

  UacSampleOptions()
      : icon_index(0), sign(false), launch(true), blocked_prompt(false) {}
};

struct UacSampleResult {
  std::string exe_path;
  std::string error;
  bool trusted;

  UacSampleResult() : trusted(false) {}
};

// UAC consent UI exists from Vista onwards.
bool IsUacSupported();

/*
 Generated samples carry this stamp in the PE OptionalHeader's reserved
 Win32VersionValue field. The launcher checks the stamp instead of relying on
 "--cea-uac-sample=1", so lpParameters can stay empty (no visible arguments).
*/
const unsigned int kUacSampleStamp = 0x43454155;  // "CEAU"

bool GenerateUacSample(const UacSampleOptions& options, UacSampleResult* result);

void CleanupUacSamples();

bool IsCeaElevated();

void PrepareUacCertificate();

void CleanupUacCertificates();

void ScheduleUacCertificateCleanup();

// Vista+ without elevation: the admin hint and restart button must stay visible.
bool UacNeedsElevation();

/*
 Starts an elevated copy of this front end, then retires the current instance
 (releasing the single-instance mutex) so the replacement can own the UI.
 "line" is the product line ("Win32" / "Relive" / "Modern") whose front end
 must come back; it is forwarded to the universal launcher when needed.
 Returns false only when elevation was refused or failed.
*/
bool RestartSelfElevated(void* owner_hwnd, const wchar_t* line = nullptr,
                         const wchar_t* page = nullptr);

typedef void (*ElevationHandoffHook)(void* hwnd);
void SetElevationHandoffHook(ElevationHandoffHook hook);

bool SignExecutable(const std::string& exe_path, const std::string& publisher,
                    std::string* error);

}

#endif
