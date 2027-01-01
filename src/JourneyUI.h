#pragma once

// The panels of the journey screen: the lit circle round the traveller, the ambush announcement, the clock
// Drawn with the movie's drawing API plus text fields, all styled by the Theme.
// Canvas has Style, Move, Line, Fill, EndFill, Call, Text(slot, x, y, width, size, font, colour, text) and
// the screen rectangle left, top, width, height. No game types here.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "Theme.h"

namespace UI
{
	enum TextSlot : int
	{
		kTitle,
		kBody,
		kFirst,
		kSecond,
		kHint,
		kClock,
		kElapsed,
		kSlots
	};

	struct Screen
	{
		float left{ 0 }, top{ 0 }, width{ 1920 }, height{ 1080 };
		float Unit() const { return height / 100.0f; }
		float X(float a_percent) const { return left + width * a_percent / 100.0f; }
		float Y(float a_percent) const { return top + height * a_percent / 100.0f; }
	};

	constexpr float kTau = 6.2831853f;

	template <class Canvas>
	void Rect(Canvas& c, float x, float y, float w, float h)
	{
		c.Move(x, y);
		c.Line(x + w, y);
		c.Line(x + w, y + h);
		c.Line(x, y + h);
		c.Line(x, y);
	}

	// A rectangle with cut corners.
	template <class Canvas>
	void Plate(Canvas& c, float x, float y, float w, float h, float a_cut)
	{
		c.Move(x + a_cut, y);
		c.Line(x + w - a_cut, y);
		c.Line(x + w, y + a_cut);
		c.Line(x + w, y + h - a_cut);
		c.Line(x + w - a_cut, y + h);
		c.Line(x + a_cut, y + h);
		c.Line(x, y + h - a_cut);
		c.Line(x, y + a_cut);
		c.Line(x + a_cut, y);
	}

	// One ring between two radii as a single outline (out along one circle, back along the other), so it does
	// not depend on how the movie fills overlapping shapes.
	template <class Canvas>
	void Ring(Canvas& c, float x, float y, float a_inner, float a_outer, unsigned a_color, float a_alpha)
	{
		constexpr int kSides = 72;
		c.Fill(a_color, a_alpha);
		c.Move(x + a_inner, y);
		for (int i = 1; i <= kSides; ++i) {
			const float a = kTau * static_cast<float>(i) / kSides;
			c.Line(x + a_inner * std::cos(a), y + a_inner * std::sin(a));
		}
		c.Line(x + a_outer, y);
		for (int i = 1; i <= kSides; ++i) {
			const float a = -kTau * static_cast<float>(i) / kSides;
			c.Line(x + a_outer * std::cos(a), y + a_outer * std::sin(a));
		}
		c.Line(x + a_inner, y);
		c.EndFill();
	}

	// The map stays as it is inside the circle and is shaded outside it.
	template <class Canvas>
	void Spotlight(Canvas& c, const Screen& s, const Theme& t, float x, float y)
	{
		if (!t.spotlight || t.spotlightDim <= 0.0f) return;
		const float     u = s.Unit();
		const float     r = t.spotlightRadius * u, soft = t.spotlightFeather * u;
		constexpr int   kBands = 10;
		c.Call("lineStyle", {});
		if (soft > 0.0f) {
			for (int i = 0; i < kBands; ++i) {
				Ring(c, x, y, r + soft * static_cast<float>(i) / kBands, r + soft * static_cast<float>(i + 1) / kBands, t.spotlightColor,
					t.spotlightDim * (static_cast<float>(i) + 0.5f) / kBands);
			}
		}
		// Far enough to cover the screen wherever the circle is.
		Ring(c, x, y, r + soft, (s.width + s.height) * 1.5f, t.spotlightColor, t.spotlightDim);
		if (t.spotlightRing) {
			c.Style(u * 0.22f, t.border, 70.0f);
			c.Move(x + r, y);
			for (int i = 1; i <= 72; ++i) {
				const float a = kTau * static_cast<float>(i) / 72.0f;
				c.Line(x + r * std::cos(a), y + r * std::sin(a));
			}
		}
	}

	struct Panel
	{
		std::string title, body, first, second, hint;
		int         selected{ -1 };  // 0 the first button, 1 the second
		bool        buttons{ false };
	};

