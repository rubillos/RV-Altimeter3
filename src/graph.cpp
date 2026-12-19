#include "graph.h"

#include "defs.h"
#include "touchscreen.h"
#include "dataDisplay.h"

#include "fonts/FreeSansBold9pt7b.h"

DataGraph::DataGraph(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t textColor, uint16_t dataColor, uint16_t edgeColor, bool rightSide) {
	_x=x; _y=y; _w=w; _h=h; _textColor=textColor; _dataColor=dataColor; _edgeColor=edgeColor, _rightSide=rightSide;

	const GFXfont* f = &FreeSansBold9pt7b;
	uint16_t buffW = _dataDisplay.getStringGlyphWidth(f, "99999") + 3;
	uint16_t buffH = _dataDisplay.ascenderForFont(f) + 5;

	_outlineBuff = new OutlineBuff(buffW, buffH, 2);
};

void DataGraph::draw() {
	uint16_t left, right, top, bottom;

	_display.drawFastHLine(_x, _y, _w, _edgeColor);
	_display.drawFastHLine(_x, _y+_h-1, _w, _edgeColor);
	if (_rightSide) {
		_display.drawFastVLine(_x, _y, _h, _edgeColor);
		left = _x+1;
	}
	else {
		_display.drawFastVLine(_x+_w-1, _y, _h, _edgeColor);
		left = _x;
	}

	top = _y+1;
	bottom = _y+_h-1;
	right = _x+_w-1;

	uint16_t drawHeight = bottom-top;
	uint16_t drawWidth = _w-1;
	uint16_t drawCount = min(_data->sampleCount(), drawWidth);
	bool coloredRamps = _upThreshold != 0 || _downThreshold != 0;

	if (_autoScale) {
		// Pad outward even below sea level. Round the lower bound toward -infinity.
		int vMin = drawCount ? _data->minimum(INT16_MAX) : 0;
		int vMax = drawCount ? _data->maximum(INT16_MIN) : 0;
		vMin -= abs(vMin) / 10;
		vMax += abs(vMax) / 10;
		const bool wide = vMax - vMin > 1000;
		const int grid = wide ? 1000 : 100;
		const int span = wide ? 2000 : 400;
		_scaleMin = (vMin < 0 ? vMin - grid + 1 : vMin) / grid * grid;
		// Keep at least one span for empty or flat histories.
		_scaleMax = _scaleMin + max(1, (vMax - _scaleMin + span - 1) / span) * span;
		_scaleStep = (_scaleMax - _scaleMin) / 4;
	}

	int16_t startOffset = _x+_w + (_rightSide ? -1 : -2);
	const int range = max(1, _scaleMax - _scaleMin);
	int16_t value = _data->getSample(0);

	for (uint16_t i=0; i<drawCount; i++) {
		int16_t nextValue = _data->getSample(i+1);
		const int level = min(range, max(0, value - _scaleMin));
		const int scaled = level * (drawHeight - 1) / range;

		if (scaled) {
			uint16_t color = _dataColor;

			if (coloredRamps) {
				if (nextValue - value > _downThreshold) {
					color = _downColor;
				}
				else if (value - nextValue > _upThreshold) {
					color = _upColor;
				}
			}
			
			_display.drawFastVLine(startOffset-i, _y+_h-2-scaled, scaled, color);
		}

		value = nextValue;
	}

	_outlineBuff->setFont(&FreeSansBold9pt7b);
	uint16_t textV = _outlineBuff->height() - 3;

	for (int v=_scaleMin; v<_scaleMax; v+=_scaleStep) {
		uint16_t scaled = (v - _scaleMin) * drawHeight / range;
		uint16_t vOffset = _y+_h-1-scaled;

		if (v>_scaleMin) {
			_display.drawFastHLine(left, vOffset, right-left, _edgeColor);
		}

		_outlineBuff->clear();
		_outlineBuff->setCursor(2, textV);
		_outlineBuff->print(v);
		_outlineBuff->outline8(0, 0, &_display, left+3, vOffset-textV-5, WHITE8, 0);
	}
}
