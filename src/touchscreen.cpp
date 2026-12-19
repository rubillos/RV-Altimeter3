#include "touchscreen.h"

#include "elapsedMillis.h"
#include "beep.h"
#include "defs.h"
#include "button.h"
#include "SimplyAtomic.h"
#include "pins.h"
#include "mainMenu.h"

constexpr uint16_t touchMax = 512;

constexpr uint32_t defaultTouchDelay = 500;
constexpr uint32_t repeatTouchDelay = 300;
constexpr uint32_t beepDuration = 20;

constexpr uint8_t dimDisplayPWM = 10;

volatile uint32_t interruptEnableTime;
volatile bool interrupted = false;
volatile bool touched = false;
volatile bool allowRepeat = false;

SPIClass LCDSPI(HSPI);
Adafruit_RA8875 _display = Adafruit_RA8875(RA8875_CS, RA8875_RESET);
RA8875_Buffer8 _displayBuffer8(0, 0, cellWidth, cellHeight);

void IRAM_ATTR touchInterrupt() {
    static uint32_t lastTouchTime = 0;
    uint32_t time = millis();
    uint32_t interruptDelay = time - interruptEnableTime;

    interrupted = true;

    if (!touched && ((interruptDelay > defaultTouchDelay) || (allowRepeat && (time-lastTouchTime)>repeatTouchDelay))) {
        lastTouchTime = time;
        touched = true;
    }
}

void TouchScreen::enableBacklight(bool enable) {
    if (displayReady() && enable != _backlightOn) {
        _backlightOn = enable;

        if (enable) {
            _display.PWM1out((_have12v) ? 255 : 127);	// set backlight
        }
        else {
            _display.PWM1out(dimDisplayPWM);
        }
    }
}

bool TouchScreen::displayReady() const {
    return _initialized && !_display.faulted();
}

bool TouchScreen::startDisplay(bool have12v) {
    _initialized = false;
    _backlightOn = false;
    _have12v = have12v;
    if (_touchAttached) {
        detachInterrupt(RA8875_INT);
        _touchAttached = false;
    }
    interrupted = false;
    touched = false;
    allowRepeat = false;
    if (!_spiStarted) {
        LCDSPI.begin(RA8875_SCK, RA8875_MISO, RA8875_MOSI, RA8875_CS);
        _spiStarted = true;
    }
    if (!_display.begin(RA8875_800x480, &LCDSPI)) {
        Serial.println("RA8875 Not Found!");
        return false;
    }

    pinMode(RA8875_WAIT, INPUT_PULLUP);
    _display.setWaitPin(RA8875_WAIT);

    _display.setLayerMode(true);
    _display.graphicsMode();
    _display.fillScreen(BLACK8);
    if (_display.faulted()) return false;

    _display.displayOn(true);
    delay(1);
    _display.GPIOX(true);
    delay(200);
    _display.PWM1config(true, RA8875_PWM_CLK_DIV1024); // PWM output for backlight
    delay(100);
    _initialized = true;
    enableBacklight(true);

    _displayBuffer8.setTextSize(1);
    _displayBuffer8.setTextWrap(false);
    return displayReady();
}

void TouchScreen::beginTouch() {
    if (!displayReady() || _touchAttached) return;
    pinMode(RA8875_INT, INPUT_PULLUP);

    interruptEnableTime = millis();
    attachInterrupt(RA8875_INT, touchInterrupt, FALLING);
    _touchAttached = true;
    _display.touchEnable(true);
}

void TouchScreen::allowNextRepeat() {
    allowRepeat = true;
}

bool TouchScreen::touchReady() {
    return touched;
}

void TouchScreen::touchRefresh() {
    if (interrupted && !touched) {
        uint32_t time = millis();

        ATOMIC() {
            interrupted = false;
            interruptEnableTime = time;
        }

        // Serial.printf("%d: Was interrupted\n", millis());

        uint16_t x, y;
        _display.touchRead(&x, &y);
    }
}

