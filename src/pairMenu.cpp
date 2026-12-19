#include "pairMenu.h"

#include "mainMenu.h"
#include "tires.h"
#include "beep.h"
#include "packets.h"
#include "touchscreen.h"
#include "defs.h"

namespace {

String hexTitle(uint32_t id) {
	char buffer[10];
	snprintf(buffer, sizeof(buffer), "%06lX", (unsigned long)id);
	return buffer;
}

class IDEntryLabel : public Label {
	public:
		using Label::Label;

		void drawTitle(String title, uint16_t x, uint16_t y, uint8_t sizeX, uint8_t sizeY, uint16_t textColor, int32_t backColor) override {
			Label::drawTitle(title, x, y, sizeX, sizeY, textColor, backColor);
			if ((_blinkTime % 1000) < 800) {
				_display.fillRect(_rect.x + _titleInset + titleWidth(), _rect.y + 6, 8*sizeX - 8, 16*sizeY - 10, textColor);
			}
		}
		ButtonScheme scheme(bool pressed = false) override {
			ButtonScheme sc = Label::scheme(pressed);
			sc.borderColor = title().length() == 6 ? RA8875_GREEN : RA8875_RED;
			return sc;
		}
		uint8_t refresh() override { return buttonRefreshRedraw; }
		void setTitle(String title) override {
			Label::setTitle(title);
			_blinkTime = 0;
		}
	private:
		elapsedMillis _blinkTime;
};

ButtonScheme sensorButtonScheme = { RA8875_YELLOW, RA8875_GRAY_DK, RA8875_WHITE, 3, 3 };
ButtonScheme sensorKeyScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_GRAY_DK, 3, 3 };

class KeyButton : public Button {
	public:
		KeyButton(int i) : Button(20 + (i%4)*100, 148 + (i/4)*60, 102, 62, String("0123456789ABCDEF"[i]), sensorKeyScheme) {}
};

class RecentSensorButton : public Button {
	public:
		RecentSensorButton(int i) : Button(510, 148 + i*64, 220, 50, "", sensorButtonScheme) {}
		bool visible() override { return _title.length() != 0; }
		void setTitle(String title) override {
			Button::setTitle(title);
			_setTime = 0;
		}
		ButtonScheme scheme(bool pressed = false) override {
			ButtonScheme sc = Button::scheme(pressed);
			if (_setTime < 500) {
				sc.borderColor = RA8875_GREEN;
				sc.textColor = RA8875_ORANGE;
			}
			return sc;
		}
	private:
		elapsedMillis _setTime;
};

