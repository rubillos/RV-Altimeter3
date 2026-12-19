#include "mainMenu.h"

#include "button.h"
#include "defs.h"
#include "pairMenu.h"
#include "packets.h"

#define MIN_PRESSURE 20.0
#define MAX_PRESSURE 150.0
#define MIN_TEMPERATURE 100.0
#define MAX_TEMPERATURE 150.0

constexpr uint16_t lowerRowV = 408;

ButtonScheme backScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_GRAY_DK, 3, 3 };
ButtonScheme headerScheme = { RA8875_WHITE, RA8875_BLUE, RA8875_BLUE, 4, 3 };

Button buttonBack(0, lowerRowV, -30, 58, "Back", backScheme);
Button buttonDone(buttonRightSide, lowerRowV, -20, 58, "Done", backScheme);

void buttonRepeat(Menu* menu) {
	_touchScreen.allowNextRepeat();
	menu->prefsDirty();
}

bool minPressurePlus(Menu* menu, Button*) {
	_prefData.alarmPressureMin = min(min(MAX_PRESSURE, _prefData.alarmPressureMax-10.0), _prefData.alarmPressureMin + 1.0);
	buttonRepeat(menu);
	return false;
}

bool minPressureMinus(Menu* menu, Button*) {
	_prefData.alarmPressureMin = _max(MIN_PRESSURE, _prefData.alarmPressureMin - 1.0);
	buttonRepeat(menu);
	return false;
}

bool maxPressurePlus(Menu* menu, Button*) {
	_prefData.alarmPressureMax = min(MAX_PRESSURE, _prefData.alarmPressureMax + 1.0);
	buttonRepeat(menu);
	return false;
}

bool maxPressureMinus(Menu* menu, Button*) {
	_prefData.alarmPressureMax = max(max(MIN_PRESSURE, _prefData.alarmPressureMin+10.0), _prefData.alarmPressureMax - 1.0);
	buttonRepeat(menu);
	return false;
}

bool maxTemperaturePlus(Menu* menu, Button*) {
	_prefData.alarmTempMax = min(MAX_TEMPERATURE, _prefData.alarmTempMax + 1.0);
	buttonRepeat(menu);
	return false;
}

bool maxTemperatureMinus(Menu* menu, Button*) {
	_prefData.alarmTempMax = max(MIN_TEMPERATURE, _prefData.alarmTempMax - 1.0);
	buttonRepeat(menu);
	return false;
}

bool doScreenCalibrate(Menu*, Button*) {
	doCalibrate();
	return true;
}

bool toggleMute(Menu* menu, Button* sender) {
	auto button = static_cast<SlashButton*>(sender);
	_beeper.setMute(!_beeper.muted());
	button->setState(!_beeper.muted());
	menu->prefsDirty();
	return false;
}

bool toggleFakeGPS(Menu* menu, Button* sender) {
	auto button = static_cast<SlashButton*>(sender);
	_gps.setFakeGPS(!_gps.fakeGPS());
	button->setState(_gps.fakeGPS());
	menu->prefsDirty();
	return false;
}

bool setMPHMode(Menu* menu, Button* sender) {
	auto button = static_cast<SlashButton*>(sender);
	button->setState(true);
	button->altButton->setState(false);
	_gps.setKPHMode(false);
	menu->prefsDirty();
	menu->redrawInAltLayer();
	return true;
}

bool setKPHMode(Menu* menu, Button* sender) {
	auto button = static_cast<SlashButton*>(sender);
	button->setState(true);
	button->altButton->setState(false);
	_gps.setKPHMode(true);
	menu->prefsDirty();
	menu->redrawInAltLayer();
	return true;
}

bool toggleFakeSensors(Menu*, Button* sender) {
	auto button = static_cast<SlashButton*>(sender);
	_packetMonitor.setFakePackets(!_packetMonitor.fakePackets());
	if (!_packetMonitor.fakePackets()) _tireHandler.clearSimulated();
	button->setState(_packetMonitor.fakePackets());
	return false;
}

bool toggleDimScreen(Menu* menu, Button* sender) {
	auto button = static_cast<SlashButton*>(sender);
	setScreenCanDim(!screenCanDim());
	button->setState(screenCanDim());
	menu->prefsDirty();
	return false;
}