bool TouchScreen::touchEvent(tsPoint_t* touchPt) {
    bool result = false;

    if (interrupted) {
        uint32_t time = millis();
        bool wasTouched;

        ATOMIC() {
            wasTouched = touched;
            touched = false;
            interrupted = false;
            interruptEnableTime = time;
        }

        // Serial.printf("%d: Was interrupted\n", millis());

        uint16_t x, y;
        if (!_display.touchRead(&x, &y)) return false;
        if (wasTouched) {
            _beeper.beep(beepDuration);
            // Serial.printf("Touched: x=0x%3X, y=0x%03X\n", x, y);

            touchPt->x = x;
            touchPt->y = y;
            allowRepeat = false;
            result = true;
        }

    }
    return result;
}

bool TouchScreen::screenTouch(tsPoint_t* screenPt, tsMatrix_t* matrix) {
    tsPoint_t touchPt;

    if (matrix == NULL) {
        matrix = &_matrix;
    }

    // Always acknowledge pending touch IRQs, even before the first calibration.
    if (touchEvent(&touchPt) && matrix->Divider) {
        *screenPt = scaleTouchPoint(touchPt, matrix);
        return true;
    }
    else {
        return false;
    }
}

bool TouchScreen::computeCalibrationMatrix(tsPoint_t* displayPts, tsPoint_t* touchPts, tsMatrix_t* matrix) {
	matrix->Divider = ((touchPts[0].x - touchPts[2].x) * (touchPts[1].y - touchPts[2].y)) -
						((touchPts[1].x - touchPts[2].x) * (touchPts[0].y - touchPts[2].y)) ;

	if( matrix->Divider == 0 ) {
		return false;
	}
	else {
		matrix->An = ((displayPts[0].x - displayPts[2].x) * (touchPts[1].y - touchPts[2].y)) -
						((displayPts[1].x - displayPts[2].x) * (touchPts[0].y - touchPts[2].y)) ;

		matrix->Bn = ((touchPts[0].x - touchPts[2].x) * (displayPts[1].x - displayPts[2].x)) -
						((displayPts[0].x - displayPts[2].x) * (touchPts[1].x - touchPts[2].x)) ;

		matrix->Cn = (touchPts[2].x * displayPts[1].x - touchPts[1].x * displayPts[2].x) * touchPts[0].y +
						(touchPts[0].x * displayPts[2].x - touchPts[2].x * displayPts[0].x) * touchPts[1].y +
						(touchPts[1].x * displayPts[0].x - touchPts[0].x * displayPts[1].x) * touchPts[2].y ;

		matrix->Dn = ((displayPts[0].y - displayPts[2].y) * (touchPts[1].y - touchPts[2].y)) -
						((displayPts[1].y - displayPts[2].y) * (touchPts[0].y - touchPts[2].y)) ;

		matrix->En = ((touchPts[0].x - touchPts[2].x) * (displayPts[1].y - displayPts[2].y)) -
						((displayPts[0].y - displayPts[2].y) * (touchPts[1].x - touchPts[2].x)) ;

		matrix->Fn = (touchPts[2].x * displayPts[1].y - touchPts[1].x * displayPts[2].y) * touchPts[0].y +
						(touchPts[0].x * displayPts[2].y - touchPts[2].x * displayPts[0].y) * touchPts[1].y +
						(touchPts[1].x * displayPts[0].y - touchPts[0].x * displayPts[1].y) * touchPts[2].y ;

		return true;
	}
}

tsPoint_t TouchScreen::scaleTouchPoint(tsPoint_t touchPt, tsMatrix_t* matrix) {
  tsPoint_t scaled;

  if(matrix->Divider != 0) {
    scaled.x = ( (matrix->An * touchPt.x) + (matrix->Bn * touchPt.y) + matrix->Cn ) / matrix->Divider ;
    scaled.y = ( (matrix->Dn * touchPt.x) + (matrix->En * touchPt.y) + matrix->Fn ) / matrix->Divider ;
  }
  else {
    scaled.x = scaled.y = 0;
  }

  return scaled;
}

