// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/helium/visual_tab_switcher.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/thumbnails/thumbnail_tab_helper.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/common/pref_names.h"
#include "chrome/grit/generated_resources.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/event_monitor.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget_delegate.h"
#include "url/gurl.h"

namespace {

// Matches helium::kVisualTabSwitcherMaxTabsCommandLine in
// chrome/browser/helium_flag_choices.h.
constexpr char kVisualTabSwitcherMaxTabsSwitch[] =
    "visual-tab-switcher-max-tabs";

// Delay before revealing the popup on the first Ctrl+Tab press so quick
// taps switch instantaneously with no visual flash.
constexpr base::TimeDelta kShowDelay = base::Milliseconds(180);

// Popup geometry & styling constants.
constexpr int kPopupCornerRadius = 16;
constexpr int kPopupBorderThickness = 1;
constexpr int kPopupPadding = 16;
constexpr int kPopupShadowElevation = 16;
constexpr int kWorkAreaMargin = 24;
constexpr float kMaxWorkAreaWidthFraction = 0.86f;
constexpr float kMaxWorkAreaHeightFraction = 0.80f;

// Horizontal thumbnail strip layout constants.
constexpr int kCardWidth = 224;
constexpr int kCardPadding = 8;
constexpr int kCardCornerRadius = 12;
constexpr int kCardSelectionBorderThickness = 2;
constexpr int kCardSpacing = 12;
constexpr int kCardPreviewWidth = kCardWidth - 2 * kCardPadding;
constexpr int kCardPreviewHeight = 130;  // 16:10 aspect ratio
constexpr int kCardPreviewCornerRadius = 8;
constexpr int kCardPlaceholderFaviconSize = 32;
constexpr int kCardFaviconSize = 16;
constexpr int kCardInfoRowSpacing = 6;
constexpr int kCardInfoTopMargin = 8;
constexpr int kStripVerticalPad = 4;
constexpr int kFooterTopMargin = 12;

// Vertical list + preview layout constants.
constexpr int kListPaneWidth = 320;
constexpr int kListMaxHeight = 480;
constexpr int kListRowMinHeight = 40;
constexpr int kListRowBorderThickness = 1;
constexpr int kListRowVerticalPad = 4;
constexpr int kListRowSpacing = 2;
constexpr int kListRowCornerRadius = 8;
constexpr int kListRowHorizontalPad = 10;
constexpr int kListPaneGap = 16;
constexpr int kListPreviewPaneSpacing = 10;
constexpr int kListPreviewWidth = 360;
constexpr int kListPreviewHeight = 225;  // 16:10 aspect ratio
constexpr int kListPreviewCornerRadius = 10;
constexpr int kListPlaceholderFaviconSize = 40;

bool IsControlKeyCode(ui::KeyboardCode code) {
  return code == ui::VKEY_CONTROL || code == ui::VKEY_LCONTROL ||
         code == ui::VKEY_RCONTROL;
}

int GetConfiguredMaxTabs() {
  const base::CommandLine* command_line =
      base::CommandLine::ForCurrentProcess();
  if (!command_line ||
      !command_line->HasSwitch(kVisualTabSwitcherMaxTabsSwitch)) {
    return -1;
  }
  int value = -1;
  if (!base::StringToInt(
          command_line->GetSwitchValueASCII(kVisualTabSwitcherMaxTabsSwitch),
          &value)) {
    return -1;
  }
  return value >= 2 ? value : -1;
}

std::u16string GetTabTitle(tabs::TabInterface* tab) {
  if (!tab) {
    return std::u16string();
  }
  if (TabUIHelper* ui_helper = TabUIHelper::From(tab)) {
    std::u16string title = ui_helper->GetTitle();
    if (!title.empty()) {
      return title;
    }
  }
  if (content::WebContents* contents = tab->GetContents()) {
    return contents->GetTitle();
  }
  return std::u16string();
}

ui::ImageModel GetTabFavicon(tabs::TabInterface* tab) {
  if (!tab) {
    return ui::ImageModel();
  }
  if (TabUIHelper* ui_helper = TabUIHelper::From(tab)) {
    return ui_helper->GetFavicon();
  }
  return ui::ImageModel();
}

std::u16string GetTabSubtitle(tabs::TabInterface* tab) {
  if (!tab) {
    return std::u16string();
  }
  GURL url;
  if (TabUIHelper* ui_helper = TabUIHelper::From(tab)) {
    url = ui_helper->GetVisibleURL();
  } else if (content::WebContents* contents = tab->GetContents()) {
    url = contents->GetVisibleURL();
  }
  if (!url.is_valid()) {
    return std::u16string();
  }
  std::string_view host = url.host();
  if (!host.empty()) {
    if (host.starts_with("www.") && host.size() > 4) {
      host.remove_prefix(4);
    }
    return base::UTF8ToUTF16(host);
  }
  return base::UTF8ToUTF16(url.spec());
}

std::u16string FormatTabCounter(size_t selected_index, size_t total_count) {
  return base::NumberToString16(selected_index + 1) + u" / " +
         base::NumberToString16(total_count);
}

// Fits `image` nicely inside `target_size` while keeping aspect ratio and
// filling the card frame cleanly.
void ApplyPreviewImage(views::ImageView* preview_image,
                       views::ImageView* placeholder_favicon,
                       const gfx::ImageSkia& image,
                       const gfx::Size& target_size) {
  if (!preview_image || !placeholder_favicon) {
    return;
  }
  if (image.isNull() || image.width() <= 0 || image.height() <= 0) {
    preview_image->SetImage(ui::ImageModel());
    preview_image->SetVisible(false);
    placeholder_favicon->SetVisible(true);
    return;
  }

  const float scale = std::min(
      static_cast<float>(target_size.width()) / image.width(),
      static_cast<float>(target_size.height()) / image.height());
  const gfx::Size fitted_size(
      std::max(1, static_cast<int>(std::lround(image.width() * scale))),
      std::max(1, static_cast<int>(std::lround(image.height() * scale))));

  preview_image->SetImage(ui::ImageModel::FromImageSkia(image));
  preview_image->SetImageSize(fitted_size);
  preview_image->SetVisible(true);
  placeholder_favicon->SetVisible(false);
}

}  // namespace

