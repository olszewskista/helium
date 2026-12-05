// Copyright 2026 The Helium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_HELIUM_VISUAL_TAB_SWITCHER_H_
#define CHROME_BROWSER_UI_VIEWS_HELIUM_VISUAL_TAB_SWITCHER_H_

#include <cstddef>
#include <map>
#include <memory>
#include <vector>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/thumbnails/thumbnail_image.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/events/event_observer.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

class BrowserView;
class TabStripModel;

namespace gfx {
class ImageSkia;
}  // namespace gfx

namespace views {
class EventMonitor;
class ImageView;
class Label;
class ScrollView;
class View;
class WidgetDelegate;
}  // namespace views

// Displays a Firefox-style visual overlay for cycling through tabs with
// Ctrl+Tab / Ctrl+Shift+Tab in MRU (or sequential) order.
//
// A brief reveal delay keeps quick Ctrl+Tab taps instant with no popup flash,
// while holding Ctrl or pressing Tab a second time immediately reveals the
// preview strip (or list+preview layout). Releasing Ctrl commits the selected
// tab; pressing Escape cancels without switching.
class VisualTabSwitcher : public ui::EventObserver,
                          public views::WidgetObserver,
                          public TabStripModelObserver {
 public:
  explicit VisualTabSwitcher(BrowserView* browser_view);

  VisualTabSwitcher(const VisualTabSwitcher&) = delete;
  VisualTabSwitcher& operator=(const VisualTabSwitcher&) = delete;

  ~VisualTabSwitcher() override;

  // Starts a new tab switching session and steps once in |forward| direction.
  // Returns false if fewer than two eligible tabs exist.
  bool Start(bool forward);

  // Advances selection by one tab in |forward| direction. Immediately reveals
  // the popup if it is still waiting on the initial show delay.
  void Step(bool forward);

  // Selects a specific tab entry by index in the switcher.
  void SelectIndex(size_t index);

  // Activates the currently selected tab and dismisses the switcher.
  void CommitAndClose();

  // Dismisses the switcher without changing the active tab.
  void CancelAndClose();

  bool is_list_mode() const { return list_mode_; }
  size_t tab_count() const { return tabs_.size(); }

 private:
  class SwitcherContentView;
  class TabCardView;
  class TabListItemView;

  // ui::EventObserver:
  void OnEvent(const ui::Event& event) override;

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  void OnWidgetClosing(views::Widget* widget) override;
  void OnWidgetDestroying(views::Widget* widget) override;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;

  void CollectTabs();
  void CaptureActiveTabThumbnail();
  void Show();
  void BuildThumbnailStripUI(views::View* root);
  void BuildListUI(views::View* root);
  void PositionWidget();

  void UpdateSelectionUI(bool scroll_to_selected);
  void UpdateFooterLabels();
  void UpdateVisibleThumbnails();
  void UpdateListPreview();
  void SubscribeThumbnail(tabs::TabHandle handle,
                          const gfx::Size& size_hint,
                          std::unique_ptr<ThumbnailImage::Subscription>* slot);
  void OnThumbnailReceived(tabs::TabHandle handle, gfx::ImageSkia image);

  void Cleanup();

  raw_ptr<BrowserView> browser_view_ = nullptr;
  raw_ptr<TabStripModel> tab_strip_model_ = nullptr;

  bool use_mru_ = true;
  bool list_mode_ = false;
  bool is_shown_ = false;
  bool closing_ = false;

  std::vector<tabs::TabHandle> tabs_;
  size_t selected_index_ = 0;

  base::OneShotTimer show_timer_;

  // Widget and widget delegate owned by this controller. Declared before
  // `popup_event_monitor_` so the event monitor is destroyed first.
  std::unique_ptr<views::WidgetDelegate> widget_delegate_;
  std::unique_ptr<views::Widget> widget_;

  raw_ptr<SwitcherContentView> content_view_ = nullptr;
  raw_ptr<views::ScrollView> scroll_view_ = nullptr;
  raw_ptr<views::View> items_container_ = nullptr;
  std::vector<raw_ptr<TabCardView>> card_views_;
  std::vector<raw_ptr<TabListItemView>> list_item_views_;

  // Side preview views (list mode).
  raw_ptr<views::ImageView> list_preview_image_ = nullptr;
  raw_ptr<views::ImageView> list_preview_favicon_ = nullptr;
  std::unique_ptr<ThumbnailImage::Subscription> list_preview_subscription_;

  // Footer / detail labels (both modes).
  raw_ptr<views::Label> footer_title_label_ = nullptr;
  raw_ptr<views::Label> footer_url_label_ = nullptr;
  raw_ptr<views::Label> footer_counter_label_ = nullptr;

  // Active thumbnail subscriptions for visible cards in thumbnail mode.
  std::map<tabs::TabHandle, std::unique_ptr<ThumbnailImage::Subscription>>
      card_subscriptions_;
  base::CallbackListSubscription scroll_subscription_;

  std::unique_ptr<views::EventMonitor> browser_event_monitor_;
  std::unique_ptr<views::EventMonitor> popup_event_monitor_;

  base::ScopedObservation<views::Widget, views::WidgetObserver>
      browser_widget_observation_{this};
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      popup_widget_observation_{this};

  base::WeakPtrFactory<VisualTabSwitcher> weak_ptr_factory_{this};
};

#endif  // CHROME_BROWSER_UI_VIEWS_HELIUM_VISUAL_TAB_SWITCHER_H_
