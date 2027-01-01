#pragma once

// A small INI reader for the files other mods write for this one (theme, survival needs, encounter packs).
// Sections keep their order and keys may repeat. No game types here.

#include <cctype>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fta
{
	inline std::string IniTrim(std::string_view a_text)
	{
		const auto first = a_text.find_first_not_of(" \t\r\n");
		if (first == std::string_view::npos) return {};
		const auto last = a_text.find_last_not_of(" \t\r\n");
		return std::string(a_text.substr(first, last - first + 1));
	}

	inline std::string IniLower(std::string_view a_text)
	{
		std::string out(a_text);
		for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		return out;
	}

	struct IniSection
	{
		std::string                                      name;    // as written
		std::vector<std::pair<std::string, std::string>> values;  // lower-case key, value

		// The last value of a key, or nullptr.
		const std::string* Find(std::string_view a_key) const
		{
			const auto key = IniLower(a_key);
			for (auto it = values.rbegin(); it != values.rend(); ++it) {
				if (it->first == key) return &it->second;
			}
			return nullptr;
		}
		std::string Text(std::string_view a_key, std::string a_default = {}) const
		{
			const auto* v = Find(a_key);
			return v ? *v : a_default;
		}
		float Number(std::string_view a_key, float a_default) const
		{
			const auto* v = Find(a_key);
			if (!v) return a_default;
			char*       end = nullptr;
			const float out = std::strtof(v->c_str(), &end);
			return end != v->c_str() && out == out && out > -1e12f && out < 1e12f ? out : a_default;
		}
		bool Flag(std::string_view a_key, bool a_default) const
		{
			const auto* v = Find(a_key);
			if (!v) return a_default;
			const auto s = IniLower(*v);
			if (s == "true" || s == "1" || s == "yes" || s == "on") return true;
			if (s == "false" || s == "0" || s == "no" || s == "off") return false;
			return a_default;
		}
		// RRGGBB or #RRGGBB or 0xRRGGBB.
		unsigned Color(std::string_view a_key, unsigned a_default) const
		{
			const auto* v = Find(a_key);
			if (!v) return a_default;
			std::string s = *v;
			if (s.starts_with('#')) s.erase(0, 1);
			else if (s.starts_with("0x") || s.starts_with("0X")) s.erase(0, 2);
			char*      end = nullptr;
			const auto out = std::strtoul(s.c_str(), &end, 16);
			return !s.empty() && end == s.c_str() + s.size() && out <= 0xFFFFFF ? static_cast<unsigned>(out) : a_default;
		}
	};

	// Lines starting with ; or # are comments. A ; preceded by a space starts a comment inside a line too.
	inline std::vector<IniSection> ParseIni(std::string_view a_text)
	{
		std::vector<IniSection> out;
		if (a_text.starts_with("\xEF\xBB\xBF")) a_text.remove_prefix(3);
		while (!a_text.empty()) {
			const auto end = a_text.find('\n');
			auto       line = IniTrim(a_text.substr(0, end));
			a_text.remove_prefix(end == std::string_view::npos ? a_text.size() : end + 1);
			if (line.empty() || line.front() == ';' || line.front() == '#') continue;
			if (line.front() == '[') {
				const auto close = line.find(']');
				if (close != std::string::npos) out.push_back({ IniTrim(std::string_view(line).substr(1, close - 1)), {} });
				continue;
			}
			const auto equals = line.find('=');
			if (equals == std::string::npos || out.empty()) continue;
			auto value = line.substr(equals + 1);
			for (std::size_t i = 1; i < value.size(); ++i) {
				if (value[i] == ';' && (value[i - 1] == ' ' || value[i - 1] == '\t')) {
					value.resize(i);
					break;
				}
			}
			out.back().values.emplace_back(IniLower(IniTrim(std::string_view(line).substr(0, equals))), IniTrim(value));
		}
		return out;
	}
}