// Root view inside the popup widget. Handles keyboard navigation directly and
// prevents FocusManager from intercepting Tab / Escape / Return.
class VisualTabSwitcher::SwitcherContentView : public views::View {
  METADATA_HEADER(SwitcherContentView, views::View)

 public:
  explicit SwitcherContentView(VisualTabSwitcher* owner) : owner_(owner) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetBackground(views::CreateRoundedRectBackground(
        ui::kColorDialogBackground, kPopupCornerRadius, kPopupBorderThickness));
    SetBorder(views::CreatePaddedBorder(
        views::CreateRoundedRectBorder(kPopupBorderThickness,
                                       kPopupCornerRadius, ui::kColorBubbleBorder),
        gfx::Insets(kPopupPadding)));
    GetViewAccessibility().SetRole(ax::mojom::Role::kDialog);
    GetViewAccessibility().SetName(
        l10n_util::GetStringUTF16(IDS_VISUAL_TAB_SWITCHER_TITLE));
  }

  ~SwitcherContentView() override = default;

  void DetachOwner() { owner_ = nullptr; }

  // views::View:
  bool SkipDefaultKeyEventProcessing(const ui::KeyEvent& event) override {
    const ui::KeyboardCode code = event.key_code();
    return code == ui::VKEY_TAB || code == ui::VKEY_ESCAPE ||
           code == ui::VKEY_RETURN || code == ui::VKEY_SPACE;
  }

  bool OnKeyPressed(const ui::KeyEvent& event) override {
    if (!owner_) {
      return false;
    }

    const ui::KeyboardCode code = event.key_code();
    switch (code) {
      case ui::VKEY_TAB:
        owner_->Step(!event.IsShiftDown());
        return true;
      case ui::VKEY_OEM_3:
        if (event.IsControlDown()) {
          owner_->Step(/*forward=*/false);
          return true;
        }
        return false;
      case ui::VKEY_RIGHT:
        if (!owner_->is_list_mode()) {
          owner_->Step(!base::i18n::IsRTL());
          return true;
        }
        return false;
      case ui::VKEY_LEFT:
        if (!owner_->is_list_mode()) {
          owner_->Step(base::i18n::IsRTL());
          return true;
        }
        return false;
      case ui::VKEY_DOWN:
        if (owner_->is_list_mode()) {
          owner_->Step(/*forward=*/true);
          return true;
        }
        return false;
      case ui::VKEY_UP:
        if (owner_->is_list_mode()) {
          owner_->Step(/*forward=*/false);
          return true;
        }
        return false;
      case ui::VKEY_HOME:
        if (owner_->tab_count() > 0) {
          owner_->SelectIndex(0);
        }
        return true;
      case ui::VKEY_END:
        if (owner_->tab_count() > 0) {
          owner_->SelectIndex(owner_->tab_count() - 1);
        }
        return true;
      case ui::VKEY_RETURN:
      case ui::VKEY_SPACE:
        owner_->CommitAndClose();
        return true;
      case ui::VKEY_ESCAPE:
        owner_->CancelAndClose();
        return true;
      default:
        return false;
    }
  }

  bool OnKeyReleased(const ui::KeyEvent& event) override {
    if (owner_ && IsControlKeyCode(event.key_code())) {
      owner_->CommitAndClose();
      return true;
    }
    return false;
  }

 private:
  raw_ptr<VisualTabSwitcher> owner_ = nullptr;
};

BEGIN_METADATA(VisualTabSwitcher, SwitcherContentView)
END_METADATA

// Single thumbnail card in horizontal strip mode.
class VisualTabSwitcher::TabCardView : public views::Button {
  METADATA_HEADER(TabCardView, views::Button)

