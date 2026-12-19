#include <Arduino.h>

#include "defs.h"
#include "heltec.h"
#include "TimeLib.h"
#include <elapsedMillis.h>
#include <Adafruit_GFX.h>     // Core graphics library
#include "Adafruit_RA8875.h"
#include "Buffer8.h"
#include "dataDisplay.h"
#include "png.h"
#include "packets.h"
#include "touchscreen.h"
#include "menu.h"
#include "mainMenu.h"
#include "tires.h"
#include "gps.h"
#include "prefs.h"
#include "OLED_Print.h"
#include "pins.h"
#include "pairMenu.h"

#include "graphics/PX3_Flat.png.h"

SSD1306Wire displayOLED = SSD1306Wire(0x3c, SDA_OLED, SCL_OLED, RST_OLED, GEOMETRY_128_64);

constexpr float voltageScale = 19.8;
constexpr float runningVoltage = 13.0;

constexpr uint32_t screenDimDelay = 20 * 60 * 1000; // 20 minutes

bool have12v = false;
constexpr uint32_t displayRetryInterval = 15000;
uint32_t lastDisplayAttempt = 0;

constexpr uint16_t analogResolution = 12;
constexpr float analogMax = (1 << analogResolution);

void scanBus(TwoWire &bus) {
	Serial.println("Scanning Bus...");
	for (uint16_t i=1; i<127; i++) {
		bus.beginTransmission(i);
		byte error = bus.endTransmission();
		if (error == 0) {
			Serial.print("Device found at addr 0x");
			Serial.println(String(i, HEX));
		}
	}
	Serial.println("Scan Complete.");
}

void doCalibrate() {
	if (_touchScreen.runCalibration(&_prefData.touchCalibration)) {
		_touchScreen.setTouchMatrix(&_prefData.touchCalibration);
		Serial.println("Writing prefs.");
		_prefs.writePrefs();
	}
}

void packetCheck() {
	TPMSPacket packet;

	if (_packetMonitor.getPacket(&packet)) {
		Serial.printf("TPMS %s%06lX %d psi %d F%s%s\n", packet.simulated ? "SIM " : "",
			(unsigned long)packet.id, (int)lroundf(packet.pressure), (int)lroundf(packet.temperature),
			packet.fastLeak ? " LEAK" : "", packet.lowBattery ? " LOW BAT" : "");
		_tireHandler.recordPacket(packet);
	}
}

bool switchState() {
	pinMode(SWITCH_AND_12V_PIN, INPUT_PULLUP);
	pinMode(SWITCH_GND_PIN, OUTPUT);
	digitalWrite(SWITCH_GND_PIN, LOW);

	bool switchClosed = digitalRead(SWITCH_AND_12V_PIN) == LOW;

	pinMode(SWITCH_GND_PIN, INPUT);
	pinMode(SWITCH_AND_12V_PIN, INPUT);

	return switchClosed;
}

float voltageValue() {
	// switchState() leaves both pins as inputs. Share the ADC sample with the menu.
	static uint32_t sampledAt = 0;
	static float voltage = -1;
	const uint32_t now = millis();
	if (voltage < 0 || now - sampledAt >= 250) {
		const uint16_t raw = analogRead(SWITCH_AND_12V_PIN);
		voltage = raw < 10 ? 0 : raw * voltageScale / analogMax;
		sampledAt = now;
	}
	return voltage;
}

void soundTest() {
	constexpr uint32_t frequency = 100;
	constexpr uint32_t duration = 100;
	constexpr uint32_t interval = 1000000 / frequency;
	constexpr uint32_t offDuration = interval - duration;

	for (int i=0; i<frequency; i++) {
		digitalWrite(BUZZER_PIN, LOW);
		delayMicroseconds(duration);
		digitalWrite(BUZZER_PIN, HIGH);
		delayMicroseconds(offDuration);
	}
}