bool menuBack(Menu* menu, Button*) {
	menu->goBack();
	return true;
}

//-------------------------------------------------------
bool doPairSensor(Menu* menu, Button* sender) {
	auto button = static_cast<SensorButton*>(sender);
	runPairMenu(button->sensorIndex());
	return true;
}

//-------------------------------------------------------
bool doLogPrevious(Menu* menu, Button* sender) {
	auto button = static_cast<LogButton*>(sender);
	button->_logView->previousPage();
	menu->redrawInAltLayer();
	return false;
}

bool doLogNext(Menu* menu, Button* sender) {
	auto button = static_cast<LogButton*>(sender);
	button->_logView->nextPage();
	menu->redrawInAltLayer();
	return false;
}

bool doLogFirst(Menu* menu, Button* sender) {
	auto button = static_cast<LogButton*>(sender);
	button->_logView->firstPage();
	menu->redrawInAltLayer();
	return false;
}

LogView::LogView(int16_t x, int16_t y, int16_t w, int16_t h, String title, ButtonScheme& scheme, LogButton* pageNum, LogButton* previous, LogButton* next) : Button(x, y, w, h, title, scheme) {
	_pageNum = pageNum;
	_previous = previous;
	_next = next;

	_pageNum->_logView = this;
	_previous->_logView = this;
	_next->_logView = this;

	_pageNum->touchFunc = doLogFirst;
	_previous->touchFunc = doLogPrevious;
	_next->touchFunc = doLogNext;

	updatePageLabel();
};

void LogView::updatePageLabel() {
	uint16_t pageNum = pageNumber() + 1;
	uint16_t pageTotal = max((uint16_t)1, pageCount());
	char buffer[20];

	snprintf(buffer, sizeof(buffer), "Page %d of %d", pageNum, pageTotal);
	_pageNum->setTitle(buffer);
}

void LogView::firstPage() {
	if (_pageNumber > 0) { 
		_pageNumber=0; 
		_dirty = true;
		updatePageLabel(); 
	} 
};

void LogView::nextPage() { 
	if (_pageNumber+1 < pageCount()) { 
		_pageNumber += 1; 
		_dirty = true;
		updatePageLabel(); 
	} 
};

void LogView::previousPage() { 
	if (_pageNumber>0) { 
		_pageNumber -= 1; 
		_dirty = true;
		updatePageLabel(); 
	} 
};

constexpr int16_t logColumns[] = { 30, -260, 263, -390, -490, 520, -650, -770 };
constexpr uint16_t logColumnCount = sizeof(logColumns) / sizeof(int16_t);

uint16_t tabOffset(int16_t tabStop, uint16_t scale, const char* str) {
	if (tabStop >= 0) {
		return tabStop;
	}
	else {
		return -tabStop - _textManager.widthOfString(str, scale);
	}
}

void LogView::draw(bool pressed, bool forceBackground) {
	_drawTime = 0;

	computeScreenRect();

	_textManager.setSpaceNarrowing(false);

	PacketBuff* buffer = _packetMonitor.packetLog();
	uint16_t count = buffer ? buffer->length() : 0;

	constexpr const char* headings[] = { "Tire", "ID  ", "", "Press", "Temp", "!!", "Signal", "Age" };

	for (uint16_t i=0; i<logColumnCount; i++) {
		_textManager.drawString(headings[i], _rect.x + tabOffset(logColumns[i], _scheme.sizeX, headings[i]), _rect.y, _scheme.sizeX, _scheme.sizeY, RA8875_GREEN);
	}

	int16_t firstLine = _pageNumber * logLines;
	int16_t lastLine = min((uint32_t)(firstLine+logLines), (uint32_t)count);
	uint16_t lineHeight = logLineHeight * _scheme.sizeY;

	uint16_t line = 1;
	for (uint16_t i=firstLine; i<lastLine; i++) {
		TPMSPacket packet = buffer->getSample(i);
		uint16_t y = _rect.y + line++ * lineHeight + 3;

		drawPacket(packet, y);
		_display.drawFastHLine(_rect.x, y, _rect.w, _scheme.borderColor);
		_touchScreen.touchRefresh();
	}
	_display.drawFastHLine(_rect.x, _rect.y + line * lineHeight + 3, _rect.w, _scheme.borderColor);

	_textManager.setSpaceNarrowing(true);
	_display.textTransparent(RA8875_BLACK);
    _display.graphicsMode();
}