 public:
  TabCardView(VisualTabSwitcher* owner,
              size_t index,
              tabs::TabHandle handle,
              const std::u16string& title,
              const ui::ImageModel& favicon)
      : views::Button(base::BindRepeating(&TabCardView::OnPressed,
                                          base::Unretained(this))),
        owner_(owner),
        index_(index),
        handle_(handle) {
    SetFocusBehavior(FocusBehavior::NEVER);
    GetViewAccessibility().SetName(title);

    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(),
        kCardInfoTopMargin));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    // 16:10 preview surface with centered favicon fallback for unloaded tabs.
    auto preview_container = std::make_unique<views::View>();
    preview_container->SetPreferredSize(
        gfx::Size(kCardPreviewWidth, kCardPreviewHeight));
    preview_container->SetLayoutManager(std::make_unique<views::FillLayout>());
    preview_container->SetBackground(views::CreateRoundedRectBackground(
        ui::kColorSysSurface3, kCardPreviewCornerRadius, 1));
    preview_container->SetBorder(views::CreateRoundedRectBorder(
        1, kCardPreviewCornerRadius, ui::kColorBubbleBorder));

    auto placeholder = std::make_unique<views::ImageView>();
    placeholder->SetImage(favicon);
    placeholder->SetImageSize(
        gfx::Size(kCardPlaceholderFaviconSize, kCardPlaceholderFaviconSize));
    placeholder->SetHorizontalAlignment(views::ImageView::Alignment::kCenter);
    placeholder->SetVerticalAlignment(views::ImageView::Alignment::kCenter);
    placeholder_favicon_ = preview_container->AddChildView(std::move(placeholder));

    auto preview = std::make_unique<views::ImageView>();
    preview->SetCornerRadius(kCardPreviewCornerRadius - 1);
    preview->SetHorizontalAlignment(views::ImageView::Alignment::kCenter);
    preview->SetVerticalAlignment(views::ImageView::Alignment::kCenter);
    preview->SetVisible(false);
    preview_image_ = preview_container->AddChildView(std::move(preview));

    AddChildView(std::move(preview_container));

    // Compact favicon + title row below thumbnail.
    auto info_row = std::make_unique<views::View>();
    auto* info_layout =
        info_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(0, 2),
            kCardInfoRowSpacing));
    info_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);

    auto small_favicon = std::make_unique<views::ImageView>();
    small_favicon->SetImage(favicon);
    small_favicon->SetImageSize(gfx::Size(kCardFaviconSize, kCardFaviconSize));
    info_row->AddChildView(std::move(small_favicon));

    auto title_label = std::make_unique<views::Label>(title);
    title_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title_label->SetElideBehavior(gfx::ELIDE_TAIL);
    title_label->SetAutoColorReadabilityEnabled(false);
    title_label->SetEnabledColor(ui::kColorSysOnSurface);
    title_label_ = info_row->AddChildView(std::move(title_label));
    info_layout->SetFlexForView(title_label_, 1);

    AddChildView(std::move(info_row));

    UpdateSelectionStyle();
  }

  ~TabCardView() override = default;

  void DetachOwner() { owner_ = nullptr; }

  tabs::TabHandle handle() const { return handle_; }
  void set_index(size_t index) { index_ = index; }

  void SetSelected(bool selected) {
    if (selected_ == selected) {
      return;
    }
    selected_ = selected;
    UpdateSelectionStyle();
  }

  void SetThumbnail(const gfx::ImageSkia& image) {
    ApplyPreviewImage(preview_image_, placeholder_favicon_, image,
                      gfx::Size(kCardPreviewWidth - 2, kCardPreviewHeight - 2));
  }

  // views::Button:
  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    UpdateSelectionStyle();
  }

 private:
  void OnPressed() {
    if (owner_) {
      owner_->SelectIndex(index_);
      owner_->CommitAndClose();
    }
  }

  void UpdateSelectionStyle() {
    const bool hovered = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (selected_) {
      SetBackground(views::CreateRoundedRectBackground(
          ui::kColorSysStateHoverOnSubtle, kCardCornerRadius,
          kCardSelectionBorderThickness));
      SetBorder(views::CreatePaddedBorder(
          views::CreateRoundedRectBorder(kCardSelectionBorderThickness,
                                         kCardCornerRadius,
                                         ui::kColorSysPrimary),
          gfx::Insets(kCardPadding - kCardSelectionBorderThickness)));
      title_label_->SetFontList(
          views::Label::GetDefaultFontList().DeriveWithWeight(
              gfx::Font::Weight::MEDIUM));
    } else if (hovered) {
      SetBackground(views::CreateRoundedRectBackground(
          ui::kColorSysStateHoverOnSubtle, kCardCornerRadius));
      SetBorder(views::CreateEmptyBorder(gfx::Insets(kCardPadding)));
      title_label_->SetFontList(views::Label::GetDefaultFontList());
    } else {
      SetBackground(nullptr);
      SetBorder(views::CreateEmptyBorder(gfx::Insets(kCardPadding)));
      title_label_->SetFontList(views::Label::GetDefaultFontList());
    }
  }

  raw_ptr<VisualTabSwitcher> owner_ = nullptr;
  size_t index_ = 0;
  tabs::TabHandle handle_;
  bool selected_ = false;

  raw_ptr<views::ImageView> preview_image_ = nullptr;
  raw_ptr<views::ImageView> placeholder_favicon_ = nullptr;
  raw_ptr<views::Label> title_label_ = nullptr;
};

BEGIN_METADATA(VisualTabSwitcher, TabCardView)
END_METADATA

// Single row item in vertical list mode.
class VisualTabSwitcher::TabListItemView : public views::Button {
  METADATA_HEADER(TabListItemView, views::Button)

 public:
  TabListItemView(VisualTabSwitcher* owner,
                  size_t index,
                  tabs::TabHandle handle,
                  const std::u16string& title,
                  const std::u16string& subtitle,
                  const ui::ImageModel& favicon)
      : views::Button(base::BindRepeating(&TabListItemView::OnPressed,
                                          base::Unretained(this))),
        owner_(owner),
        index_(index),
        handle_(handle) {
    SetFocusBehavior(FocusBehavior::NEVER);
    GetViewAccessibility().SetName(title);

    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal,
        gfx::Insets::VH(kListRowVerticalPad, kListRowHorizontalPad), 10));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    layout->set_minimum_cross_axis_size(kListRowMinHeight -
                                        2 * (kListRowVerticalPad +
                                             kListRowBorderThickness));

    auto icon = std::make_unique<views::ImageView>();
    icon->SetImage(favicon);
    icon->SetImageSize(gfx::Size(kCardFaviconSize, kCardFaviconSize));
    AddChildView(std::move(icon));

    auto text_col = std::make_unique<views::View>();
    auto* text_layout =
        text_col->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kVertical, gfx::Insets(), 1));
    text_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    auto title_label = std::make_unique<views::Label>(title);
    title_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title_label->SetElideBehavior(gfx::ELIDE_TAIL);
    title_label->SetAutoColorReadabilityEnabled(false);
    title_label->SetEnabledColor(ui::kColorSysOnSurface);
    title_label_ = text_col->AddChildView(std::move(title_label));

    if (!subtitle.empty()) {
      auto sub_label = std::make_unique<views::Label>(subtitle);
      sub_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      sub_label->SetElideBehavior(gfx::ELIDE_TAIL);
      sub_label->SetAutoColorReadabilityEnabled(false);
      sub_label->SetEnabledColor(ui::kColorSysOnSurfaceSubtle);
      sub_label->SetFontList(
          views::Label::GetDefaultFontList().DeriveWithSizeDelta(-1));
      text_col->AddChildView(std::move(sub_label));
    }

    auto* text_col_ptr = AddChildView(std::move(text_col));
    layout->SetFlexForView(text_col_ptr, 1);

    UpdateSelectionStyle();
  }

  ~TabListItemView() override = default;

  void DetachOwner() { owner_ = nullptr; }

  tabs::TabHandle handle() const { return handle_; }
  void set_index(size_t index) { index_ = index; }

  void SetSelected(bool selected) {
    if (selected_ == selected) {
      return;
    }
    selected_ = selected;
    UpdateSelectionStyle();
  }

  // views::Button:
  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    UpdateSelectionStyle();
  }

 private:
  void OnPressed() {
    if (owner_) {
      owner_->SelectIndex(index_);
      owner_->CommitAndClose();
    }
  }

  void UpdateSelectionStyle() {
    const bool hovered = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (selected_) {
      SetBackground(views::CreateRoundedRectBackground(
          ui::kColorSysStateHoverOnSubtle, kListRowCornerRadius,
          kListRowBorderThickness));
      SetBorder(views::CreateRoundedRectBorder(kListRowBorderThickness,
                                               kListRowCornerRadius,
                                               ui::kColorSysPrimary));
      title_label_->SetFontList(
          views::Label::GetDefaultFontList().DeriveWithWeight(
              gfx::Font::Weight::MEDIUM));
    } else if (hovered) {
      SetBackground(views::CreateRoundedRectBackground(
          ui::kColorSysStateHoverOnSubtle, kListRowCornerRadius));
      SetBorder(views::CreateEmptyBorder(kListRowBorderThickness));
      title_label_->SetFontList(views::Label::GetDefaultFontList());
    } else {
      SetBackground(nullptr);
      SetBorder(views::CreateEmptyBorder(kListRowBorderThickness));
      title_label_->SetFontList(views::Label::GetDefaultFontList());
    }
  }

  raw_ptr<VisualTabSwitcher> owner_ = nullptr;
  size_t index_ = 0;
  tabs::TabHandle handle_;
  bool selected_ = false;
  raw_ptr<views::Label> title_label_ = nullptr;
};

