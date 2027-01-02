#include "app.h"

#include "../core/capture_win.h"
#include "../core/capture_naming.h"
#include "../core/compose_pipeline.h"
#include "../core/desktop_icon_flow_win.h"
#include "../core/desktop_icons_win.h"
#include "../core/app_user_model_id.h"
#include "../core/aumid_registry.h"
#include "../core/config.h"
#include "../core/dialog_api_win.h"
#include "../core/dialog_custom_win.h"
#include "../core/special_dialog_win.h"
#include "../core/dialog_host_win.h"
#include "../core/overlay_select_win.h"
#include "../core/hotkey.h"
#include "../core/toast_xml.h"
#include "../core/text_io.h"
#include "../core/ui_keys.h"
#include "../core/window_capture_win.h"
#include "../core/ui_models.h"
#include "../core/uac_sign.h"
#include "../core/win_text.h"
#include "dpi.h"
#include "task_dialog.h"
#include "toast.h"
#include "ui_backend_probe.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

namespace cea {
namespace win32 {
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

ToastContent ToastFromConfig(const AppConfig& config, const LocaleTable& table) {
  ToastContent content;
  content.title = LocalizedText::FromText(
      ValueOrLocale(config.toast.title, table, keys::kToastTitle));
  content.body = LocalizedText::FromText(
      ValueOrLocale(config.toast.body, table, keys::kToastBody));
  content.source = LocalizedText::FromText(
      ValueOrLocale(config.toast.source, table, keys::kToastSourceLabel));
  if (!config.toast.button1.empty()) {
    content.actions.push_back(LocalizedText::FromText(config.toast.button1));
  }
  if (!config.toast.button2.empty()) {
    content.actions.push_back(LocalizedText::FromText(config.toast.button2));
  }
  return content;
}

// WinRT Toast falls back to balloon / MessageBox; convert custom Toast text into the fallback content.
BalloonContent BalloonFromToast(const AppConfig& config, const LocaleTable& table) {
  BalloonContent balloon;
  balloon.title = LocalizedText::FromText(
      config.balloon_title.empty()
          ? ValueOrLocale(config.toast.title, table, keys::kBalloonTitle)
          : config.balloon_title);
  balloon.text = LocalizedText::FromText(
      config.balloon_text.empty()
          ? ValueOrLocale(config.toast.body, table, keys::kBalloonText)
          : config.balloon_text);
  balloon.source_path = config.balloon_source;
  balloon.source_index = config.balloon_source_index;
  balloon.icon_kind = config.balloon_icon_kind;
  balloon.icon_path = config.balloon_icon;
  balloon.icon_index = config.balloon_icon_index;
  balloon.duration_ms = config.balloon_duration > 0
      ? static_cast<unsigned int>(config.balloon_duration) * 1000u : 0u;
  return balloon;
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

ToastRegions RegionsFromConfig(const AppConfig& config, const LocaleTable& table) {
  ToastRegions regions = config.toast;
  regions.title = ValueOrLocale(regions.title, table, keys::kToastTitle);
  regions.body = ValueOrLocale(regions.body, table, keys::kToastBody);
  regions.source = ValueOrLocale(regions.source, table, keys::kToastSourceLabel);
  if (regions.aumid.empty()) regions.aumid = NextUserToastAumid();
  regions.aumid = NormalizeUserAumid(regions.aumid);
  return regions;
}

}

OsVersion ReadWin32OsVersion(std::string* diagnostic) {
  OSVERSIONINFOW info;
  ZeroMemory(&info, sizeof(info));
  info.dwOSVersionInfoSize = sizeof(info);
  if (!::GetVersionExW(&info)) {
    Note(diagnostic, "GetVersionExW failed");
    return OsVersion();
  }
  return OsVersion(static_cast<unsigned int>(info.dwMajorVersion),
                   static_cast<unsigned int>(info.dwMinorVersion),
                   static_cast<unsigned int>(info.dwBuildNumber));
}

Win32App::Win32App() : window_(0), presenter_(0) {}

Status Win32App::Bootstrap(const std::string& locale_root,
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

void Win32App::SetStatus(const std::string& text) {
  if (window_) {
    window_->SetStatus(text);
  } else {
    Trace(Utf8ToWide(text));
  }
}

void Win32App::NotifyCaptureDone(const std::string& produced) {
  if (!config_.notify_on_capture || !presenter_) return;
  std::string location = config_.output_dir;
  if (location.empty()) location = DirName(produced);
  if (location.empty()) location = produced;
  BalloonContent balloon;
  balloon.title = LocalizedText::FromText(keys::kAppBrand);
  balloon.text = LocalizedText::FromText(
      locale_.Format(keys::kMsgCaptureSavedTo, location));
  balloon.source_path = config_.balloon_source;
  balloon.source_index = config_.balloon_source_index;
  balloon.icon_kind = "info";
  balloon.click_path = location;
  balloon.duration_ms = config_.balloon_duration > 0
      ? static_cast<unsigned int>(config_.balloon_duration) * 1000u : 0u;
  std::string diag;
  presenter_->Show(balloon, locale_, &diag);
}

void Win32App::OnCaptureNow() {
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
      NotifyCaptureDone(produced);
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
  void* target = 0;
  if (config_.capture_target != "screen" && config_.capture_method == "overlay") {
    target = SelectWindowWithOverlay(
        config_.keep_cea_visible ? 0 : (window_ ? window_->NativeHandle() : 0),
        &diag);
    if (!target) {
      SetStatus(diag.find("cancelled") != std::string::npos
                    ? locale_.Get(keys::kLogOverlayCancel)
                    : locale_.Get(keys::kLogErrorOverlay));
      return;
    }
  }
  WindowShotOptions shot_options = config_.window_shot;
  shot_options.include_cea_window = config_.keep_cea_visible;
  WindowShotResult shot;
  const Status captured = config_.capture_target == "screen"
      ? CaptureToPng(config_.output_dir, config_.output_name, false,
                     &produced, &diag)
      : CaptureWindowVariants(config_.output_dir, config_.output_name,
                              target ? target : cea::PickCaptureTarget(config_.keep_cea_visible),
                              shot_options, &shot, &diag);
  if (captured.ok && produced.empty()) produced = shot.primary_path;
  if (captured.ok) {
    SetStatus(locale_.Format(keys::kLogSaved, produced));
    SetStatus(locale_.Get(keys::kLogCaptureDone));
    NotifyCaptureDone(produced);
  } else if (captured.error_key != 0) {
    SetStatus(locale_.Format(captured.error_key, captured.detail));
  } else {
    SetStatus(locale_.Get(keys::kLogErrorGeneric));
  }
}

void Win32App::OnCompose() {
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

void Win32App::OnPreviewDialog() {
  void* parent = window_ ? window_->NativeHandle() : 0;
  int button = 0;
  std::string diag;
  if (config_.dialog_mode == "special") {
    const Status special = cea::ShowSpecialDialog(
        config_, locale_, parent, version_, &diag);
    if (!special.ok) SetStatus(locale_.Get(keys::kLogErrorDialogUnsupported));
    return;
  }
  Status dialog;
  const DialogContent content = DialogFromConfig(config_, locale_);
  if (config_.dialog_type == "TaskDialogIndirect" &&
      config_.dialog_titlebar_width == "narrow") {
    HeadlessDialogSpec spec;
    spec.title = content.title.Resolve(locale_);
    spec.instruction = content.instruction.Resolve(locale_);
    spec.content = content.content.Resolve(locale_);
    spec.icon = config_.dialog_icon;
    spec.buttons = config_.dialog_buttons;
    spec.width = "narrow";
    spec.api = "TaskDialogIndirect";
    spec.title_icon_kind = config_.dialog_title_icon_kind;
    spec.title_icon_path = config_.dialog_custom.title_icon_path;
    spec.title_icon_index = config_.dialog_custom.title_icon_index;
    dialog = ShowHeadlessDialog(spec, parent, &diag);
    if (!dialog.ok) SetStatus(locale_.Get(keys::kLogErrorDialogUnsupported));
    return;
  }
  const bool custom_dialog =
      config_.dialog_icon == "custom" ||
      config_.dialog_title_icon_kind == "custom" ||
      config_.dialog_body_icon_kind == "custom" ||
      !config_.dialog_custom.font_face.empty() ||
      config_.dialog_custom.font_size > 0;
  if (custom_dialog) {
    dialog = ShowCustomDialog(config_.dialog_custom, content, locale_,
                              parent, &diag);
  } else if (config_.dialog_type == "TaskDialogIndirect") {
    dialog = ShowTaskDialog(content, locale_, version_,
                            parent, &button, &diag);
  } else if (config_.dialog_type == "TaskDialog") {
    dialog = ShowSimpleTaskDialog(content, locale_, version_,
                                  parent, &button, &diag);
  } else {
    dialog = cea::ShowDialogApi(config_.dialog_type, content,
                                locale_, parent, version_, &diag);
  }
  if (!dialog.ok) {
    if (dialog.Is(keys::kLogErrorGetProcAddress) || dialog.Is(keys::kLogErrorLoadLibrary)) {
      ShowFallbackMessageBox(content, locale_, parent);
    }
    SetStatus(locale_.Get(keys::kLogErrorDialogUnsupported));
  }
}

void Win32App::OnPreviewToast() {
  RegisterToastIdentity();
  OnShowNotification();
}

void Win32App::OnPreviewBalloon() {
  if (!presenter_) {
    SetStatus(locale_.Get(keys::kLogErrorGeneric));
    return;
  }
  std::string diag;
  const Status shown =
      presenter_->Show(BalloonFromToast(config_, locale_), locale_, &diag);
  if (!shown.ok) {
    SetStatus(diag.empty() ? locale_.Get(keys::kLogErrorGeneric) : diag);
  }
}

void Win32App::OnGenerateUac() {
  UacSampleOptions options;
  options.display_name = config_.uac_display_name;
  options.publisher = config_.uac_publisher;
  options.icon_path = config_.uac_icon;
  options.icon_index = config_.uac_icon_index;
  options.file_name = config_.uac_file_name;
  options.output_dir = config_.uac_output_dir;
  options.parameters = config_.uac_parameters;
  options.sign = config_.uac_signed && !config_.uac_blocked_prompt;
  options.blocked_prompt = config_.uac_blocked_prompt;
  UacSampleResult result;
  if (!GenerateUacSample(options, &result)) {
    SetStatus(result.error.empty() ? locale_.Get(keys::kLogErrorUacGenerate)
                                   : result.error);
    return;
  }
  SetStatus(locale_.Format(keys::kLogUacDone, result.exe_path));
}

void Win32App::OnRegisterAppIdentity() { RegisterToastIdentity(); }

void Win32App::OnUnregisterAppIdentities() {
  std::string diag;
  const unsigned int removed = UnregisterUserAppIdentities(&diag);
  SetStatus(locale_.Format(keys::kLogAumidCleared, std::to_string(removed)));
}

void Win32App::RegisterToastIdentity() {
  if (config_.toast.aumid.empty()) return;
  std::string diag;
  SetExplicitAppUserModelId(config_.toast.aumid, &diag);
  const Status result = RegisterAppIdentity(config_.toast, &diag);
  if (result.ok) {
    SetStatus(locale_.Format(keys::kLogAumidRegistered, config_.toast.aumid));
  } else {
    SetStatus(locale_.Format(keys::kLogErrorAumid, diag));
  }
}

void Win32App::OnExportToastXml() {
  RegisterToastIdentity();
  const ToastRegions regions = RegionsFromConfig(config_, locale_);
  std::string xml;
  std::string error;
  if (!config_.toast_xml.empty()) {
    xml = config_.toast_xml;
  } else if (!BuildToastXml(regions, &xml, &error)) {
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

Status Win32App::ShowNotification(BalloonPresenter* presenter,
                                   std::string* diagnostic) {
  const caps::NotificationPlan plan = caps::PreferredNotification(version_);
  if (plan == caps::NotificationPlan::kToast) {
    if (!config_.toast.aumid.empty()) config_.aumid = config_.toast.aumid;
    const Status toast = ShowToast(ToastFromConfig(config_, locale_), locale_,
                                   config_, version_, diagnostic);
    if (toast.ok) return Status::Ok();
    Trace(Utf8ToWide(locale_.Get(keys::kLogErrorToastUnavailable)));
    Note(diagnostic, "toast -> balloon");
  }
  if (plan != caps::NotificationPlan::kMessageBox &&
      caps::SupportsBalloon(version_) && presenter) {
    const Status balloon = presenter->Show(BalloonFromToast(config_, locale_),
                                           locale_, diagnostic);
    if (balloon.ok) return Status::Ok();
    Note(diagnostic, "balloon -> message box");
  }
  return ShowFallbackMessageBox(DialogFromConfig(config_, locale_), locale_,
                                window_ ? window_->NativeHandle() : 0);
}

void Win32App::OnShowNotification() {
  /*
   Registrations are cleaned at startup and exit; deleting them right before
   showing makes the shell miss the first toast.
  */
  RegisterToastIdentity();
  std::string diag;
  const Status result = ShowNotification(presenter_, &diag);
  if (!result.ok) SetStatus(locale_.Get(keys::kLogErrorGeneric));
}

void Win32App::OnRestartElevated() {
  const std::wstring page = window_
      ? cea::Utf8ToWide(window_->CurrentPageName()) : std::wstring(L"uac");
  if (!cea::RestartSelfElevated(
          window_ ? static_cast<HWND>(window_->NativeHandle()) : 0, L"Win32",
          page.c_str()))
    SetStatus(locale_.Get(keys::kLogErrorElevate));
}

void Win32App::OnConfigEdited() {
  cea::ApplyOutputPolicy(config_);
}

bool Win32App::OnLanguageChanged(const std::string& language,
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

int Win32App::Run() {
  CleanupUacCertificates();
  CleanupUacSamples();
  PrepareUacCertificate();
  std::string diag;
  UnregisterUserAppIdentities(&diag);
  // SetCurrentProcessExplicitAppUserModelID must run before any UI.
  if (!config_.toast.aumid.empty()) {
    SetExplicitAppUserModelId(config_.toast.aumid, &diag);
    config_.aumid = config_.toast.aumid;
  }

  DpiInfo dpi_info;
  const Status dpi = InitializeDpi(config_.dpi_mode, version_, &dpi_info, &diag);
  if (!dpi.ok) {
    const char* message_key = dpi.Is(keys::kLogErrorGetProcAddress)
                                 ? keys::kLogErrorGetProcAddress
                                 : keys::kLogErrorLoadLibrary;
    Trace(Utf8ToWide(locale_.Format(message_key, dpi.detail)));
  }
  Trace(Utf8ToWide(locale_.Get(keys::kLogStartup)));

  const UiBackendInfo ui_info = ProbeUiBackend(version_, &diag);
  config_.ui_backend = "win32";
  Trace(Utf8ToWide(diag));
  (void)ui_info;

  BalloonPresenter presenter;
  presenter_ = &presenter;

  MainWindow window(&config_, &locale_, this, config_path_, version_, false);
  window_ = &window;
  const int result = window.Show(&diag);
  window_ = 0;
  presenter_ = 0;
  if (!diag.empty()) Trace(Utf8ToWide(diag));
  UnregisterUserAppIdentities(nullptr);
  CleanupUacSamples();
  CleanupUacCertificates();
  return result;
}

}
}
