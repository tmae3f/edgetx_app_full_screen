/*
 * Copyright (C) EdgeTX
 *
 * Based on code named
 *   opentx - https://github.com/opentx/opentx
 *   th9x - http://code.google.com/p/th9x
 *   er9x - http://code.google.com/p/er9x
 *   gruvin9x - http://code.google.com/p/gruvin9x
 *
 * License GPLv2: http://www.gnu.org/licenses/gpl-2.0.html
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include "view_main.h"

#include "model_select.h"
#include "edgetx.h"
#include "topbar.h"
#include "quick_menu.h"
#include "view_channels.h"
#include "screen_setup.h"
#include "widget.h"
#include "layer.h"

static void saveViewId(unsigned view)
{
  if (view != g_model.view) {
    TRACE("save view #%d", view);
    g_model.view = view;
    storageDirty(EE_MODEL);
  }
}

static void tile_view_deleted_cb(lv_event_t* e)
{
  lv_obj_t* target = lv_event_get_target(e);
  lv_obj_t* obj = lv_event_get_current_target(e);

  // LV_EVENT_CHILD_DELETED is bubbled to all parents, so
  // we'd better make sure this is one of our own.
  if (obj == target) {
    TRACE("CHILD_DELETED tile[%d]", lv_event_get_user_data(e));
    lv_obj_del(obj);
  }
}

static void tile_view_scroll_begin(lv_event_t * e)
{
	lv_anim_t* a = (lv_anim_t*)lv_event_get_param(e);
	if (a) a->time = 0;
}

static void tile_view_scroll(lv_event_t* e)
{
  auto viewMain = ViewMain::instance();
  if (viewMain) {
    viewMain->updateTopbarVisibility();
  }
}

static void tile_view_scroll_end(lv_event_t* e)
{
  auto viewMain = ViewMain::instance();
  if (viewMain) {
    auto view = viewMain->getCurrentMainView();
    saveViewId(view);
  }
}

ViewMain* ViewMain::_instance = nullptr;

ViewMain* ViewMain::instance()
{
  if (!_instance) _instance = new ViewMain();
  return _instance;
}

ViewMain::ViewMain() :
    NavWindow(MainWindow::instance(), MainWindow::instance()->getRect())
{
  pushLayer();

  tile_view = lv_tileview_create(lvobj);
  lv_obj_set_pos(tile_view, rect.x, rect.y);
  lv_obj_set_size(tile_view, rect.w, rect.h);
  lv_obj_set_scrollbar_mode(tile_view, LV_SCROLLBAR_MODE_OFF);
  lv_obj_clear_flag(tile_view, LV_OBJ_FLAG_SCROLL_ELASTIC);

  lv_obj_add_flag(tile_view, LV_OBJ_FLAG_EVENT_BUBBLE);
  lv_obj_set_user_data(tile_view, this);
  lv_obj_add_event_cb(tile_view, tile_view_scroll_begin, LV_EVENT_SCROLL_BEGIN, NULL);
  lv_obj_add_event_cb(tile_view, tile_view_scroll, LV_EVENT_SCROLL, nullptr);
  lv_obj_add_event_cb(tile_view, tile_view_scroll_end, LV_EVENT_SCROLL_END, nullptr);

  // create last to be on top
  topbar = new TopBar(this);
}

ViewMain::~ViewMain() { _instance = nullptr; }

void ViewMain::deleteLater(bool detach, bool trash)
{
  NavWindow::deleteLater(detach, trash);
  QuickMenu::shutdownQuickMenu();
}

void ViewMain::addMainView(WidgetsContainer* view, uint32_t viewId)
{
  TRACE("addMainView(0x%p, %d)", view, viewId);

  auto tile =
      lv_tileview_add_tile(tile_view, viewId, 0, LV_DIR_LEFT | LV_DIR_RIGHT);

  auto view_obj = view->getLvObj();
  lv_obj_set_parent(view_obj, tile);

  auto user_data = (void*)(intptr_t)viewId;
  lv_obj_add_event_cb(tile, tile_view_deleted_cb, LV_EVENT_CHILD_DELETED,
                      user_data);

  view->show();  
}

void ViewMain::setTopbarVisible(float visible) { topbar->setVisible(visible); }
void ViewMain::setEdgeTxButtonVisible(float visible) { topbar->setEdgeTxButtonVisible(visible); }

unsigned ViewMain::getMainViewsCount() const
{
  return lv_obj_get_child_cnt(tile_view);
}

rect_t ViewMain::getMainZone(rect_t zone, bool hasTopbar) const
{
  if (isVisible) {
    auto visibleHeight = topbar->getVisibleHeight(hasTopbar ? 1.0 : 0.0);
    zone.y += visibleHeight;
    zone.h -= visibleHeight;
    return zone;
  } else {
    return {0, 0, LCD_W, LCD_H};
  }
}

unsigned ViewMain::getCurrentMainView() const
{
  return lv_obj_get_scroll_x(tile_view) / width();
}

void ViewMain::setCurrentMainView(unsigned viewId)
{
  lv_obj_set_tile_id(tile_view, viewId, 0, LV_ANIM_OFF);
}

void setRequestedMainView(uint8_t view) { g_model.view = view; }

void ViewMain::nextMainView()
{
  auto view = getCurrentMainView();
  if (++view >= getMainViewsCount()) view = 0;

  setCurrentMainView(view);
  saveViewId(view);
}

void ViewMain::previousMainView()
{
  auto view = getCurrentMainView();
  if (view > 0)
    view--;
  else
    view = getMainViewsCount() - 1;

  setCurrentMainView(view);
  saveViewId(view);
}

TopBar* ViewMain::getTopbar() { return topbar; }

void ViewMain::updateTopbarVisibility()
{
  if (!tile_view) return;

  coord_t scrollPos = lv_obj_get_scroll_x(tile_view);
  coord_t pageWidth = width();
  if (!pageWidth) return;

  int leftScroll = scrollPos % width();
  if (leftScroll == 0) {
    int view = scrollPos / pageWidth;
    setTopbarVisible(hasTopbar(view));
    setEdgeTxButtonVisible(hasTopbar(view) || isAppMode(view));
  } else {
    int leftIdx = scrollPos / pageWidth;
    bool leftTopbar = hasTopbar(leftIdx);
    bool rightTopbar = hasTopbar(leftIdx + 1);

    float ratio;

    if (leftTopbar && rightTopbar) {
      ratio = 1.0;
    } else if (leftTopbar) {
      // scrolling from a screen with Topbar
      ratio = 1.0 - (float)leftScroll / (float)pageWidth;
    } else if (rightTopbar) {
      // scrolling to a screen with Topbar
      ratio = (float)leftScroll / (float)pageWidth;
    } else {
      ratio = 0.0;
    }

    setTopbarVisible(ratio);

    leftTopbar = hasTopbar(leftIdx) || isAppMode(leftIdx);
    rightTopbar = hasTopbar(leftIdx + 1) || isAppMode(leftIdx + 1);

    ratio = (float)leftScroll / (float)pageWidth;

    if (leftTopbar && rightTopbar) {
      ratio = 1.0;
    } else if (leftTopbar) {
      // scrolling from a screen with Topbar
      ratio = 1.0 - (float)leftScroll / (float)pageWidth;
    } else if (rightTopbar) {
      // scrolling to a screen with Topbar
      ratio = (float)leftScroll / (float)pageWidth;
    } else {
      ratio = 0.0;
    }

    setEdgeTxButtonVisible(ratio);
  }
}

#if defined(HARDWARE_KEYS)
void ViewMain::doKeyShortcut(event_t event)
{
  QMPage pg = g_eeGeneral.getKeyShortcut(event);
  if (pg == QM_OPEN_QUICK_MENU) {
    if (!viewMainMenu) openMenu();
  } else {
    if (viewMainMenu)
      viewMainMenu->closeMenu();
    QuickMenu::openPage(pg);
  }
}
void ViewMain::onPressSYS() { doKeyShortcut(EVT_KEY_BREAK(KEY_SYS)); }
void ViewMain::onLongPressSYS() { doKeyShortcut(EVT_KEY_LONG(KEY_SYS)); }
void ViewMain::onPressMDL() { doKeyShortcut(EVT_KEY_BREAK(KEY_MODEL)); }
void ViewMain::onLongPressMDL() { doKeyShortcut(EVT_KEY_LONG(KEY_MODEL)); }
void ViewMain::onPressTELE() { doKeyShortcut(EVT_KEY_BREAK(KEY_TELE)); }
void ViewMain::onLongPressTELE() { doKeyShortcut(EVT_KEY_LONG(KEY_TELE)); }
void ViewMain::onPressPGUP()
{
  if (!widget_select) {
    if (viewMainMenu) viewMainMenu->closeMenu();
    previousMainView();
  }
}
void ViewMain::onPressPGDN()
{
  if (!widget_select) {
    if (viewMainMenu) viewMainMenu->closeMenu();
    nextMainView();
  }
}
#endif

void ViewMain::onClicked()
{
  // App mode: ENTER goes (back) into the app. The quick menu is still
  // available from the EdgeTX button and the SYS key.
  if (enterAppFullscreen()) return;
  openMenu();
}

void ViewMain::onCancel()
{
  if (widget_select) {
    enableWidgetSelect(false);
  }
}

void ViewMain::refreshWidgetSelectTimer()
{
  widgetSelectCancelTime = get_tmr10ms() + 1000; // 10 seconds
}

void ViewMain::enableWidgetSelect(bool enable)
{
  TRACE("enableWidgetSelect(%d)", enable);
  if (widget_select == enable) return;
  widget_select = enable;

  lv_obj_t* tile = lv_tileview_get_tile_act(tile_view);
  if (!tile) return;

  auto cont_obj = lv_obj_get_child(tile, 0);
  if (!cont_obj) return;

  auto cont = (WidgetsContainer*)lv_obj_get_user_data(cont_obj);

  for (uint32_t i = 0; i < cont->getZonesCount(); i++) {
    Widget* widget = cont->getWidget(i);
    if (widget)
      widget->enableFocus(enable);
  }

  if (enable) {
    lv_obj_clear_flag(tile_view, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(tile_view, LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
    lv_obj_clear_flag(tile_view, LV_OBJ_FLAG_SCROLL_CHAIN_VER);

    refreshWidgetSelectTimer();
  } else {
    lv_obj_add_flag(tile_view, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(tile_view, LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
    lv_obj_add_flag(tile_view, LV_OBJ_FLAG_SCROLL_CHAIN_VER);

    widgetSelectCancelTime = 0;
  }
}

void ViewMain::openMenu()
{
  viewMainMenu = QuickMenu::openQuickMenu([=]() { viewMainMenu = nullptr; });
}

bool ViewMain::onLongPress()
{
  if (isAppMode()) {
    int view = getCurrentMainView();
    if (customScreens[view]->getWidget(0))
      customScreens[view]->getWidget(0)->setFullscreen(true);
  } else {
    enableWidgetSelect(true);
  }
  /*
    Do not killEvents(KEY_ENTER) here: it swallows the key release, so LVGL
    never sees it and lv_indev_wait_release() stays set until the *next*
    press is released - that press was lost. Letting the release through is
    safe: the keyboard driver turns a long-press release into a plain
    LVGL release without dispatching it, and wait_release skips it.
  */
  lv_indev_wait_release(lv_indev_get_act());
  return false;
}