BEGIN_METADATA(VisualTabSwitcher, TabListItemView)
END_METADATA

VisualTabSwitcher::VisualTabSwitcher(BrowserView* browser_view)
    : browser_view_(browser_view),
      tab_strip_model_(browser_view->browser()->GetTabStripModel()) {}

VisualTabSwitcher::~VisualTabSwitcher() {
  Cleanup();
}

bool VisualTabSwitcher::Start(bool forward) {
  if (!browser_view_ || !tab_strip_model_ || tab_strip_model_->count() < 2) {
    return false;
  }

  if (Profile* profile = browser_view_->browser()->GetProfile()) {
    if (PrefService* prefs = profile->GetPrefs()) {
      use_mru_ = prefs->GetBoolean(prefs::kTabCyclingMRU);
      list_mode_ = prefs->GetBoolean(prefs::kVisualTabSwitcherList);
    }
  }

  CollectTabs();
  if (tabs_.size() < 2) {
    return false;
  }

  CaptureActiveTabThumbnail();

  // Advance selection one step from the starting active tab.
  if (forward) {
    selected_index_ = (selected_index_ + 1) % tabs_.size();
  } else {
    selected_index_ = (selected_index_ + tabs_.size() - 1) % tabs_.size();
  }

  tab_strip_model_->AddObserver(this);

  if (views::Widget* browser_widget = browser_view_->GetWidget()) {
    browser_widget_observation_.Observe(browser_widget);
    if (gfx::NativeWindow native_window = browser_widget->GetNativeWindow()) {
      browser_event_monitor_ = views::EventMonitor::CreateWindowMonitor(
          this, native_window,
          {ui::EventType::kKeyReleased, ui::EventType::kKeyPressed,
           ui::EventType::kMousePressed});
    }
  }

  show_timer_.Start(
      FROM_HERE, kShowDelay,
      base::BindOnce(&VisualTabSwitcher::Show, weak_ptr_factory_.GetWeakPtr()));
  return true;
}

void VisualTabSwitcher::Step(bool forward) {
  if (closing_ || tabs_.empty()) {
    return;
  }

  if (forward) {
    selected_index_ = (selected_index_ + 1) % tabs_.size();
  } else {
    selected_index_ = (selected_index_ + tabs_.size() - 1) % tabs_.size();
  }

  if (!is_shown_) {
    show_timer_.Stop();
    Show();
    return;
  }

  UpdateSelectionUI(/*scroll_to_selected=*/true);
}

void VisualTabSwitcher::SelectIndex(size_t index) {
  if (closing_ || index >= tabs_.size()) {
    return;
  }
  selected_index_ = index;
  if (is_shown_) {
    UpdateSelectionUI(/*scroll_to_selected=*/true);
  }
}

void VisualTabSwitcher::CommitAndClose() {
  if (closing_) {
    return;
  }
  closing_ = true;

  tabs::TabInterface* target_tab = nullptr;
  if (selected_index_ < tabs_.size()) {
    target_tab = tabs_[selected_index_].Get();
  }

  TabStripModel* tab_strip_model = tab_strip_model_;
  BrowserView* browser_view = browser_view_;

  Cleanup();

  if (tab_strip_model && target_tab) {
    const int index = tab_strip_model->GetIndexOfTab(target_tab);
    if (index != TabStripModel::kNoTab) {
      tab_strip_model->ActivateTabAt(
          index,
          TabStripUserGestureDetails(
              TabStripUserGestureDetails::GestureType::kKeyboard));
    }
  }

  if (browser_view) {
    browser_view->ClearVisualTabSwitcher();
  }
}

void VisualTabSwitcher::CancelAndClose() {
  if (closing_) {
    return;
  }
  closing_ = true;

  BrowserView* browser_view = browser_view_;
  Cleanup();

  if (browser_view) {
    browser_view->ClearVisualTabSwitcher();
  }
}

void VisualTabSwitcher::OnEvent(const ui::Event& event) {
  if (closing_) {
    return;
  }

  if (event.type() == ui::EventType::kKeyReleased) {
    if (IsControlKeyCode(event.AsKeyEvent()->key_code())) {
      CommitAndClose();
    }
    return;
  }

  if (event.type() == ui::EventType::kKeyPressed) {
    if (!is_shown_ && event.AsKeyEvent()->key_code() == ui::VKEY_ESCAPE) {
      CancelAndClose();
    }
    return;
  }

  if (event.type() == ui::EventType::kMousePressed && !is_shown_) {
    CancelAndClose();
  }
}

void VisualTabSwitcher::OnWidgetActivationChanged(views::Widget* widget,
                                                  bool active) {
  if (widget == widget_.get() && !active && is_shown_ && !closing_) {
    CancelAndClose();
  }
}

void VisualTabSwitcher::OnWidgetClosing(views::Widget* widget) {
  if (!closing_) {
    CancelAndClose();
  }
}

