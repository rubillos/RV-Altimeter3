#include "tires.h"
#include "touchscreen.h"
#include "png.h"
#include "fonts/FreeSansBold30pt7b.h"
#include "fonts/FreeSansBold24pt7bCustom.h"
#include "fonts/FreeSansBold14pt7b.h"
#include "fonts/FreeSansBold9pt7b.h"
#include "graphics/Tire2.png.h"

constexpr uint16_t tireX[] = { 272, 416, 152, 272, 416, 536 };
constexpr uint16_t tireY[] = { tireTopY, tireTopY, tireTopY+80, tireTopY+80, tireTopY+80, tireTopY+80 };
constexpr uint16_t tireWidth = 110;
constexpr uint16_t tireHeight = 67;

void TireHandler::drawTires() {
	_display.fillRect(380, tireTopY+30, 40, 6, WHITE16);
	_display.fillRect(262, tireTopY+110, 280, 6, WHITE16);
	_display.fillRect(396, tireTopY+32, 6, 80, WHITE16);

	const bool showTemp = _tempTimer < temperatureTime;
	const bool alternate = (millis() / 1000) % 2 == 0;
	auto& canvas = _displayBuffer8;
	for (uint16_t i = 0; i < NUM_TIRES && _touchScreen.displayReady(); ++i) {
		const auto state = stateForSensor(i);
		const int16_t center = tireX[i] + tireWidth / 2 - 1;
		const int16_t baseline = tireY[i] + tireHeight - 13;
		const uint8_t color = outlineColor(i);
		canvas.setOffset(tireX[i], tireY[i]);
		drawPNG83(Tire2_png, sizeof(Tire2_png), &canvas, tireX[i], tireY[i], color);

		const auto tempColor = temperatureColorForSensor(i);
		const bool hot = state == TireState::Current && (tempColor == RED8 || tempColor == YELLOW8);
		if (state == TireState::Unpaired) {
			canvas.setFont(&FreeSansBold14pt7b);
			canvas.setTextColor(RED8);
			canvas.drawCenteredText("Not", center, baseline-23);
			canvas.drawCenteredText("Paired", center, baseline);
		} else if (state == TireState::Awaiting || state == TireState::TimedOut) {
			canvas.setFont(&FreeSansBold30pt7b);
			canvas.setTextColor(pressureColorForSensor(i));
			canvas.drawCenteredText(pressureStringForSensor(i), center, baseline - (state == TireState::Awaiting ? 6 : 0));
		} else if (showTemp || (hot && alternate)) {
			String text = temperatureStringForSensor(i);
			canvas.setFont(&FreeSansBold24pt7bCustom);
			canvas.setTextColor(tempColor);
			canvas.drawCenteredText(text, center + (text[0] == '1' ? -2 : 2), baseline-5);
		} else {
			String text = pressureStringForSensor(i, false);
			canvas.setFont(&FreeSansBold30pt7b);
			canvas.setTextColor(pressureColorForSensor(i));
			canvas.drawCenteredText(text, center - (text[0] == '1' ? 4 : 0), baseline-1);
		}
		canvas.draw(_display, tireWidth, tireHeight);

		// The 13-pixel gap between rows fits one line of 9 pt capitals.
		if (const char* label = statusLabel(i)) {
			const int16_t y = tireY[i] + tireHeight;
			canvas.setOffset(tireX[i], y);
			canvas.setFont(&FreeSansBold9pt7b);
			canvas.setTextColor(color);
			canvas.drawCenteredText(label, center, y+12);
			canvas.draw(_display, tireWidth, 13);
		}
	}
}

int16_t TireHandler::indexOfTireAtPoint(tsPoint_t pt) {
	for (uint16_t i=0; i<NUM_TIRES; i++) {
		if (pt.x>=tireX[i] && pt.x<=tireX[i]+tireWidth && pt.y>=tireY[i] && pt.y<=tireY[i]+tireHeight) {
			return i;
		}
	}
	return -1;
}

void TireHandler::pressTire(uint16_t index) {
	_display.fillRoundRect(tireX[index]+6, tireY[index]+11, tireWidth-13, tireHeight-23, 8, RA8875_WHITE);
}
