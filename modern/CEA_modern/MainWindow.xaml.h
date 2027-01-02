#pragma once

#include "MainWindow.g.h"

#include "../../src/core/config.h"
#include "../../src/core/locale.h"

#include <winrt/Microsoft.UI.Dispatching.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace winrt::CEA_modern::implementation {

struct MainWindow : MainWindowT<MainWindow> {
  MainWindow();
  ~MainWindow();

  void OnContentScrollSizeChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::SizeChangedEventArgs const&);
  void NavView_SelectionChanged(
      Microsoft::UI::Xaml::Controls::NavigationView const& sender,
      Microsoft::UI::Xaml::Controls::NavigationViewSelectionChangedEventArgs const& args);

  void OnCardGoCaptureClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnCardGoToastClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnCardGoDialogClick(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnCardGoSettingsClick(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnQuickDesktopIconsClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

  void OnCaptureNowClick(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnGenerateUacClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnBrowseUacIconClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnBrowseUacOutputDirClick(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnUacSignChanged(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
  void ApplyUacSignState();
  void UpdateUacAdminHint();
  void ApplyAnimationSettings();
  void OnRestartElevatedClick(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnTemplateClick(winrt::Windows::Foundation::IInspectable const&,
                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnGoComposeClick(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnComposeExportClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnBrowseWhiteClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnBrowseBlackClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnBrowseComposeOutputClick(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnPickAppClick(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnClearRegistrationsClick(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnBrowseToastImage1Click(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnBrowseToastImage2Click(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnBrowseIconClick(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnBrowseTitleIconClick(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnBrowseBodyIconClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnUseAppIconClick(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnExportToastXmlClick(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnLoadToastXmlClick(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnToastPresetChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
  void OnToastAppListChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
  void OnPreviewToastClick(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnPreviewDialogClick(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnDialogFontFaceChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
  void OnDialogButtonsComboChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
  void OnBrowseOutputClick(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnLanguageChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
  void OnDarkModeChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
  void OnDialogModeChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
  void OnDialogWidthChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
  void OnDialogIconKindChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
  void OnDialogButtonsCustomChanged(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnDialogButtonAddClick(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnResetDialogCustomClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSpecialColorChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
  void OnSpecialCountChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
  void OnSpecialAddOptionClick(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnBrowseSpecialStopIconClick(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnBrowseSpecialStopTitleIconClick(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSettingsChanged(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnIconBoxGotFocus(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnIconBoxLostFocus(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void ApplyIconFollowPlaceholder();
  void SetIconFollowStyle(bool on);
  void OnFontSizeBoxGotFocus(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnFontSizeBoxLostFocus(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnDelayBoxGotFocus(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnDelayBoxLostFocus(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnClearLogClick(winrt::Windows::Foundation::IInspectable const&,
                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnExportLogClick(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnNamePatternGotFocus(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnNamePatternLostFocus(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnPrepareLocaleClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnProjectHomeClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnCheckUpdateClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnResetSettingsClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSystemFontClick(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnHotkeyKeyChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
  void OnTargetChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
  void OnToastIconHintCloseClick(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

 private:
  void ShowPageTag(winrt::hstring const& tag);
  void ApplyWindowIcon();
  void ApplyDialogModeVisibility();
  void SetAnimatedVisibility(Microsoft::UI::Xaml::FrameworkElement const& element,
                              bool visible);
  void SetAnimatedEnabled(Microsoft::UI::Xaml::Controls::Control const& control,
                          bool enabled);
  void ApplyDialogComboItems();
  void ApplySpecialVisibility();
  void ApplyDialogTitleField();
  void ApplySpecialIconIndexVisibility();
  void ApplyDefaultFontStyles();
  void RefreshSpecialIconIndices();
  void RefreshAutoToastXml();
  void ApplyToastControlAvailability();
  void AttachToastLiveEvents();
  void AnimatePageEntrance(Microsoft::UI::Xaml::FrameworkElement const& page);
  void ApplyDialogIconKindVisibility();
  void ApplyDelayAutoPlaceholder();
  void ApplyFontSizeAutoPlaceholder();
  void ShowStandaloneDialog();
  winrt::Windows::Foundation::IAsyncAction ShowInAppDialog();
  winrt::Windows::Foundation::IAsyncAction ConfirmExitDialog();
  winrt::Windows::Foundation::IAsyncAction ExportLocaleDialog();
  winrt::Windows::Foundation::IAsyncAction CheckForUpdates();
  void FillFontCombo();
  void FillInstalledApps();
  void ScheduleInstalledApps();
  void ApplyFontAutoStyle();
  void SelectFontFace(std::string const& face);
  std::string SelectedFontFace();
  void ApplyButtonSetToControls();
  std::string CollectButtonSet();
  int DialogButtonsComboIndex();
  std::string CollectDialogButtonLabels();
  void RebuildDialogButtonList();
  std::vector<std::string> ButtonLabels();
  void ApplyCaptureTargetVisibility();
  void ApplyToastOptionVisibility();
  void SetToastIconHint(bool show);
  void ApplyIconIndexVisibility();
  void AttachResetButtons();
  winrt::hstring DefaultTextFor(Microsoft::UI::Xaml::Controls::TextBox const& box);
  bool IsPresetValue(Microsoft::UI::Xaml::Controls::TextBox const& box);
  std::vector<std::pair<std::string, Microsoft::UI::Xaml::Controls::CheckBox>>
      ButtonSetBoxes();
  void ApplyHotkey();
  void StopHotkey();
  void UpdateHotkeyConfig();
  static bool OnBackgroundHotkey(void* context);
  void ShowTaskDialogIndirectModern();
  void ShowSimpleTaskDialogModern();
  void ShowMagicBoxDialog();
  void LoadState();
  void ApplyTheme();
  void ApplyRtlLayout();
  void ApplyTexts();
  void SyncHotkeyControls();
  std::string BuildHotkeyFromControls();
  void FillCreditPanel(
      Microsoft::UI::Xaml::Controls::Grid const& panel,
      std::string const& yaml_file);
  void SyncControlsFromConfig();
  void ReadControlsToConfig();
  void PersistConfig();
  void SetStatus(std::string const& utf8);
  void AppendLog(std::string const& utf8);
  void ApplyLogVisibility();
  void EnsurePageColumnGrids();
  void ApplyPageColumns(double available, double viewport_height);
  void ApplyAboutColumns(double available);
  void ShowCaptureNotification(std::string const& produced);
  void AutoFillComposeOutput();
  bool LoadLanguage(std::string const& lang);
  void ApplyUiFont();
  void ApplyCustomNameVisibility();
  void ShowNameHint(bool desktop);
  void RefreshNameHintDetail();
  void RebuildLanguageCombo();
  int LanguageIndexFor(std::string const& lang) const;
  std::string LanguageCodeAt(int index) const;

  cea::AppConfig config_;
  cea::LocaleTable locale_;
  std::string locale_root_;
  std::string res_root_;
  std::string config_path_;
  std::vector<std::string> log_lines_;
  std::string compose_auto_output_;
  std::string auto_toast_xml_;
  std::vector<std::string> language_codes_;
  bool delay_auto_placeholder_ = false;
  bool font_size_auto_placeholder_ = false;
  bool icon_follow_placeholder_ = false;
  bool initializing_ = true;
  bool suppress_events_ = false;
  bool name_hint_desktop_ = false;
  winrt::Windows::Foundation::IInspectable last_nav_item_{nullptr};
  int page_columns_ = 0;
  double page_columns_height_ = 0.0;
  int dialog_mode_index_ = 0;
  int dialog_bar_index_ = 1;
  int dialog_api_index_ = 0;
  int special_type_index_ = 0;
  bool dialog_api_is_special_ = false;
  bool special_reset_done_ = false;
  bool title_field_is_program_ = false;
  std::vector<std::string> api_names_;
  std::vector<std::string> special_type_ids_;

  winrt::Microsoft::UI::Dispatching::DispatcherQueue ui_queue_{nullptr};
  winrt::Microsoft::UI::Xaml::DispatcherTimer name_hint_timer_{nullptr};
  std::mutex hotkey_mutex_;
  cea::AppConfig hotkey_config_;
  std::thread hotkey_thread_;
  std::atomic<unsigned long> hotkey_thread_id_{0};
  std::string hotkey_registered_;
  bool hotkey_running_ = false;
  bool apps_loaded_ = false;
  bool apps_scheduled_ = false;
};

}

namespace winrt::CEA_modern::factory_implementation {

struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow> {};

}