void VisualTabSwitcher::OnWidgetDestroying(views::Widget* widget) {
  if (widget == widget_.get()) {
    popup_event_monitor_.reset();
    popup_widget_observation_.Reset();
  } else if (browser_view_ && widget == browser_view_->GetWidget()) {
    browser_event_monitor_.reset();
    browser_widget_observation_.Reset();
  }
  if (!closing_) {
    CancelAndClose();
  }
}

void VisualTabSwitcher::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (closing_ || change.type() != TabStripModelChange::kRemoved) {
    return;
  }

  bool any_removed = false;
  for (size_t i = tabs_.size(); i-- > 0;) {
    tabs::TabInterface* tab = tabs_[i].Get();
    if (!tab || tab_strip_model->GetIndexOfTab(tab) == TabStripModel::kNoTab) {
      any_removed = true;
      card_subscriptions_.erase(tabs_[i]);
      tabs_.erase(tabs_.begin() + static_cast<ptrdiff_t>(i));

      if (i < card_views_.size()) {
        TabCardView* view = card_views_[i];
        card_views_.erase(card_views_.begin() + static_cast<ptrdiff_t>(i));
        if (items_container_ && view) {
          view->DetachOwner();
          items_container_->RemoveChildViewT(view);
        }
      }
      if (i < list_item_views_.size()) {
        TabListItemView* view = list_item_views_[i];
        list_item_views_.erase(list_item_views_.begin() +
                               static_cast<ptrdiff_t>(i));
        if (items_container_ && view) {
          view->DetachOwner();
          items_container_->RemoveChildViewT(view);
        }
      }

      if (selected_index_ > i) {
        --selected_index_;
      }
    }
  }

  if (!any_removed) {
    return;
  }

  if (tabs_.empty()) {
    CancelAndClose();
    return;
  }

  if (selected_index_ >= tabs_.size()) {
    selected_index_ = tabs_.size() - 1;
  }

  for (size_t i = 0; i < card_views_.size(); ++i) {
    card_views_[i]->set_index(i);
  }
  for (size_t i = 0; i < list_item_views_.size(); ++i) {
    list_item_views_[i]->set_index(i);
  }

  if (is_shown_) {
    PositionWidget();
    widget_->LayoutRootViewIfNecessary();
    UpdateSelectionUI(/*scroll_to_selected=*/true);
  }
}

void VisualTabSwitcher::CollectTabs() {
  tabs_.clear();
  selected_index_ = 0;

  if (!tab_strip_model_ || tab_strip_model_->empty()) {
    return;
  }

  tabs::TabInterface* active_tab = tab_strip_model_->GetActiveTab();

  if (use_mru_) {
    for (int i = 0; i < tab_strip_model_->count(); ++i) {
      tabs_.push_back(tab_strip_model_->GetTabAtIndex(i)->GetHandle());
    }

    std::stable_sort(
        tabs_.begin(), tabs_.end(),
        [active_tab](tabs::TabHandle a_handle, tabs::TabHandle b_handle) {
          tabs::TabInterface* a = a_handle.Get();
          tabs::TabInterface* b = b_handle.Get();
          if (a == active_tab || b == active_tab) {
            return a == active_tab && b != active_tab;
          }
          return a->GetContents()->GetLastActiveTimeTicks() >
                 b->GetContents()->GetLastActiveTimeTicks();
        });

    if (!list_mode_) {
      const int max_tabs = GetConfiguredMaxTabs();
      if (max_tabs >= 2 && tabs_.size() > static_cast<size_t>(max_tabs)) {
        tabs_.resize(static_cast<size_t>(max_tabs));
      }
    }
    selected_index_ = 0;
  } else {
    for (int i = 0; i < tab_strip_model_->count(); ++i) {
      tabs::TabInterface* tab = tab_strip_model_->GetTabAtIndex(i);
      if (tab == active_tab ||
          tab_strip_model_->IsTabEligibleForSequentialCycling(i)) {
        if (tab == active_tab) {
          selected_index_ = tabs_.size();
        }
        tabs_.push_back(tab->GetHandle());
      }
    }
  }
}

void VisualTabSwitcher::CaptureActiveTabThumbnail() {
  if (!tab_strip_model_) {
    return;
  }
  if (tabs::TabInterface* active_tab = tab_strip_model_->GetActiveTab()) {
    if (ThumbnailTabHelper* helper = ThumbnailTabHelper::From(active_tab)) {
      helper->CaptureThumbnailOnTabBackgrounded();
    }
  }
}

void VisualTabSwitcher::Show() {
  if (closing_ || is_shown_ || !browser_view_ || tabs_.size() < 2) {
    return;
  }

  views::Widget* browser_widget = browser_view_->GetWidget();
  if (!browser_widget) {
    return;
  }

  is_shown_ = true;

  widget_delegate_ = std::make_unique<views::WidgetDelegate>();
  widget_delegate_->SetCanActivate(true);
  widget_delegate_->SetShowTitle(false);
  widget_delegate_->SetAccessibleTitle(
      l10n_util::GetStringUTF16(IDS_VISUAL_TAB_SWITCHER_TITLE));

  auto content = std::make_unique<SwitcherContentView>(this);
  content_view_ = content.get();

  if (list_mode_) {
    BuildListUI(content_view_);
  } else {
    BuildThumbnailStripUI(content_view_);
  }

  widget_delegate_->SetContentsView(std::move(content));

  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_POPUP);
  params.delegate = widget_delegate_.get();
  params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
  params.shadow_type = views::Widget::InitParams::ShadowType::kDrop;
  params.shadow_elevation = kPopupShadowElevation;
  params.rounded_corners = gfx::RoundedCornersF(kPopupCornerRadius);
  params.activatable = views::Widget::InitParams::Activatable::kYes;
  params.z_order = ui::ZOrderLevel::kFloatingWindow;
  params.parent = browser_widget->GetNativeView();
  params.name = "VisualTabSwitcher";

  widget_ = std::make_unique<views::Widget>();
  widget_->Init(std::move(params));
  popup_widget_observation_.Observe(widget_.get());

  PositionWidget();
  widget_->LayoutRootViewIfNecessary();
  UpdateSelectionUI(/*scroll_to_selected=*/true);

  widget_->Show();
  if (content_view_) {
    content_view_->RequestFocus();
  }

  if (gfx::NativeWindow popup_window = widget_->GetNativeWindow()) {
    popup_event_monitor_ = views::EventMonitor::CreateWindowMonitor(
        this, popup_window, {ui::EventType::kKeyReleased});
  }
}