void ViewMain::show(bool visible)
{
  if (deleted()) return;
  isVisible = visible;
  int view = getCurrentMainView();
  setTopbarVisible(visible && hasTopbar(view));
  setEdgeTxButtonVisible(visible && (hasTopbar(view) || isAppMode()));
  for (int i = 0; i < MAX_CUSTOM_SCREENS; i += 1) {
    if (customScreens[i]) {
      customScreens[i]->show(visible);
      customScreens[i]->showWidgets(visible);
    }
  }
}

bool ViewMain::isAppMode()
{
  return isAppMode(getCurrentMainView());
}

bool ViewMain::isAppMode(unsigned view)
{
  if (view < MAX_CUSTOM_SCREENS && customScreens[view])
    return ((Layout*)customScreens[view])->isAppMode();
  return false;
}

bool ViewMain::hasTopbar()
{
  return hasTopbar(getCurrentMainView());
}

bool ViewMain::hasTopbar(unsigned view)
{
  if (view < MAX_CUSTOM_SCREENS)
    return g_model.getScreenLayoutData(view)->options[LAYOUT_OPTION_TOPBAR].value.boolValue;
  return false;
}

void ViewMain::showTopBarEdgeTxButton()
{
  topbar->setEdgeTxButtonVisible(hasTopbar() || isAppMode());
}