constexpr uint16_t calibrationDotSize = 16;

ButtonScheme calibrateScheme = { RA8875_YELLOW, RA8875_BLACK, RA8875_BLACK, 3, 3 };
Label labelTouchCalibrate(0,  120, 800, 32, "Touch calibration dots...", calibrateScheme);

bool TouchScreen::runCalibration(tsMatrix_t* matrix) {
    if (!displayReady()) return false;
    const bool canCancel = matrix->Divider != 0;
    uint8_t dotBits = 0b111;
    tsPoint_t touchPts[3];
    tsPoint_t screenPts[3];

    screenPts[0] = { _display.width() * 1 / 10, _display.height() * 1 / 10 };
    screenPts[1] = { _display.width() * 5 / 10, _display.height() * 9 / 10 };
    screenPts[2] = { _display.width() * 9 / 10, _display.height() * 5 / 10 };

    _display.fillScreen(RA8875_BLACK);

    labelTouchCalibrate.draw();

    for (uint8_t i=0; i<3; i++) {
        _display.fillCircle(screenPts[i].x, screenPts[i].y, calibrationDotSize + 4, RA8875_WHITE);
        _display.fillCircle(screenPts[i].x, screenPts[i].y, calibrationDotSize, RA8875_BLACK);
    }

    if (canCancel) buttonBack.draw(false, true);

    uint16_t one_third = touchMax/3;
    uint16_t two_thirds = touchMax*2/3;
    tsPoint_t pt;
    while (dotBits) {
        if (!displayReady()) return false;
        systemUpdate();
        if (!touchEvent(&pt)) continue;

        Serial.printf("Touch pt: x=0x%3X, y=0x%3X\n", pt.x, pt.y);

        int16_t ptIndex = -1;

        if (pt.x < one_third && pt.y < one_third) {
            ptIndex = 0;
        }
        else if (pt.x > one_third && pt.x < two_thirds && pt.y > two_thirds) {
            ptIndex = 1;
        }
        else if (pt.x > two_thirds && pt.y > one_third && pt.y < two_thirds) {
            ptIndex = 2;
        }
        else if (canCancel && pt.x < one_third && pt.y > two_thirds) {
            buttonBack.draw(true, true);
            _display.fillScreen(RA8875_BLACK);
            return false;
        }

        if (ptIndex != -1) {
            _display.fillCircle(screenPts[ptIndex].x, screenPts[ptIndex].y, calibrationDotSize - 4, RA8875_GREEN);
            dotBits &= ~(1<<ptIndex);
            touchPts[ptIndex] = pt;
        }
    }

    tsMatrix_t candidate{};
    if (!computeCalibrationMatrix(screenPts, touchPts, &candidate)) return false;

    _display.fillScreen(RA8875_BLACK);
    _display.textMode();
    _display.textEnlarge(2);
    _display.textSetCursor(170, 120);
    _display.textColor(RA8875_GREEN, RA8875_BLACK);
    _display.textWrite("Touch to test...");
    _display.graphicsMode();
    _display.textTransparent(RA8875_BLACK);

    buttonDone.draw(false, true);

    bool done = false;
    while (!done && displayReady()) {
        tsPoint_t screenPt;

        if (screenTouch(&screenPt, &candidate)) {
            done = buttonDone.hitTest(screenPt);
            if (done) {
                buttonDone.draw(true, true);
            }
            else {
                _display.fillCircle(screenPt.x, screenPt.y, 16, RA8875_YELLOW);
            }
        }
        systemUpdate();
    }
    _display.fillScreen(RA8875_BLACK);
    if (!displayReady()) return false;
    *matrix = candidate;
    return true;
}

void TouchScreen::setTouchMatrix(tsMatrix_t* matrix) {
    _matrix = *matrix;
}

TouchScreen _touchScreen;