void LogView::drawPacket(TPMSPacket& packet, uint16_t y) {
	char lineBuff[51]{};

	_display.fillRect(0, y, _display.width(), 15, _scheme.backColor);

	uint32_t time = (millis() - packet.timeStamp) / 1000;
	uint16_t minutes = time / 60;
	uint16_t seconds = time % 60;
	uint8_t columnsToDraw = 0B11111111;

	if (packet.error) {
		columnsToDraw = 0B11010101;
	}
	else if (packet.pressure == radioResetValue) {
		columnsToDraw = 0B10000001;
	}

	for (auto i=0; i<logColumnCount; i++) {
		uint16_t sizeX = _scheme.sizeX;
		uint16_t sizeY = _scheme.sizeY;
		uint32_t color = _scheme.textColor;
		uint16_t otherColors[4]{};

		_textManager.setSpaceNarrowing(false);

		if (columnsToDraw & (1<<i)) { switch (i) {
			case 0:  // Tire name
				if (packet.error) {
					#ifdef PACKET_DEBUG
					snprintf(lineBuff, sizeof(lineBuff), "%02X %02X %02X %02X %02X %02X %02X", packet.bytes[0], packet.bytes[1], packet.bytes[2], packet.bytes[3], packet.bytes[4], packet.bytes[5], packet.bytes[6]);
					color = RA8875_RED;
					sizeX -= 1;
					#endif
				}
				else if (packet.pressure == radioResetValue) {
					uint32_t seconds = packet.timeSincePacket / 1000;
					snprintf(lineBuff, sizeof(lineBuff), "*** Packet Radio Reset: last=%lus ***", (unsigned long)seconds);
					color = RA8875_ORANGE;
				}
				else if (packet.simulated) {
					snprintf(lineBuff, sizeof(lineBuff), "SIM");
					color = RA8875_YELLOW;
				}
				else {
					int16_t index = _tireHandler.indexOfSensor(packet.id);
					if (index != -1) {
						snprintf(lineBuff, sizeof(lineBuff), "%s", _tireHandler.tireName(index, true));
						sizeX -= 1;
						_textManager.setSpaceNarrowing(true);
					}
					else {
						lineBuff[0] = 0;
					}
				}
				break;
			case 1: // ID
				snprintf(lineBuff, sizeof(lineBuff), "%06lX", (unsigned long)packet.id);
				break;
			case 2: // Duplicate count
				if (packet.duplicateCount > 1) {
					snprintf(lineBuff, sizeof(lineBuff), "(%d)", packet.duplicateCount);
					sizeX -= 1;
					color = RA8875_YELLOW;
				}
				else {
					lineBuff[0] = 0;
				}
				break;
			case 3: // Pressure
				snprintf(lineBuff, sizeof(lineBuff), "%3.0fpsi", packet.pressure);
				break;
			case 4: // Temperature
				if (packet.error) {
					snprintf(lineBuff, sizeof(lineBuff), "Invalid");
					color = RA8875_RED;
					sizeX += 1;
				}
				else {
					snprintf(lineBuff, sizeof(lineBuff), "%3.0f\xBA", packet.temperature);
				}
				break;
			case 5: // Flags
				snprintf(lineBuff, sizeof(lineBuff), "%s%s", (packet.lowBattery)?"B":"", (packet.fastLeak)?"F":"");
				color = RA8875_RED;
				break;
			case 6: // Signal
				snprintf(lineBuff, sizeof(lineBuff), "%3ddB", packet.rssi);
				break;
			case 7: // Age
				snprintf(lineBuff, sizeof(lineBuff), "%3dm%02ds", minutes, seconds);
				break;
		}
		_textManager.drawString(lineBuff, _rect.x + tabOffset(logColumns[i], sizeX, lineBuff), y, sizeX, sizeY, color, -1, otherColors);
	} }
}

uint8_t LogView::refresh() {
	bool result = false;
	PacketBuff* buffer = _packetMonitor.packetLog();
	uint32_t newHash = buffer ? buffer->hash() : 0;
	if (_drawTime>1000 || _bufferHash != newHash) {
		updatePageLabel();
		_bufferHash = newHash;
		result = true;
	}
	return result ? buttonRefreshRedraw : buttonRefreshNone;
};