void VisualTabSwitcher::BuildThumbnailStripUI(views::View* root) {
  auto* root_layout = root->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(),
      kFooterTopMargin));
  root_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  auto scroll_view = std::make_unique<views::ScrollView>();
  scroll_view->SetHorizontalScrollBarMode(
      views::ScrollView::ScrollBarMode::kEnabled);
  scroll_view->SetVerticalScrollBarMode(
      views::ScrollView::ScrollBarMode::kDisabled);
  scroll_view->SetDrawOverflowIndicator(false);
  scroll_view->SetBackgroundColor(std::nullopt);

  auto row = std::make_unique<views::View>();
  auto* row_layout = row->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal,
      gfx::Insets::VH(kStripVerticalPad, 0), kCardSpacing));
  row_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStart);

  card_views_.clear();
  card_views_.reserve(tabs_.size());
  for (size_t i = 0; i < tabs_.size(); ++i) {
    tabs::TabInterface* tab = tabs_[i].Get();
    auto card = std::make_unique<TabCardView>(
        this, i, tabs_[i], GetTabTitle(tab), GetTabFavicon(tab));
    card_views_.push_back(row->AddChildView(std::move(card)));
  }

  items_container_ = scroll_view->SetContents(std::move(row));
  scroll_subscription_ = scroll_view->AddContentsScrolledCallback(
      base::BindRepeating(&VisualTabSwitcher::UpdateVisibleThumbnails,
                          weak_ptr_factory_.GetWeakPtr()));
  scroll_view_ = root->AddChildView(std::move(scroll_view));

  // Footer showing full title, domain subtitle, and position counter.
  auto footer = std::make_unique<views::View>();
  auto* footer_layout =
      footer->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(0, 4),
          12));
  footer_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);

  auto text_col = std::make_unique<views::View>();
  auto* text_layout =
      text_col->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical, gfx::Insets(), 2));
  text_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  auto title_label = std::make_unique<views::Label>();
  title_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  title_label->SetElideBehavior(gfx::ELIDE_TAIL);
  title_label->SetAutoColorReadabilityEnabled(false);
  title_label->SetEnabledColor(ui::kColorSysOnSurface);
  title_label->SetFontList(views::Label::GetDefaultFontList()
                               .DeriveWithSizeDelta(1)
                               .DeriveWithWeight(gfx::Font::Weight::SEMIBOLD));
  footer_title_label_ = text_col->AddChildView(std::move(title_label));

  auto url_label = std::make_unique<views::Label>();
  url_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  url_label->SetElideBehavior(gfx::ELIDE_TAIL);
  url_label->SetAutoColorReadabilityEnabled(false);
  url_label->SetEnabledColor(ui::kColorSysOnSurfaceSubtle);
  url_label->SetFontList(
      views::Label::GetDefaultFontList().DeriveWithSizeDelta(-1));
  footer_url_label_ = text_col->AddChildView(std::move(url_label));

  auto* text_col_ptr = footer->AddChildView(std::move(text_col));
  footer_layout->SetFlexForView(text_col_ptr, 1);

  auto counter_label = std::make_unique<views::Label>();
  counter_label->SetHorizontalAlignment(gfx::ALIGN_RIGHT);
  counter_label->SetAutoColorReadabilityEnabled(false);
  counter_label->SetEnabledColor(ui::kColorSysOnSurfaceSubtle);
  counter_label->SetFontList(
      views::Label::GetDefaultFontList().DeriveWithSizeDelta(-1));
  footer_counter_label_ = footer->AddChildView(std::move(counter_label));

  root->AddChildView(std::move(footer));
}