void setup() {
	delay(3000);
	Serial.begin(115200);
	Serial.flush();
	delay(50);

	Serial.println("Begin Startup");

	// soundTest();

	analogReadResolution(analogResolution);

	const bool switchClosed = switchState();
	const float voltage = voltageValue();
	have12v = voltage > 10.0;
	Serial.printf("Voltage: %0.2f\n", voltage);
	Serial.printf("12v Power: %s, Switch Closed: %s\n", have12v ? "yes":"no", switchClosed ? "yes":"no");

	Serial.println("Init OLED");
	pinMode(VEXT_PIN, OUTPUT);			// turn on VExt
	digitalWrite(VEXT_PIN, LOW);

	displayOLED.init();
	displayOLED.flipScreenVertically();
	displayOLED.setFont(ArialMT_Plain_10);
	displayOLED.setLogBuffer(6, 40);
	OLEDinited = true;

	// test_zones();
	OLEDprintln("Init Prefs...");
	_prefs.readPrefs();

	OLEDprintln("Init TFT display...");
	lastDisplayAttempt = millis();
	if (_touchScreen.startDisplay(have12v)) {
		OLEDprintln("Show splash screen...");
		drawPNG8(PX3_Flat_png, sizeof(PX3_Flat_png), &_display, 0, 0, true);
		delay(2000);

		OLEDprintln("Init Touchscreen...");
		_touchScreen.beginTouch();
	}

	OLEDprintln("Init PacketRadio...");
	_packetMonitor.begin();

	OLEDprintln("Init GPS...");
	_gps.begin();
	
	OLEDprintln("Init Modules...");
	_dataDisplay.begin();
	menuInit();

	OLEDprintln("Restore Tire Pressures...");
	_tireHandler.restoreSavedTireData();

	OLEDprintln("Init Done!");
}

bool allowScreenDim = false;

bool screenCanDim() {
	return allowScreenDim;
}

void setScreenCanDim(bool canDim) {
	allowScreenDim = canDim;
}

void systemUpdate() {
	packetCheck();
	_gps.update();
	// Only a live GPS speed can justify deferring timeouts while parked.
	_tireHandler.checkSensorData(_gpsData.simulated || !_gpsData.haveSpeed ||
		_gpsData.movingSeconds > 120 || _gpsData.stoppedSeconds > 3600);
}

void loop() {
	static uint32_t drawTime;
	static elapsedMillis engineStoppedTime;

	systemUpdate();

	static uint16_t drawIndex = 0;
	static elapsedMillis statusTime = 500;

	if (!_touchScreen.displayReady()) {
		drawIndex = 0;
		if (millis() - lastDisplayAttempt < displayRetryInterval) return;
		lastDisplayAttempt = millis();
		Serial.println("RA8875 offline, retrying display");
		if (!_touchScreen.startDisplay(have12v)) return;
		_dataDisplay.resetLayer();
		_touchScreen.beginTouch();
		statusTime = 500;
	}

	// An interrupted first calibration must resume before using scaled touches.
	if (!_prefData.touchCalibration.Divider) {
		doCalibrate();
		return;
	}

	if (statusTime >= 300) {
		statusTime = 0;
		elapsedMillis drawStart;
		while (_touchScreen.displayReady() && !_touchScreen.touchReady() && !_dataDisplay.showData(&drawIndex, &_gpsData)) {
			packetCheck();
		}
		drawTime = drawStart;
	}

	if (!_touchScreen.displayReady()) return;
	tsPoint_t touchPt;
	if (_touchScreen.screenTouch(&touchPt)) {
		if (_touchScreen.backlightEnabled()) {
			int16_t tireIndex = _tireHandler.indexOfTireAtPoint(touchPt);

			if (tireIndex != -1 && !_tireHandler.idForSensor(tireIndex)) {
				drawIndex = 0;
				_tireHandler.pressTire(tireIndex);
				runPairMenu(tireIndex);
			}
			else if (touchPt.y < topRowY) {
				_dataDisplay.toggleDrawGraphs();
				drawIndex = 0;
			}
			else if (touchPt.y < tireTopY) {
				drawIndex = 0;
				runMainMenu();
			}
			else {
				_tireHandler.showTemperature();
				statusTime = 500;
			}
		}
		engineStoppedTime = screenDimDelay / 2;				// set half sleep wait time
	}

	if (voltageValue() > runningVoltage) {
		engineStoppedTime = 0;
	}

	_touchScreen.enableBacklight(engineStoppedTime < screenDimDelay || !allowScreenDim);

	static elapsedMillis showTime;
	if (showTime >= 5000) {
		Serial.printf("%lu: Draw time=%lums, free heap=%lu, minimum free loop stack=%lu bytes\n",
			(unsigned long)millis(), (unsigned long)drawTime, (unsigned long)ESP.getFreeHeap(),
			(unsigned long)uxTaskGetStackHighWaterMark(nullptr));
		showTime = 0;
	}

	static bool oledCleared = false;
	static elapsedMillis oledClearTime;
	if (!oledCleared && oledClearTime>12000) {
		OLEDclear();
		oledCleared = true;
	}
}