void ViewMain::hideTopBarEdgeTxButton()
{
  topbar->setEdgeTxButtonVisible(0.0);
}

void ViewMain::_refreshWidgets()
{
  if (!_deleted) {
    topbar->refreshWidgets(isVisible && hasTopbar());
    for (int i = 0; i < MAX_CUSTOM_SCREENS; i += 1) {
      if (customScreens[i])
        customScreens[i]->refreshWidgets(isVisible);
    }
    if (widget_select && widgetSelectCancelTime < get_tmr10ms())
      enableWidgetSelect(false);
    checkAppModeAutoFullscreen();
  }
}

// True while a finger is on the touch screen (e.g. mid-swipe between screens)
static bool touchHeld()
{
  for (lv_indev_t* i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i)) {
    if (lv_indev_get_type(i) == LV_INDEV_TYPE_POINTER &&
        i->proc.state == LV_INDEV_STATE_PRESSED)
      return true;
  }
  return false;
}

// Put the current screen's app-mode widget in full screen.
// Returns false if this screen is not in app mode or has no widget.
bool ViewMain::enterAppFullscreen()
{
  unsigned view = getCurrentMainView();
  if (!isAppMode(view) || !customScreens[view]) return false;
  auto widget = customScreens[view]->getWidget(0);
  if (!widget) return false;
  if (!widget->isFullscreen()) widget->setFullscreen(true);
  return true;
}

