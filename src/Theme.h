#pragma once

// The look of the journey screen, read from Data/SKSE/Plugins/RoadsideEncounters/Theme.ini every time a
// journey starts, so that a UI mod restyles it by shipping that one file. No game types here.

#include <string>

#include "IniFile.h"

struct Theme
{
	// [Font]
	std::string titleFont{ "$EverywhereBoldFont" };
	std::string font{ "$EverywhereMediumFont" };
	float       titleSize{ 4.6f };  // all sizes and positions: percent of the screen height
	float       textSize{ 2.5f };
	float       smallSize{ 2.0f };

	// [Colors]
	unsigned panel{ 0x14100B };
	unsigned border{ 0xC8AE72 };
	unsigned title{ 0xE9D9AE };
	unsigned text{ 0xE6DECB };
	unsigned muted{ 0x9C9380 };
	unsigned button{ 0x2A2218 };
	unsigned selected{ 0x8A6A2C };
	unsigned danger{ 0x9C2F22 };
	unsigned bar{ 0xD6B66A };
	float    panelAlpha{ 90.0f };

	// [Spotlight]
	bool     spotlight{ true };
	float    spotlightRadius{ 26.0f };
	float    spotlightDim{ 45.0f };  // alpha of the shade outside, 0..100
	float    spotlightFeather{ 5.0f };
	unsigned spotlightColor{ 0x000000 };
	bool     spotlightRing{ true };

	// [Layout]  x is percent of the screen width, y of the height
	float panelX{ 50.0f }, panelY{ 78.0f }, panelWidth{ 62.0f };  // width in percent of the height
	float panelScale{ 0.72f };                                    // of the panel and everything in it
	float clockX{ 50.0f }, clockY{ 4.0f };
	bool  showPanel{ true };  // false: another plugin or skin draws it
	bool  showClock{ true };

	// [Text]
	std::string ambushTitle{ "Ambush!" };
	std::string ambushText{ "Someone is waiting for you on the road." };
	std::string runLabel{ "Run" };
	std::string fightLabel{ "Fight" };
	std::string stopLabel{ "Stop" };
	std::string continueLabel{ "Continue" };
	std::string escapedText{ "You got away." };
	std::string caughtText{ "You could not get away!" };
	std::string fightText{ "You stand your ground." };
	std::string hint{ "A / D or arrows to choose, E or Enter to confirm" };
	std::string dayLabel{ "Day" };
	std::string nightLabel{ "Night" };
	std::string elapsedLabel{ "Travelled" };

	static Theme Parse(std::string_view a_text)
	{
		Theme t;
		for (const auto& s : fta::ParseIni(a_text)) {
			const auto name = fta::IniLower(s.name);
			auto       number = [&](const char* a_key, float& a_value, float a_lo, float a_hi) {
				const float v = s.Number(a_key, a_value);
				a_value = v < a_lo ? a_lo : (v > a_hi ? a_hi : v);
			};
			auto color = [&](const char* a_key, unsigned& a_value) { a_value = s.Color(a_key, a_value); };
			auto words = [&](const char* a_key, std::string& a_value) { a_value = s.Text(a_key, a_value); };
			if (name == "font") {
				words("titleFont", t.titleFont);
				words("font", t.font);
				number("titleSize", t.titleSize, 1.0f, 15.0f);
				number("textSize", t.textSize, 0.8f, 10.0f);
				number("smallSize", t.smallSize, 0.8f, 10.0f);
			} else if (name == "colors") {
				color("panel", t.panel), color("border", t.border), color("title", t.title), color("text", t.text);
				color("muted", t.muted), color("button", t.button), color("selected", t.selected), color("danger", t.danger);
				color("bar", t.bar);
				number("panelAlpha", t.panelAlpha, 0.0f, 100.0f);
			} else if (name == "spotlight") {
				t.spotlight = s.Flag("enabled", t.spotlight);
				t.spotlightRing = s.Flag("ring", t.spotlightRing);
				number("radius", t.spotlightRadius, 5.0f, 100.0f);
				number("dim", t.spotlightDim, 0.0f, 100.0f);
				number("feather", t.spotlightFeather, 0.0f, 30.0f);
				color("color", t.spotlightColor);
			} else if (name == "layout") {
				number("panelX", t.panelX, 0.0f, 100.0f), number("panelY", t.panelY, 0.0f, 100.0f), number("panelWidth", t.panelWidth, 20.0f, 150.0f);
				number("panelScale", t.panelScale, 0.4f, 1.6f);
				number("clockX", t.clockX, 0.0f, 100.0f), number("clockY", t.clockY, 0.0f, 100.0f);
				t.showPanel = s.Flag("showPanel", t.showPanel);
				t.showClock = s.Flag("showClock", t.showClock);
			} else if (name == "text") {
				words("ambushTitle", t.ambushTitle), words("ambushText", t.ambushText), words("run", t.runLabel), words("fight", t.fightLabel);
				words("stop", t.stopLabel), words("continue", t.continueLabel), words("escaped", t.escapedText), words("caught", t.caughtText);
				words("standing", t.fightText), words("hint", t.hint), words("day", t.dayLabel), words("night", t.nightLabel);
				words("elapsed", t.elapsedLabel);
			}
		}
		return t;
	}
};
