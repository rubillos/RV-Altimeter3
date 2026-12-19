#include "menu.h"

#include "elapsedMillis.h"
#include "touchscreen.h"
#include "textManager.h"
#include "packets.h"
#include "dataDisplay.h"
#include "beep.h"
#include "defs.h"

constexpr uint32_t prefWriteTime = 2000;
constexpr uint32_t refreshRate = 200;

//-------------------------------------------------------
void Menu::run(Button** currentMenu) {
	bool done = false;
	bool needUpdate = true;
	bool refreshFast = false;
	elapsedMillis refreshTime;
	Button* pressed = nullptr;
	uint32_t pressedAt = 0;

	setupButtons(currentMenu);

	while (!done && _touchScreen.displayReady()) {
		// Keep the pressed state visible without blocking the radio and GPS.
		tsPoint_t touchPt;
		if (!pressed && !needUpdate && _touchScreen.screenTouch(&touchPt)) {
			if (!_touchScreen.displayReady()) break;
			pressed = hitButton(currentMenu, touchPt, true);
			pressedAt = millis();
		}
		if (pressed && millis() - pressedAt >= buttonFlashTime) {
			Button* button = pressed;
			pressed = nullptr;
			if (button->touchFunc) {
				_goBack = false;
				bool update = button->touchFunc(this, button);
				if (!_touchScreen.displayReady()) break;
				if (_finish) {
					done = true;
				}
				else if (_goBack) {
					if (_menuStackIndex > 0) {
						currentMenu = _menuStack[--_menuStackIndex];
						needUpdate = true;
					}
					else {
						done = true;
					}
				}
				else if (update) {
					needUpdate = true;
				}
				else {
					button->draw(false, true);
				}
			}
			else if (button->subButtons && _menuStackIndex < countof(_menuStack)) {
				_menuStack[_menuStackIndex++] = currentMenu;
				currentMenu = button->subButtons;
				setupButtons(currentMenu);
				needUpdate = true;
			}
			else {
				button->draw(false, true);
			}
			_display.textTransparent(RA8875_BLACK);
		}

		if (needUpdate || _redrawAlt) {
			needUpdate = false;

			if (_redrawAlt) {
				_dataDisplay.drawInAltLayer();
			}

			if ((*currentMenu)->isHeader()) {
				uint16_t height = (*currentMenu)->height();
				_display.fillRect(0, height, _display.width(), _display.height()-height, RA8875_BLACK);
			}
			else {
				_display.fillScreen(RA8875_BLACK);
			}

			drawButtons(currentMenu);
			if (!_touchScreen.displayReady()) break;
			_display.textTransparent(RA8875_BLACK);

			if (_redrawAlt) {
				_dataDisplay.switchToAltLayer();
				_redrawAlt = false;
			}
		}

		systemUpdate();

		if (!pressed && (refreshFast || refreshTime > refreshRate)) {
			refreshTime = 0;
			refreshFast = false;

			Button** list = currentMenu;
			while (*list) {
				uint8_t result = (*list)->refresh();
				if (result == buttonRefreshRedraw) {
					_redrawAlt = true;
				}
				else if (result == buttonRefreshFast) {
					refreshFast = true;
				}
				list++;
			}
			if (_redrawAlt) {
				needUpdate = true;
			}
		}

		if (_prefsDirty && _prefsDirtyTime > prefWriteTime) {
			_prefs.writePrefs();
			_prefsDirty = false;
		}
	}
	// An interrupted menu can still contain confirmed setting changes.
	if (_prefsDirty) _prefs.writePrefs();
}