void VisualTabSwitcher::BuildListUI(views::View* root) {
  auto* root_layout = root->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), kListPaneGap));
  root_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  // Left pane: scrollable tab list.
  auto scroll_view = std::make_unique<views::ScrollView>();
  scroll_view->SetHorizontalScrollBarMode(
      views::ScrollView::ScrollBarMode::kDisabled);
  scroll_view->SetVerticalScrollBarMode(
      views::ScrollView::ScrollBarMode::kEnabled);
  scroll_view->SetDrawOverflowIndicator(false);
  scroll_view->SetBackgroundColor(std::nullopt);
  scroll_view->ClipHeightTo(0, kListMaxHeight);

  auto list_col = std::make_unique<views::View>();
  auto* list_layout =
      list_col->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical, gfx::Insets(),
          kListRowSpacing));
  list_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  list_item_views_.clear();
  list_item_views_.reserve(tabs_.size());
  for (size_t i = 0; i < tabs_.size(); ++i) {
    tabs::TabInterface* tab = tabs_[i].Get();
    auto item = std::make_unique<TabListItemView>(
        this, i, tabs_[i], GetTabTitle(tab), GetTabSubtitle(tab),
        GetTabFavicon(tab));
    list_item_views_.push_back(list_col->AddChildView(std::move(item)));
  }

  items_container_ = scroll_view->SetContents(std::move(list_col));
  scroll_view_ = root->AddChildView(std::move(scroll_view));

  // Right pane: large side preview + full tab details.
  auto preview_pane = std::make_unique<views::View>();
  preview_pane->SetPreferredSize(gfx::Size(kListPreviewWidth, 0));
  auto* preview_layout =
      preview_pane->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical, gfx::Insets(),
          kListPreviewPaneSpacing));
  preview_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  auto preview_frame = std::make_unique<views::View>();
  preview_frame->SetPreferredSize(
      gfx::Size(kListPreviewWidth, kListPreviewHeight));
  preview_frame->SetLayoutManager(std::make_unique<views::FillLayout>());
  preview_frame->SetBackground(views::CreateRoundedRectBackground(
      ui::kColorSysSurface3, kListPreviewCornerRadius, 1));
  preview_frame->SetBorder(views::CreateRoundedRectBorder(
      1, kListPreviewCornerRadius, ui::kColorBubbleBorder));

  auto placeholder = std::make_unique<views::ImageView>();
  placeholder->SetImageSize(
      gfx::Size(kListPlaceholderFaviconSize, kListPlaceholderFaviconSize));
  placeholder->SetHorizontalAlignment(views::ImageView::Alignment::kCenter);
  placeholder->SetVerticalAlignment(views::ImageView::Alignment::kCenter);
  list_preview_favicon_ = preview_frame->AddChildView(std::move(placeholder));

  auto preview_image = std::make_unique<views::ImageView>();
  preview_image->SetCornerRadius(kListPreviewCornerRadius - 1);
  preview_image->SetHorizontalAlignment(views::ImageView::Alignment::kCenter);
  preview_image->SetVerticalAlignment(views::ImageView::Alignment::kCenter);
  preview_image->SetVisible(false);
  list_preview_image_ = preview_frame->AddChildView(std::move(preview_image));

  preview_pane->AddChildView(std::move(preview_frame));

  auto title_label = std::make_unique<views::Label>();
  title_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  title_label->SetMultiLine(true);
  title_label->SetMaxLines(2);
  title_label->SetElideBehavior(gfx::ELIDE_TAIL);
  title_label->SetAutoColorReadabilityEnabled(false);
  title_label->SetEnabledColor(ui::kColorSysOnSurface);
  title_label->SetFontList(views::Label::GetDefaultFontList()
                               .DeriveWithSizeDelta(1)
                               .DeriveWithWeight(gfx::Font::Weight::SEMIBOLD));
  footer_title_label_ = preview_pane->AddChildView(std::move(title_label));

  auto meta_row = std::make_unique<views::View>();
  auto* meta_layout =
      meta_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 8));
  meta_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);

  auto url_label = std::make_unique<views::Label>();
  url_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  url_label->SetElideBehavior(gfx::ELIDE_TAIL);
  url_label->SetAutoColorReadabilityEnabled(false);
  url_label->SetEnabledColor(ui::kColorSysOnSurfaceSubtle);
  url_label->SetFontList(
      views::Label::GetDefaultFontList().DeriveWithSizeDelta(-1));
  footer_url_label_ = meta_row->AddChildView(std::move(url_label));
  meta_layout->SetFlexForView(footer_url_label_, 1);

  auto counter_label = std::make_unique<views::Label>();
  counter_label->SetHorizontalAlignment(gfx::ALIGN_RIGHT);
  counter_label->SetAutoColorReadabilityEnabled(false);
  counter_label->SetEnabledColor(ui::kColorSysOnSurfaceSubtle);
  counter_label->SetFontList(
      views::Label::GetDefaultFontList().DeriveWithSizeDelta(-1));
  footer_counter_label_ = meta_row->AddChildView(std::move(counter_label));

  preview_pane->AddChildView(std::move(meta_row));

  root->AddChildView(std::move(preview_pane));
}

void VisualTabSwitcher::PositionWidget() {
  if (!widget_ || !content_view_ || !browser_view_) {
    return;
  }

  views::Widget* browser_widget = browser_view_->GetWidget();
  if (!browser_widget) {
    return;
  }

  const gfx::Rect anchor_bounds = browser_view_->GetBoundsInScreen();
  gfx::Rect work_area = anchor_bounds;
  if (display::Screen* screen = display::Screen::Get()) {
    work_area =
        screen->GetDisplayNearestWindow(browser_widget->GetNativeWindow())
            .work_area();
  }
  work_area.Inset(kWorkAreaMargin);

  const int max_width = std::max(
      kCardWidth + 2 * kPopupPadding,
      std::min(work_area.width(),
               static_cast<int>(std::lround(work_area.width() *
                                            kMaxWorkAreaWidthFraction))));
  const int max_height = std::max(
      200, std::min(work_area.height(),
                    static_cast<int>(std::lround(work_area.height() *
                                                 kMaxWorkAreaHeightFraction))));

  if (!list_mode_ && scroll_view_ && items_container_) {
    const gfx::Size row_pref = items_container_->GetPreferredSize();
    const int avail_strip_width = std::max(kCardWidth, max_width - 2 * kPopupPadding);
    const int strip_width = std::min(row_pref.width(), avail_strip_width);
    const int scrollbar_pad = row_pref.width() > avail_strip_width
                                  ? scroll_view_->GetScrollBarLayoutHeight()
                                  : 0;
    scroll_view_->SetPreferredSize(
        gfx::Size(strip_width, row_pref.height() + scrollbar_pad));
  } else if (list_mode_ && scroll_view_ && items_container_) {
    int preview_pane_height = kListPreviewHeight + 2 * kListPreviewPaneSpacing;
    if (footer_title_label_ && footer_counter_label_) {
      preview_pane_height += 2 * footer_title_label_->GetLineHeight() +
                             footer_counter_label_->GetLineHeight();
    }
    const int max_list_height =
        std::max(preview_pane_height,
                 std::min(kListMaxHeight, max_height - 2 * kPopupPadding));
    const int list_height =
        std::clamp(items_container_->GetHeightForWidth(kListPaneWidth),
                   preview_pane_height, max_list_height);
    scroll_view_->ClipHeightTo(0, list_height);
    scroll_view_->SetPreferredSize(gfx::Size(kListPaneWidth, list_height));
  }

  gfx::Size preferred_size = content_view_->GetPreferredSize();
  preferred_size.set_width(std::min(preferred_size.width(), max_width));
  preferred_size.set_height(std::min(preferred_size.height(), max_height));

  gfx::Rect popup_bounds(
      anchor_bounds.CenterPoint().x() - preferred_size.width() / 2,
      anchor_bounds.CenterPoint().y() - preferred_size.height() / 2,
      preferred_size.width(), preferred_size.height());
  popup_bounds.AdjustToFit(work_area);

  widget_->SetBounds(popup_bounds);
}

void VisualTabSwitcher::UpdateSelectionUI(bool scroll_to_selected) {
  if (list_mode_) {
    for (size_t i = 0; i < list_item_views_.size(); ++i) {
      list_item_views_[i]->SetSelected(i == selected_index_);
    }
    if (scroll_to_selected && selected_index_ < list_item_views_.size()) {
      list_item_views_[selected_index_]->ScrollViewToVisible();
    }
    UpdateListPreview();
  } else {
    for (size_t i = 0; i < card_views_.size(); ++i) {
      card_views_[i]->SetSelected(i == selected_index_);
    }
    if (scroll_to_selected && selected_index_ < card_views_.size()) {
      card_views_[selected_index_]->ScrollViewToVisible();
    }
    UpdateVisibleThumbnails();
  }

  UpdateFooterLabels();
}