/*
  Called every UI loop. Auto-enters full screen on an app-mode screen:
  - at start-up and after a model change,
  - after swiping or paging to an app-mode screen,
  - after closing any menu or page opened on top of the home screen.
  Leaving full screen (long EXIT or lvgl.exitFullScreen) disarms it, so the
  user can reach the top bar, swipe or page away. It re-arms on the next
  screen change or when a menu/page closes.
*/
void ViewMain::checkAppModeAutoFullscreen()
{
  // A menu, page or popup is on top: re-enter once it closes
  if (Layer::back() != this) {
    appAutoFsArmed = true;
    return;
  }

  // Only act when the tile view is settled on a screen
  coord_t pageWidth = width();
  if (pageWidth <= 0) return;
  coord_t scrollPos = lv_obj_get_scroll_x(tile_view);
  if (scrollPos % pageWidth != 0 || touchHeld()) return;

  unsigned view = scrollPos / pageWidth;
  if (view != appAutoFsView) {
    appAutoFsView = view;
    appAutoFsArmed = true;
  }

  if (!appAutoFsArmed || widget_select || viewMainMenu) return;
  appAutoFsArmed = false;
  enterAppFullscreen();
}

void ViewMain::refreshWidgets()
{
  if (_instance) _instance->_refreshWidgets();
}
