#include "app.h"

#include "../core/capture_win.h"
#include "../core/capture_naming.h"
#include "../core/compose_pipeline.h"
#include "../core/desktop_icon_flow_win.h"
#include "../core/desktop_icons_win.h"
#include "../core/os_version.h"
#include "../core/app_user_model_id.h"
#include "../core/aumid_registry.h"
#include "../core/config.h"
#include "../core/dialog_api_win.h"
#include "../core/dialog_custom_win.h"
#include "../core/special_dialog_win.h"
#include "../core/text_io.h"
#include "../core/toast_xml.h"
#include "../core/uac_sign.h"
#include "../core/ui_keys.h"
#include "../core/window_capture_win.h"
#include "../core/ui_models.h"
#include "../core/win_text.h"
#include "message_box.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

namespace cea {
namespace reliveex {
namespace {

void Note(std::string* diagnostic, const char* text) {
  if (diagnostic) {
    if (!diagnostic->empty()) diagnostic->append("; ");
    diagnostic->append(text);
  }
}

void Trace(const std::wstring& text) { ::OutputDebugStringW(text.c_str()); }

std::string ValueOrLocale(const std::string& value, const LocaleTable& table,
                          const char* key) {
  return value.empty() ? table.Get(key) : value;
}

DialogContent DialogFromConfig(const AppConfig& config, const LocaleTable& table) {
  DialogContent dialog = DefaultDialogContent();
  dialog.title = LocalizedText::FromText(
      ValueOrLocale(config.dialog_title, table, keys::kDialogTitle));
  dialog.instruction = LocalizedText::FromText(
      ValueOrLocale(config.dialog_instruction, table, keys::kDialogInstruction));
  dialog.content = LocalizedText::FromText(
      ValueOrLocale(config.dialog_content, table, keys::kDialogContent));
  dialog.icon_flags = DialogIconFlags(config.dialog_icon);
  dialog.button_flags = DialogButtonFlags(config.dialog_buttons);
  return dialog;
}

}

OsVersion ReadReliveExOsVersion(std::string* diagnostic) {
  OSVERSIONINFOW info;
  ZeroMemory(&info, sizeof(info));
  info.dwOSVersionInfoSize = sizeof(info);
  if (!::GetVersionExW(&info)) {
    Note(diagnostic, "GetVersionExW failed");
    return OsVersion();
  }
  return OsVersion(static_cast<unsigned int>(info.dwMajorVersion),
                   static_cast<unsigned int>(info.dwMinorVersion),
                   static_cast<unsigned int>(info.dwBuildNumber),
                   static_cast<unsigned int>(info.dwPlatformId));
}

ReliveExApp::ReliveExApp() : window_(0) {}

Status ReliveExApp::Bootstrap(const std::string& locale_root,
                            const std::string& config_path,
                            const OsVersion& version, int argc, char** argv,
                            std::string* diagnostic) {
  version_ = version;
  locale_root_ = locale_root;
  config_path_ = config_path;
  if (diagnostic) diagnostic->clear();

  std::string err;
  if (!LoadConfig(config_path, &config_, &err)) {
    Note(diagnostic, "config not found, using defaults");
  }
  ApplyCommandLine(argc, argv, &config_);
  if (!IsSupportedLanguage(config_.language)) {
    config_.language = "auto";
    Note(diagnostic, "unsupported language, fallback auto (follow system)");
  }

  const std::string path = JoinPath(locale_root, LocaleFileName(config_.language));
  if (!locale_.LoadFromFile(path, &err)) {
    Note(diagnostic, "locale load failed, fallback en-US");
    const std::string fallback = JoinPath(locale_root, LocaleFileName("en-US"));
    if (!locale_.LoadFromFile(fallback, &err)) {
      return Status::Error(keys::kLogErrorLocaleFile, path);
    }
    config_.language = "en-US";
  }
  if (!locale_.Has(keys::kAppDescription) || !locale_.Has(keys::kLogErrorGeneric)) {
    return Status::Error(keys::kLogErrorLocaleKey, std::string(keys::kAppBrand));
  }
  cea::ApplyOutputPolicy(config_);
  return Status::Ok();
}

void ReliveExApp::SetStatus(const std::string& text) {
  if (window_) {
    window_->SetStatus(text);
  } else {
    Trace(Utf8ToWide(text));
  }
}

void ReliveExApp::OnCaptureNow() {
  if (config_.capture_target == "desktop_icons") {
    const unsigned int delay = config_.desktop_icons_delay_ms;
    SetStatus(locale_.Format(keys::kLogCaptureWait,
                             std::to_string(delay / 1000)));
    std::string produced, diag;
    const Status captured = CaptureDesktopIconsWithTray(
        window_ ? window_->NativeHandle() : 0, 0, config_.output_dir,
        config_.output_name, delay, &produced, &diag, true, false,
        config_.desktop_text_shadow &&
        cea::caps::HasDesktopIconTextShadow(version_));
    if (captured.ok) {
      SetStatus(locale_.Format(keys::kLogSaved, produced));
      SetStatus(locale_.Get(keys::kLogCaptureDone));
    } else {
      if (!diag.empty()) SetStatus(diag);
      if (captured.error_key != 0)
        SetStatus(locale_.Format(captured.error_key, captured.detail));
      else
        SetStatus(locale_.Get(keys::kLogErrorCaptureFailed));
    }
    return;
  }

  std::string produced;
  std::string diag;
  WindowShotOptions shot_options = config_.window_shot;
  shot_options.include_cea_window = config_.keep_cea_visible;
  WindowShotResult shot;
  const Status captured = config_.capture_target == "screen"
      ? CaptureToPng(config_.output_dir, config_.output_name, false,
                     &produced, &diag)
      : CaptureWindowVariants(config_.output_dir, config_.output_name,
                              cea::PickCaptureTarget(config_.keep_cea_visible),
                              shot_options, &shot, &diag);
  if (captured.ok && produced.empty()) produced = shot.primary_path;
  if (captured.ok) {
    SetStatus(locale_.Format(keys::kLogSaved, produced));
    SetStatus(locale_.Get(keys::kLogCaptureDone));
  } else if (captured.error_key != 0) {
    SetStatus(locale_.Format(captured.error_key, captured.detail));
  } else {
    SetStatus(locale_.Get(keys::kLogErrorGeneric));
  }
}

void ReliveExApp::OnCompose() {
  if (!cea::ComposeConfigured(config_)) {
    SetStatus(locale_.Get(keys::kLogErrorCompose));
    return;
  }
  std::string produced;
  std::string diag;
  const cea::Status composed =
      cea::RunComposePipeline(cea::MakeComposeOptions(config_), &produced, &diag);
  if (composed.ok) {
    SetStatus(locale_.Format(keys::kLogSaved, produced));
  } else if (composed.error_key != 0) {
    SetStatus(locale_.Format(composed.error_key, composed.detail));
  } else {
    SetStatus(locale_.Get(keys::kLogErrorGeneric));
  }
}

void ReliveExApp::OnPreviewDialog() {
  void* parent = window_ ? window_->NativeHandle() : 0;
  std::string diag;
  if (config_.dialog_mode == "special") {
    // Only BSOD is available here: stopped needs Vista+ TaskDialog, winver needs the Win2000 shell.
    const Status special = cea::ShowSpecialDialog(
        config_, locale_, parent, version_, &diag);
    if (!special.ok) SetStatus(locale_.Get(keys::kLogUnsupportedOs));
    return;
  }
  const DialogContent content = DialogFromConfig(config_, locale_);
  Status dialog;
  const bool custom_dialog =
      config_.dialog_icon == "custom" ||
      config_.dialog_title_icon_kind == "custom" ||
      config_.dialog_body_icon_kind == "custom" ||
      !config_.dialog_custom.font_face.empty() ||
      config_.dialog_custom.font_size > 0;
  if (custom_dialog) {
    dialog = cea::ShowCustomDialog(config_.dialog_custom, content, locale_,
                                   parent, &diag);
  } else if (config_.dialog_type == "TaskDialog" ||
      config_.dialog_type == "TaskDialogIndirect") {
    int button = 0;
    dialog = ShowLegacyDialog(content, locale_, parent, &button);
  } else {
    dialog = cea::ShowDialogApi(config_.dialog_type, content,
                                locale_, parent, version_, &diag);
  }
  if (!dialog.ok) SetStatus(locale_.Get(keys::kLogErrorDialogUnsupported));
}

void ReliveExApp::OnPreviewToast() {
  OnRegisterAppIdentity();
  OnShowNotification();
}

void ReliveExApp::OnRegisterAppIdentity() {
  if (config_.toast.aumid.empty()) return;
  std::string diag;
  SetExplicitAppUserModelId(config_.toast.aumid, &diag);
  const Status identity = RegisterAppIdentity(config_.toast, &diag);
  SetStatus(identity.ok
                ? locale_.Format(keys::kLogAumidRegistered, config_.toast.aumid)
                : locale_.Format(keys::kLogErrorAumid, diag));
}

void ReliveExApp::OnUnregisterAppIdentities() {
  std::string diag;
  const unsigned int removed = UnregisterUserAppIdentities(&diag);
  SetStatus(locale_.Format(keys::kLogAumidCleared, std::to_string(removed)));
}

void ReliveExApp::OnExportToastXml() {
  if (!config_.toast.aumid.empty()) {
    std::string diag;
    const Status identity = RegisterAppIdentity(config_.toast, &diag);
    SetStatus(identity.ok
                  ? locale_.Format(keys::kLogAumidRegistered, config_.toast.aumid)
                  : locale_.Format(keys::kLogErrorAumid, diag));
  }
  ToastRegions regions = config_.toast;
  regions.title = ValueOrLocale(regions.title, locale_, keys::kToastTitle);
  regions.body = ValueOrLocale(regions.body, locale_, keys::kToastBody);
  regions.source = ValueOrLocale(regions.source, locale_, keys::kToastSourceLabel);
  std::string xml;
  std::string error;
  if (!BuildToastXml(regions, &xml, &error)) {
    SetStatus(locale_.Format(keys::kLogErrorXml, error));
    return;
  }
  const std::string path = JoinPath(config_.output_dir, "toast.xml");
  if (!WriteTextFile(path, xml, &error)) {
    SetStatus(locale_.Format(keys::kLogErrorXml, path));
    return;
  }
  SetStatus(locale_.Format(keys::kLogXmlSaved, path));
}

Status ReliveExApp::ShowNotification(std::string* diagnostic) {
  // Balloon/Toast shells do not exist before Win2000/Win8; use the classic dialog.
  int button = 0;
  return ShowLegacyDialog(DialogFromConfig(config_, locale_), locale_,
                          window_ ? window_->NativeHandle() : 0, &button);
}

void ReliveExApp::OnPreviewBalloon() {
  SetStatus(locale_.Get(keys::kLogUnsupportedOs));
}

void ReliveExApp::OnGenerateUac() {
  SetStatus(locale_.Get(keys::kLogUnsupportedOs));
}

void ReliveExApp::OnShowNotification() {
  std::string diag;
  const Status result = ShowNotification(&diag);
  if (!result.ok) SetStatus(locale_.Get(keys::kLogErrorGeneric));
}

void ReliveExApp::OnRestartElevated() {
  // ShellExecuteExW("runas") triggers UAC on Vista+; no elevation on Win2000/XP.
  const std::wstring page = window_
      ? cea::Utf8ToWide(window_->CurrentPageName()) : std::wstring(L"uac");
  if (!cea::RestartSelfElevated(
          window_ ? static_cast<HWND>(window_->NativeHandle()) : 0, L"Relive",
          page.c_str()))
    SetStatus(locale_.Get(keys::kLogErrorElevate));
}

void ReliveExApp::OnConfigEdited() {
  cea::ApplyOutputPolicy(config_);
}

bool ReliveExApp::OnLanguageChanged(const std::string& language,
                                  std::string* error) {
  const std::string path = JoinPath(locale_root_, LocaleFileName(language));
  LocaleTable next;
  std::string err;
  if (!next.LoadFromFile(path, &err)) {
    if (error) *error = path;
    return false;
  }
  locale_ = next;
  config_.language = language;
  return true;
}

int ReliveExApp::Run() {
  std::string diag;

  compat_.Probe(version_, &diag);
  if (!compat_.HasProcessDpiAware()) {
    Note(&diag, "DPI awareness unavailable (pre-Vista), using system default");
  } else {
    compat_.TrySetProcessDpiAware();
  }
  Trace(Utf8ToWide(locale_.Get(keys::kLogStartup)));

  if (!compat_.HasDwmExtendedFrameBounds() && caps::HasDwm(version_)) {
    Trace(Utf8ToWide(locale_.Get(keys::kLogErrorDwm)));
  }

  MainWindow window(&config_, &locale_, this, config_path_, version_, true);
  window_ = &window;
  const int result = window.Show(&diag);
  window_ = 0;
  if (!diag.empty()) Trace(Utf8ToWide(diag));
  return result;
}

}
}