void VisualTabSwitcher::UpdateFooterLabels() {
  if (selected_index_ >= tabs_.size()) {
    return;
  }

  tabs::TabInterface* tab = tabs_[selected_index_].Get();
  if (footer_title_label_) {
    footer_title_label_->SetText(GetTabTitle(tab));
  }
  if (footer_url_label_) {
    const std::u16string subtitle = GetTabSubtitle(tab);
    footer_url_label_->SetText(subtitle);
    footer_url_label_->SetVisible(!subtitle.empty());
  }
  if (footer_counter_label_) {
    footer_counter_label_->SetText(
        FormatTabCounter(selected_index_, tabs_.size()));
  }
}

void VisualTabSwitcher::UpdateVisibleThumbnails() {
  if (closing_ || list_mode_ || !scroll_view_) {
    return;
  }

  gfx::Rect visible_rect = scroll_view_->GetVisibleRect();
  // Prefetch one card width past each edge for smooth horizontal scrolling.
  visible_rect.Inset(gfx::Insets::VH(0, -(kCardWidth + kCardSpacing)));

  std::set<tabs::TabHandle> desired_handles;
  for (size_t i = 0; i < card_views_.size(); ++i) {
    TabCardView* card = card_views_[i];
    const bool is_visible = visible_rect.IsEmpty()
                                ? i < 8
                                : card->bounds().Intersects(visible_rect);
    if (is_visible || i == selected_index_) {
      desired_handles.insert(card->handle());
    }
  }

  // Drop subscriptions for cards that scrolled out of view.
  for (auto it = card_subscriptions_.begin(); it != card_subscriptions_.end();) {
    if (!desired_handles.contains(it->first)) {
      it = card_subscriptions_.erase(it);
    } else {
      ++it;
    }
  }

  const gfx::Size size_hint(kCardPreviewWidth, kCardPreviewHeight);
  for (tabs::TabHandle handle : desired_handles) {
    if (card_subscriptions_.contains(handle)) {
      continue;
    }
    std::unique_ptr<ThumbnailImage::Subscription> subscription;
    SubscribeThumbnail(handle, size_hint, &subscription);
    if (subscription) {
      card_subscriptions_[handle] = std::move(subscription);
    }
  }
}

void VisualTabSwitcher::UpdateListPreview() {
  if (closing_ || !list_mode_ || selected_index_ >= tabs_.size()) {
    return;
  }

  list_preview_subscription_.reset();

  tabs::TabHandle handle = tabs_[selected_index_];
  tabs::TabInterface* tab = handle.Get();
  if (list_preview_favicon_) {
    list_preview_favicon_->SetImage(GetTabFavicon(tab));
    list_preview_favicon_->SetVisible(true);
  }
  if (list_preview_image_) {
    list_preview_image_->SetImage(ui::ImageModel());
    list_preview_image_->SetVisible(false);
  }

  SubscribeThumbnail(handle, gfx::Size(kListPreviewWidth, kListPreviewHeight),
                     &list_preview_subscription_);
}

void VisualTabSwitcher::SubscribeThumbnail(
    tabs::TabHandle handle,
    const gfx::Size& size_hint,
    std::unique_ptr<ThumbnailImage::Subscription>* slot) {
  tabs::TabInterface* tab = handle.Get();
  if (!tab) {
    return;
  }
  ThumbnailTabHelper* helper = ThumbnailTabHelper::From(tab);
  if (!helper) {
    return;
  }
  scoped_refptr<ThumbnailImage> thumbnail = helper->thumbnail();
  if (!thumbnail) {
    return;
  }

  auto subscription = thumbnail->Subscribe();
  subscription->SetSizeHint(size_hint);
  subscription->SetUncompressedImageCallback(
      base::BindRepeating(&VisualTabSwitcher::OnThumbnailReceived,
                          weak_ptr_factory_.GetWeakPtr(), handle));
  *slot = std::move(subscription);
  thumbnail->RequestThumbnailImage();
}

void VisualTabSwitcher::OnThumbnailReceived(tabs::TabHandle handle,
                                            gfx::ImageSkia image) {
  if (closing_) {
    return;
  }

  if (list_mode_) {
    if (selected_index_ < tabs_.size() && tabs_[selected_index_] == handle) {
      ApplyPreviewImage(
          list_preview_image_, list_preview_favicon_, image,
          gfx::Size(kListPreviewWidth - 2, kListPreviewHeight - 2));
    }
    return;
  }

  for (TabCardView* card : card_views_) {
    if (card->handle() == handle) {
      card->SetThumbnail(image);
      break;
    }
  }
}

void VisualTabSwitcher::Cleanup() {
  show_timer_.Stop();
  weak_ptr_factory_.InvalidateWeakPtrs();

  popup_event_monitor_.reset();
  browser_event_monitor_.reset();
  popup_widget_observation_.Reset();
  browser_widget_observation_.Reset();

  if (tab_strip_model_) {
    tab_strip_model_->RemoveObserver(this);
    tab_strip_model_ = nullptr;
  }

  scroll_subscription_ = {};
  card_subscriptions_.clear();
  list_preview_subscription_.reset();

  if (content_view_) {
    content_view_->DetachOwner();
    content_view_ = nullptr;
  }
  for (TabCardView* card : card_views_) {
    card->DetachOwner();
  }
  card_views_.clear();
  for (TabListItemView* item : list_item_views_) {
    item->DetachOwner();
  }
  list_item_views_.clear();

  scroll_view_ = nullptr;
  items_container_ = nullptr;
  list_preview_image_ = nullptr;
  list_preview_favicon_ = nullptr;
  footer_title_label_ = nullptr;
  footer_url_label_ = nullptr;
  footer_counter_label_ = nullptr;
  browser_view_ = nullptr;

  if (widget_) {
    widget_->Hide();
  }
}