	// Returns nothing; the caller decides what the keys do.
	template <class Canvas>
	void DrawPanel(Canvas& c, const Screen& s, const Theme& t, const Panel& p)
	{
		if (!t.showPanel) return;
		const float u = s.Unit() * t.panelScale;
		const float w = t.panelWidth * u, pad = 2.0f * u;
		const float titleH = t.titleSize * u * 1.35f, bodyH = p.body.empty() ? 0.0f : t.textSize * u * 2.9f;
		const float buttonH = p.buttons ? t.textSize * u * 2.2f : 0.0f, hintH = p.buttons && !p.hint.empty() ? t.smallSize * u * 1.8f : 0.0f;
		const float h = pad * 2.0f + titleH + bodyH + (p.buttons ? buttonH + u : 0.0f) + hintH;
		const float x = s.X(t.panelX) - w * 0.5f, y = s.Y(t.panelY) - h * 0.5f;
		c.Style(u * 0.25f, t.border, 100.0f);
		c.Fill(t.panel, t.panelAlpha);
		Plate(c, x, y, w, h, 1.4f * u);
		c.EndFill();
		c.Style(u * 0.1f, t.border, 45.0f);
		Plate(c, x + 0.6f * u, y + 0.6f * u, w - 1.2f * u, h - 1.2f * u, 1.1f * u);
		float at = y + pad;
		c.Text(kTitle, x + pad, at, w - pad * 2.0f, t.titleSize * u, t.titleFont, t.title, p.title);
		at += titleH;
		if (!p.body.empty()) {
			c.Text(kBody, x + pad, at, w - pad * 2.0f, t.textSize * u, t.font, t.text, p.body);
			at += bodyH;
		}
		if (p.buttons) {
			const float bw = (w - pad * 3.0f) * 0.5f;
			for (int i = 0; i < 2; ++i) {
				const float bx = x + pad + static_cast<float>(i) * (bw + pad);
				const bool  on = p.selected == i;
				c.Style(u * (on ? 0.3f : 0.12f), on ? t.title : t.border, 100.0f);
				c.Fill(on ? (i == 1 ? t.danger : t.selected) : t.button, 100.0f);
				Plate(c, bx, at, bw, buttonH, 0.8f * u);
				c.EndFill();
				c.Text(i == 0 ? kFirst : kSecond, bx, at + (buttonH - t.textSize * u * 1.45f) * 0.5f, bw, t.textSize * u, t.titleFont,
					on ? t.title : t.text, i == 0 ? p.first : p.second);
			}
			at += buttonH + u;
			if (hintH > 0.0f) c.Text(kHint, x + pad, at, w - pad * 2.0f, t.smallSize * u, t.font, t.muted, p.hint);
		}
	}

	inline std::string ClockText(float a_hour)
	{
		int minutes = static_cast<int>(std::floor(std::fmod(std::fmod(a_hour, 24.0f) + 24.0f, 24.0f) * 60.0f));
		char text[16];
		std::snprintf(text, sizeof(text), "%02d:%02d", (minutes / 60) % 24, minutes % 60);
		return text;
	}

	inline std::string DurationText(float a_hours)
	{
		const int minutes = static_cast<int>(std::floor(std::max(0.0f, a_hours) * 60.0f));
		char      text[24];
		if (minutes >= 24 * 60) std::snprintf(text, sizeof(text), "%dd %dh", minutes / 1440, (minutes / 60) % 24);
		else std::snprintf(text, sizeof(text), "%dh %02dm", minutes / 60, minutes % 60);
		return text;
	}

	// The time of day as it passes on the way, with a sun or a moon.
	template <class Canvas>
	void DrawClock(Canvas& c, const Screen& s, const Theme& t, float a_hour, float a_elapsed, bool a_night)
	{
		if (!t.showClock) return;
		const float u = s.Unit();
		const float w = 30.0f * u, h = 8.4f * u;
		const float x = s.X(t.clockX) - w * 0.5f, y = s.Y(t.clockY);
		c.Style(u * 0.2f, t.border, 100.0f);
		c.Fill(t.panel, t.panelAlpha);
		Plate(c, x, y, w, h, 1.2f * u);
		c.EndFill();
		const float ix = x + 4.4f * u, iy = y + h * 0.5f, r = 1.7f * u;
		c.Call("lineStyle", {});
		c.Fill(t.bar, 100.0f);
		if (a_night) {
			// A crescent: the outer half circle and a flatter one back.
			c.Move(ix, iy - r);
			for (int i = 1; i <= 12; ++i) {
				const float a = -kTau * 0.25f - kTau * 0.5f * static_cast<float>(i) / 12.0f;
				c.Line(ix + r * std::cos(a), iy + r * std::sin(a));
			}
			for (int i = 1; i <= 12; ++i) {
				const float a = kTau * 0.25f + kTau * 0.5f * static_cast<float>(i) / 12.0f;
				c.Line(ix + r * 0.45f * std::cos(a), iy + r * std::sin(a));
			}
		} else {
			c.Move(ix + r * 0.75f, iy);
			for (int i = 1; i <= 16; ++i) {
				const float a = kTau * static_cast<float>(i) / 16.0f;
				c.Line(ix + r * 0.75f * std::cos(a), iy + r * 0.75f * std::sin(a));
			}
		}
		c.EndFill();
		if (!a_night) {
			c.Style(u * 0.25f, t.bar, 100.0f);
			for (int i = 0; i < 8; ++i) {
				const float a = kTau * static_cast<float>(i) / 8.0f;
				c.Move(ix + r * 1.05f * std::cos(a), iy + r * 1.05f * std::sin(a));
				c.Line(ix + r * 1.55f * std::cos(a), iy + r * 1.55f * std::sin(a));
			}
		}
		const float tx = x + 7.5f * u, tw = w - 8.5f * u;
		c.Text(kClock, tx, y + 0.5f * u, tw, t.textSize * u * 1.25f, t.titleFont, t.title,
			ClockText(a_hour) + "  " + (a_night ? t.nightLabel : t.dayLabel));
		c.Text(kElapsed, tx, y + h - t.smallSize * u * 1.9f, tw, t.smallSize * u, t.font, t.muted, t.elapsedLabel + " " + DurationText(a_elapsed));
	}
}