// Keep the keypad and suggestion buttons off the loop stack across visits.
KeyButton keys[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
RecentSensorButton recent[] = { 0, 1, 2, 3 };

class RecentSensorsLabel : public Label {
	public:
		using Label::Label;

		uint8_t refresh() override {
			PacketBuff* log = _packetMonitor.packetLog();
			if (!log) return buttonRefreshNone;
			const uint32_t now = millis();
			const uint16_t numPackets = log->length();
			for (uint16_t i = 0; i < numPackets; ++i) {
				TPMSPacket packet = log->getSample(i);
				if (now - packet.timeStamp >= now - _lastCheck) break;
				if (!packet.id || packet.error || packet.simulated) continue;
				recent[_next].setTitle(hexTitle(packet.id));
				_next = (_next + 1) % countof(recent);
			}
			_lastCheck = now;
			return buttonRefreshNone;  // The blinking entry cursor refreshes this screen.
		}
	private:
		uint32_t _lastCheck = millis();
		uint16_t _next = 0;
};

class PairMenu : public Menu {
	public:
		PairMenu(uint16_t index, IDEntryLabel& entry, Button& pair, Label& error) :
			_index(index), _entry(entry), _pair(pair), _error(error) {}

		static bool addDigit(Menu* menu, Button* button) {
			auto& self = *static_cast<PairMenu*>(menu);
			String value = self._entry.title();
			if (value.length() >= 6) {
				_beeper.beep(200);
				return false;
			}
			return self.setEntry(value + button->title());
		}

		static bool backspace(Menu* menu, Button*) {
			auto& self = *static_cast<PairMenu*>(menu);
			String value = self._entry.title();
			if (!value.length()) {
				_beeper.beep(200);
				return false;
			}
			_touchScreen.allowNextRepeat();
			return self.setEntry(value.substring(0, value.length() - 1));
		}

		static bool clear(Menu* menu, Button*) {
			return static_cast<PairMenu*>(menu)->setEntry("");
		}

		static bool selectRecent(Menu* menu, Button* button) {
			return static_cast<PairMenu*>(menu)->setEntry(button->title());
		}

		static bool confirm(Menu* menu, Button*) {
			auto& self = *static_cast<PairMenu*>(menu);
			String value = self._entry.title();
			if (value.length() != 6) return self.showError("Invalid ID");
			uint32_t id = strtoul(value.c_str(), nullptr, 16);
			if (!id) return self.showError("Invalid ID");
			int16_t owner = _tireHandler.indexOfSensor(id);
			if (owner >= 0 && owner != self._index) return self.showError("Already paired");
			if (owner < 0 && !_tireHandler.setSensorID(self._index, id)) return self.showError("Invalid ID");

			menu->goBack();
			return false;
		}

	private:
		bool setEntry(const String& value) {
			_entry.setTitle(value);
			_pair.setVisible(value.length() == 6);
			_error.setTitle("");
			redrawInAltLayer();
			return true;
		}

		bool showError(const char* message) {
			_beeper.beep(200);
			_error.setTitle(message);
			redrawInAltLayer();
			return true;
		}

		uint16_t _index;
		IDEntryLabel& _entry;
		Button& _pair;
		Label& _error;
};

} // namespace

void runPairMenu(uint16_t index) {
	ButtonScheme sensorLabelScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_BLACK, 3, 3 };
	ButtonScheme IDEntryScheme = { RA8875_YELLOW, RA8875_BLACK, RA8875_GREEN, 4, 3, buttonAlignLeft };
	ButtonScheme clearScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_GRAY_DK, 2, 2 };
	ButtonScheme backspaceScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_GRAY_DK, 4, 4 };
	ButtonScheme pairSensorScheme = { RA8875_WHITE, RA8875_GREEN, RA8875_GREEN, 3, 3 };
	ButtonScheme errorScheme = { RA8875_RED, RA8875_BLACK, RA8875_BLACK, 2, 2 };
	ButtonScheme sc = headerScheme;
	sc.sizeX = 3;

	Header header(0, 0, 800, 60, String("Pair ") + _tireHandler.tireName(index) + " Tire", sc);
	RecentSensorsLabel label(440, 80, 360, 50, "Recent Sensors", sensorLabelScheme);
	IDEntryLabel entry(100, 80, 240, 50, "", IDEntryScheme, 14);
	Button clear(20, 80, 64, 50, "X", clearScheme);
	Button backspace(356, 80, 64, 50, "\x1B", backspaceScheme);
	Label error(156, 408, 330, 58, "", errorScheme);
	Button pair(buttonRightSide, 408, -20, 58, "Pair Sensor", pairSensorScheme);

	uint32_t id = _tireHandler.idForSensor(index);
	if (id) entry.setTitle(hexTitle(id));

	for (auto& button : recent) {
		button.setTitle("");
		button.touchFunc = PairMenu::selectRecent;
	}
	for (auto& key : keys) key.touchFunc = PairMenu::addDigit;
	clear.touchFunc = PairMenu::clear;
	backspace.touchFunc = PairMenu::backspace;
	pair.touchFunc = PairMenu::confirm;
	pair.hide();

	Button* buttons[] = {
		&header, &buttonBack, &label, &recent[0], &recent[1], &recent[2], &recent[3],
		&entry, &backspace, &clear,
		&keys[0], &keys[1], &keys[2], &keys[3], &keys[4], &keys[5], &keys[6], &keys[7],
		&keys[8], &keys[9], &keys[10], &keys[11], &keys[12], &keys[13], &keys[14], &keys[15],
		&error, &pair, nullptr
	};
	PairMenu menu(index, entry, pair, error);
	menu.run(buttons);
}