void menuInit() {
	buttonBack.touchFunc = menuBack;
	buttonDone.touchFunc = menuBack;
}

class GPSSpeedLabel : public Label {
public:
	using Label::Label;

	String title() override {
		if (!_gpsData.haveFix) return _gpsData.haveHadFix ? "GPS fix lost" : "Acquiring GPS";
		if (!_gpsData.haveSpeed) return "Speed unavailable";

		char text[50];
		snprintf(text, sizeof(text), "%sSpeed=%.1f %s, Heading=%.1f",
			_gpsData.simulated ? "SIM " : "", _gpsData.speed,
			_gpsData.speedIsKPH ? "kph" : "mph", _gpsData.heading);
		return text;
	}

	uint8_t refresh() override {
		String current = title();
		if (current == _title) return buttonRefreshNone;
		_title = current;
		return buttonRefreshRedraw;
	}
};

void runMainMenu() {
	// These controls stay alive during nested dialogs, GPS retries and radio
	// processing. Reuse their storage instead of reserving 5 KB on the loop stack.
	Menu menu;
	ButtonScheme mainButtonScheme = { RA8875_WHITE, RA8875_GRAY_DK, RA8875_GRAY_LT, 3, 2 };
	ButtonScheme limitsLabelScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_BLACK, 2, 2, buttonAlignRight };
	ButtonScheme limitsValueScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_BLACK, 3, 3 };
	ButtonScheme minusButtonScheme = { RA8875_BLACK, RA8875_RED, RA8875_RED, 3, 3 };
	ButtonScheme plusButtonScheme = { RA8875_BLACK, RA8875_GREEN, RA8875_GREEN, 3, 3 };
	ButtonScheme logScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_GRAY_DK, 2, 2 };
	ButtonScheme logLabelScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_BLACK, 2, 2 };
	ButtonScheme logButtonScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_GRAY_DK, 3, 3 };
	ButtonScheme sensorLabelScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_BLACK, 2, 2, buttonAlignRight };
	ButtonScheme sensorIDScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_BLACK, 3, 2, buttonAlignLeft };
	ButtonScheme infoTextScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_BLACK, 2, 2 };
	ButtonScheme infoTextNarrowScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_BLACK, 1, 2 };
	ButtonScheme fakeButtonScheme = { RA8875_WHITE, RA8875_GRAY_DK, RA8875_GRAY_LT, 2, 2 };
	ButtonScheme systemTextScheme = { RA8875_WHITE, RA8875_BLACK, RA8875_BLACK, 3, 2 };

	constexpr uint16_t gapS = buttonVPriorSame;
	constexpr uint16_t gap0 = buttonVPriorBelow;
	constexpr uint16_t gap4 = buttonVPriorBelow | 4;
	constexpr uint16_t gap8 = buttonVPriorBelow | 8;

	//-------------------------------------
	static Header headerSetAlarms(0,  0, 800, 60, "Set Tire Alarms", headerScheme);

	static Label labelMinPressure(0,  120, 400, 50, "Minimum Pressure:", limitsLabelScheme);
	static Button buttonMinPressureMinus(440,  gapS, 50, 50, "-", minusButtonScheme);
	static FloatLabel valueMinPressure(500,  gapS, 170, 50, "%0.0fpsi", limitsValueScheme);
	static Button buttonMinPressurePlus(680,  gapS, 50, 50, "+", plusButtonScheme);

	static Label labelMaxPressure(0,  200, 400, 50, "Maximum Pressure:", limitsLabelScheme);
	static Button buttonMaxPressureMinus(440,  gapS, 50, 50, "-", minusButtonScheme);
	static FloatLabel valueMaxPressure(500,  gapS, 170, 50, "%0.0fpsi", limitsValueScheme);
	static Button buttonMaxPressurePlus(680,  gapS, 50, 50, "+", plusButtonScheme);

	static Label labelMaxTemperature(0,  280, 400, 50, "Maximum Temperature:", limitsLabelScheme);
	static Button buttonMaxTemperatureMinus(440,  gapS, 50, 50, "-", minusButtonScheme);
	static FloatLabel valueMaxTemperature(500,  gapS, 170, 50, "%0.0f\xBA", limitsValueScheme);
	static Button buttonMaxTemperaturePlus(680,  gapS, 50, 50, "+", plusButtonScheme);

	static Button* setAlarmsMenu[] = { &headerSetAlarms, &buttonBack,
										&labelMinPressure, &buttonMinPressureMinus, &valueMinPressure, &buttonMinPressurePlus,
										&labelMaxPressure, &buttonMaxPressureMinus, &valueMaxPressure, &buttonMaxPressurePlus,
										&labelMaxTemperature, &buttonMaxTemperatureMinus, &valueMaxTemperature, &buttonMaxTemperaturePlus,
									NULL };

	//-------------------------------------
	constexpr uint16_t sensTop = 80;
	constexpr uint16_t sensOffset = 50;
	constexpr uint16_t sensInset = 10;
	constexpr uint16_t sensLabelWidth = 300;
	constexpr uint16_t sensButtonWidth = 500;

	static Header headerEditSensors(0,  0, 800, 60, "Tap Sensor to Pair", headerScheme);
	static TireLabel sensorLabel0(0, sensTop, sensLabelWidth, sensOffset, "0:", sensorLabelScheme, sensInset);
	static SensorButton sensor0(sensLabelWidth, gapS, sensButtonWidth, sensOffset, "0", sensorIDScheme, sensInset, &sensorLabel0);
	static TireLabel sensorLabel1(0, gap0, sensLabelWidth, sensOffset, "1:", sensorLabelScheme, sensInset);
	static SensorButton sensor1(sensLabelWidth, gapS, sensButtonWidth, sensOffset, "1", sensorIDScheme, sensInset, &sensorLabel1);
	static TireLabel sensorLabel2(0, gap0, sensLabelWidth, sensOffset, "2:", sensorLabelScheme, sensInset);
	static SensorButton sensor2(sensLabelWidth, gapS, sensButtonWidth, sensOffset, "2", sensorIDScheme, sensInset, &sensorLabel2);
	static TireLabel sensorLabel3(0, gap0, sensLabelWidth, sensOffset, "3:", sensorLabelScheme, sensInset);
	static SensorButton sensor3(sensLabelWidth, gapS, sensButtonWidth, sensOffset, "3", sensorIDScheme, sensInset, &sensorLabel3);
	static TireLabel sensorLabel4(0, gap0, sensLabelWidth, sensOffset, "4:", sensorLabelScheme, sensInset);
	static SensorButton sensor4(sensLabelWidth, gapS, sensButtonWidth, sensOffset, "4", sensorIDScheme, sensInset, &sensorLabel4);
	static TireLabel sensorLabel5(0, gap0, sensLabelWidth, sensOffset, "5:", sensorLabelScheme, sensInset);
	static SensorButton sensor5(sensLabelWidth, gapS, sensButtonWidth, sensOffset, "5", sensorIDScheme, sensInset, &sensorLabel5);

	static Button* editSensorsMenu[] = { &headerEditSensors, &buttonBack,
										&sensorLabel0, &sensor0, &sensorLabel1, &sensor1, &sensorLabel2, &sensor2, &sensorLabel3, &sensor3,
										&sensorLabel4, &sensor4, &sensorLabel5, &sensor5,
										NULL };

	//-------------------------------------
	static Header headerPacketMonitor(0,  0, 800, 60, "Sensor Log", headerScheme);
	static LogButton logPrevious(430, lowerRowV, 60, 58, "\x1E", logButtonScheme);
	static LogButton logPageLabel(500, lowerRowV, 180, 58, "Page %d of %d", logLabelScheme);
	static LogButton logNext(690, lowerRowV, 60, 58, "\x1F", logButtonScheme);
	static LogView logView(0, 72, 800, 333, "LogView", logScheme, &logPageLabel, &logPrevious, &logNext);
	static Button* packetMonitorMenu[] = { &headerPacketMonitor, &buttonBack, &logView, &logPrevious, &logPageLabel, &logNext, NULL };

	//-------------------------------------
	constexpr uint16_t mb_y = 82;
	constexpr uint16_t mb_w = 500;
	constexpr uint16_t mb_h = 48;
	constexpr uint16_t mb_gap = buttonVPriorBelow | 17;
	constexpr uint16_t mb_gap2 = buttonVPriorBelow | 38;

	static Header headerSystemInfo(0,  0, 800, 60, "System Info", headerScheme);
	static Button buttonCalibrate(buttonHCenter, mb_gap, mb_w, mb_h, "Calibrate Screen", mainButtonScheme);
	static Button buttonGPSInfo(buttonHCenter,  mb_y, mb_w, mb_h, "GPS Status", mainButtonScheme);
	static Button buttonFontInfo(buttonHCenter, mb_gap, mb_w, mb_h, "Font Test", mainButtonScheme);
	static SlashButton buttonDimScreen(150, mb_gap2, 233, mb_h, "Dim Screen", fakeButtonScheme);
	static SlashButton buttonMPHMode(418, buttonVPriorSame, 117, mb_h, "MPH", fakeButtonScheme);
	static SlashButton buttonKPHMode(418+115, buttonVPriorSame, 117, mb_h, "KPH", fakeButtonScheme);
	static SlashButton buttonFakeGPS(150, mb_gap, 233, mb_h, "Fake GPS", fakeButtonScheme);
	static SlashButton buttonFakePackets(419, buttonVPriorSame, 231, mb_h, "Fake Sensors", fakeButtonScheme);
	static VoltageLabel systemVoltage(100, lowerRowV, 600, 58, "    Voltage=%0.2f    ", systemTextScheme);
	static Button* systemInfoMenu[] = { &headerSystemInfo, &buttonBack, &buttonGPSInfo, &buttonFontInfo,
						&buttonDimScreen, &buttonMPHMode, &buttonKPHMode, &buttonFakeGPS, &buttonFakePackets, &systemVoltage, NULL };

	//-------------------------------------
	static Header headerFontStatus(0,  0, 800, 60, "Font Test", headerScheme);
	static Label labelTest1(0,  70, 800, 32, "zabcdefghijklmnopqrstuvwxyza", infoTextScheme);
	static Label labelTest2(0,  gap4, 800, 32, "ZABCDEFGHIJKLMNOPQRSTUVWXYZA", infoTextScheme);
	static Label labelTest3(0,  gap4, 800, 32, "Z01234567890___A", infoTextScheme);
	static Label labelTest4(0,  gap4, 800, 32, "Z!@#$%^&*-=_+:;'\",./<>?(){}[]\\|A", infoTextScheme);
	static Label labelTest5(0,  gap4, 800, 32, "Z!B@C#D$E%F&G*H-I/J<K>L(M)N{O}P[Q]/R_S-W?X", infoTextScheme);
	static Label labelTest6(0,  gap4, 800, 32, "Z0.1,2:3;4'5(6)7[8]9\"0A", infoTextScheme);
	static Label labelTest7(0,  gap4, 800, 32, "Arirlltfifl0717FAFrFlvltFaFeFuFiForlTw", infoTextScheme);
	static Label labelTest8(0,  gap4, 800, 32, "ZABCDEFGHIJKLMNOPQRSTUVWXYZ01234567890A", infoTextNarrowScheme);
	static Label labelTest9(0,  gap4, 800, 32, "zabcdefghijklmnopqrstuvwxyza!@#$%^&*-=_+:;'\",./<>?(){}[]\\|", infoTextNarrowScheme);
	static Button* fontInfoMenu[] = { &headerFontStatus, &buttonBack,
								&labelTest1, &labelTest2, &labelTest3, &labelTest4, &labelTest5, &labelTest6, &labelTest7, &labelTest8, &labelTest9, NULL };

	//-------------------------------------
	static Header headerGPSStatus(0,  0, 800, 60, "GPS Status", headerScheme);
	static FloatLabel gpsCoordinate(0, 80, 800, 32, "Lat=%0.5f, Lon=%0.5f", infoTextScheme);
	static FloatLabel gpsSatellites(0, gap8, 800, 32, "Satellites=%0.0f", infoTextScheme);
	static GPSSpeedLabel gpsSpeed(0, gap8, 800, 32, "", infoTextScheme);
	static FloatLabel gpsMotion(0, gap8, 800, 32, "Moving=%0.0fs, Stopped=%0.0fs", infoTextScheme);
	static FloatLabel packetResetCount(0, gap8, 800, 32, "Packet radio reset count=%0.0f", infoTextScheme);
	static Button* gpsInfoMenu[] = { &headerGPSStatus, &buttonBack, &gpsCoordinate, &gpsSatellites, &gpsSpeed, &gpsMotion, &packetResetCount, NULL };

	//-------------------------------------
	static Header headerMain(0,  0, 800, 60, "Main Menu", headerScheme);
	static Button buttonSetAlarms(buttonHCenter,  mb_y, mb_w, mb_h, "Set Tire Alarms", mainButtonScheme);
	static Button buttonEditSensors(buttonHCenter, mb_gap, mb_w, mb_h, "Pair Sensors", mainButtonScheme);
	static Button buttonMonitor(buttonHCenter, mb_gap, mb_w, mb_h, "Sensor Log", mainButtonScheme);
	static Button buttonStatus(buttonHCenter, mb_gap, mb_w, mb_h, "System Info", mainButtonScheme);
	static SlashButton systemMute(365, lowerRowV, 70, 58, "\x0E", backScheme);
	static Button* mainMenu[] = { &headerMain, &buttonDone, &systemMute, &buttonSetAlarms, &buttonEditSensors, &buttonCalibrate, &buttonMonitor, &buttonStatus, NULL };

	buttonSetAlarms.subButtons = setAlarmsMenu;
	buttonEditSensors.subButtons = editSensorsMenu;
	buttonMonitor.subButtons = packetMonitorMenu;
	buttonStatus.subButtons = systemInfoMenu;

	buttonCalibrate.touchFunc = doScreenCalibrate;
	buttonGPSInfo.subButtons = gpsInfoMenu;
	buttonFontInfo.subButtons = fontInfoMenu;

	buttonDimScreen.setState(screenCanDim());
	buttonDimScreen.touchFunc = toggleDimScreen;
	buttonMPHMode.setState(!_gps.isKPHMode());
	buttonMPHMode.altButton = &buttonKPHMode;
	buttonMPHMode.touchFunc = setMPHMode;
	buttonKPHMode.setState(_gps.isKPHMode());
	buttonKPHMode.altButton = &buttonMPHMode;
	buttonKPHMode.touchFunc = setKPHMode;

	buttonFakeGPS.setState(_gps.fakeGPS());
	buttonFakeGPS.touchFunc = toggleFakeGPS;
	buttonFakePackets.setState(_packetMonitor.fakePackets());
	buttonFakePackets.touchFunc = toggleFakeSensors;

	buttonMinPressureMinus.touchFunc = minPressureMinus;
	buttonMinPressurePlus.touchFunc = minPressurePlus;
	valueMinPressure.setParameter(0, &_prefData.alarmPressureMin);

	buttonMaxPressureMinus.touchFunc = maxPressureMinus;
	buttonMaxPressurePlus.touchFunc = maxPressurePlus;
	valueMaxPressure.setParameter(0, &_prefData.alarmPressureMax);

	buttonMaxTemperatureMinus.touchFunc = maxTemperatureMinus;
	buttonMaxTemperaturePlus.touchFunc = maxTemperaturePlus;
	valueMaxTemperature.setParameter(0, &_prefData.alarmTempMax);

	sensor0.touchFunc = doPairSensor;
	sensor1.touchFunc = doPairSensor;
	sensor2.touchFunc = doPairSensor;
	sensor3.touchFunc = doPairSensor;
	sensor4.touchFunc = doPairSensor;
	sensor5.touchFunc = doPairSensor;

	gpsCoordinate.setParameter(0, &_gpsData.latitude);
	gpsCoordinate.setParameter(1, &_gpsData.longitude);
	gpsSatellites.setParameter(0, &_gpsData.satellites);
	gpsMotion.setParameter(0, &_gpsData.movingSeconds);
	gpsMotion.setParameter(1, &_gpsData.stoppedSeconds);
	packetResetCount.setParameter(0, &_radioCount);

	systemMute.setState(!_beeper.muted());
	systemMute.touchFunc = toggleMute;

	logView.resetPageNumber();

	menu.run(mainMenu);
}
