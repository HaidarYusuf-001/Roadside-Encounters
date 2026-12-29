#pragma once

// The vector art of the map journey: the road markings and the little traveller. All of it is original and
// drawn with straight lines, so it needs no files. Canvas has the usual movie-clip verbs: Style, NoStyle,
// Move, Line, Fill and EndFill. No engine types here.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace Art
{
	struct Pt
	{
		float x{ 0 }, y{ 0 };
	};

	enum PathStyle : int
	{
		kSolid,
		kDashed,
		kDotted,
		kRings,
		kCoins,
		kPathStyles
	};

	enum Icon : int
	{
		kArrow,
		kAdventurer,
		kHelm,
		kIcons
	};

	constexpr std::uint32_t kInk = 0x1A140C;
	constexpr std::uint32_t kGold = 0xF2D37A;
	constexpr std::uint32_t kIvory = 0xF0EDE4;  // the white of the map's own player marker
	constexpr std::uint32_t kGrey = 0xA8A59E;
	constexpr std::uint32_t kDark = 0x4A4843;
	constexpr float         kTau = 6.2831853f;

	template <class Canvas>
	void Circle(Canvas& c, Pt a_at, float a_radius, int a_sides = 10)
	{
		c.Move(a_at.x + a_radius, a_at.y);
		for (int i = 1; i <= a_sides; ++i) {
			const float a = kTau * static_cast<float>(i) / static_cast<float>(a_sides);
			c.Line(a_at.x + a_radius * std::cos(a), a_at.y + a_radius * std::sin(a));
		}
	}

	// Distance between two marks along the road, in units of 1% of the screen height.
	inline float Spacing(int a_style)
	{
		switch (a_style) {
		case kDashed: return 3.4f;
		case kDotted: return 2.0f;
		case kRings: return 2.8f;
		case kCoins: return 3.6f;
		default: return 1.0f;
		}
	}

	// A continuous stroke: the whole road for the solid style, one dash for the dashed one.
	template <class Canvas>
	void Stroke(Canvas& c, const std::vector<std::vector<Pt>>& a_runs, float u, std::uint32_t a_color = kGold)
	{
		for (const auto& [color, width, alpha] : { std::tuple{ kInk, 1.1f, 75.0f }, std::tuple{ a_color, 0.55f, 100.0f } }) {
			c.Style(u * width, color, alpha);
			for (const auto& run : a_runs) {
				for (std::size_t i = 0; i < run.size(); ++i) {
					if (i == 0) c.Move(run[i].x, run[i].y);
					else c.Line(run[i].x, run[i].y);
				}
			}
		}
	}

	// One mark of the dotted, ringed or coin road. a_phase makes neighbouring coins turn differently.
	template <class Canvas>
	void Mark(Canvas& c, int a_style, Pt a_at, float u, float a_phase, std::uint32_t a_color = kGold)
	{
		if (a_style == kDotted) {
			c.Style(u * 0.25f, kInk, 90.0f);
			c.Fill(a_color, 100.0f);
			Circle(c, a_at, u * 0.55f, 8);
			c.EndFill();
		} else if (a_style == kRings) {
			c.Style(u * 0.65f, kInk, 85.0f);
			Circle(c, a_at, u * 0.8f);
			c.Style(u * 0.32f, a_color, 100.0f);
			Circle(c, a_at, u * 0.8f);
		} else if (a_style == kCoins) {
			// A coin turning on its upright axis.
			const float turn = std::max(0.22f, std::fabs(std::cos(a_phase)));
			auto        disc = [&](float a_radius) {
				c.Move(a_at.x + a_radius * turn, a_at.y);
				for (int i = 1; i <= 12; ++i) {
					const float a = kTau * static_cast<float>(i) / 12.0f;
					c.Line(a_at.x + a_radius * turn * std::cos(a), a_at.y + a_radius * std::sin(a));
				}
			};
			c.Style(u * 0.25f, 0x5A3D08, 100.0f);
			c.Fill(0xF4C430, 100.0f);
			disc(u * 1.15f);
			c.EndFill();
			c.Style(u * 0.18f, 0xFFF0A8, 100.0f);
			disc(u * 0.68f);
		}
	}

	template <class Canvas>
	void Destination(Canvas& c, Pt p, float u, std::uint32_t a_color = kGold)
	{
		const float s = u * 0.9f;
		c.Style(u * 0.3f, kInk, 100.0f);
		c.Fill(a_color, 100.0f);
		c.Move(p.x, p.y - s);
		c.Line(p.x + s, p.y);
		c.Line(p.x, p.y + s);
		c.Line(p.x - s, p.y);
		c.Line(p.x, p.y - s);
		c.EndFill();
	}

	template <class Canvas>
	void Ambush(Canvas& c, Pt p, float u, float a_time)
	{
		const float s = u * (2.6f + 0.5f * std::sin(a_time * 9.0f));
		for (const auto& [color, width] : { std::pair{ kInk, 1.4f }, std::pair{ std::uint32_t{ 0xC0261C }, 0.8f } }) {
			c.Style(u * width, color, 100.0f);
			c.Move(p.x - s, p.y - s);
			c.Line(p.x + s, p.y + s);
			c.Move(p.x + s, p.y - s);
			c.Line(p.x - s, p.y + s);
		}
	}

	namespace Detail
	{
		// Local coordinates: x points the way the figure faces, y down, one unit = 1% of the screen height.
		template <class Canvas>
		struct Figure
		{
			Canvas& c;
			Pt      at;
			float   u;
			float   face;  // +1 right, -1 left

			Pt P(float x, float y) const { return { at.x + x * u * face, at.y + y * u }; }

			void Shape(std::uint32_t a_fill, std::initializer_list<Pt> a_points, float a_edge = 0.22f)
			{
				c.Style(u * a_edge, kInk, 100.0f);
				c.Fill(a_fill, 100.0f);
				bool first = true;
				Pt   start{};
				for (const auto& p : a_points) {
					const auto q = P(p.x, p.y);
					if (first) c.Move(q.x, q.y), start = q;
					else c.Line(q.x, q.y);
					first = false;
				}
				c.Line(start.x, start.y);
				c.EndFill();
			}
			// A limb: a thick coloured stroke with a dark edge.
			void Limb(std::uint32_t a_color, float a_width, std::initializer_list<Pt> a_points)
			{
				for (const auto& [color, width] : { std::pair{ kInk, a_width + 0.4f }, std::pair{ a_color, a_width } }) {
					c.Style(u * width, color, 100.0f);
					bool first = true;
					for (const auto& p : a_points) {
						const auto q = P(p.x, p.y);
						if (first) c.Move(q.x, q.y);
						else c.Line(q.x, q.y);
						first = false;
					}
				}
			}
			void Dot(std::uint32_t a_color, float x, float y, float r, float a_edge = 0.15f)
			{
				c.Style(u * a_edge, kInk, 100.0f);
				c.Fill(a_color, 100.0f);
				Circle(c, P(x, y), u * r, 10);
				c.EndFill();
			}
		};

		// An ellipse, for the stand.
		template <class Canvas>
		void Oval(Figure<Canvas>& f, std::uint32_t a_fill, float x, float y, float rx, float ry)
		{
			f.c.Style(f.u * 0.2f, kInk, 100.0f);
			f.c.Fill(a_fill, 100.0f);
			for (int i = 0; i <= 16; ++i) {
				const float a = kTau * static_cast<float>(i) / 16.0f;
				const auto  p = f.P(x + rx * std::cos(a), y + ry * std::sin(a));
				if (i == 0) f.c.Move(p.x, p.y);
				else f.c.Line(p.x, p.y);
			}
			f.c.EndFill();
		}

		// A hooded traveller with a staff, walking on a figurine stand. Lit from the front, shaded behind.
		template <class Canvas>
		void Adventurer(Figure<Canvas> f, float t)
		{
			const float s = std::sin(t * 7.0f), k = std::cos(t * 7.0f);
			const float bob = -0.18f * std::fabs(k);
			const float sway = 0.25f * std::sin(t * 7.0f - 1.0f);
			// the stand: a disc with a visible edge
			Oval(f, kDark, 0.0f, 3.55f, 2.5f, 0.8f);
			Oval(f, kGrey, 0.0f, 3.2f, 2.5f, 0.8f);
			// far leg
			f.Limb(kDark, 0.7f, { { -0.2f, 1.0f + bob }, { -0.3f - 0.6f * s, 2.0f }, { -0.3f - 1.1f * s, 3.05f - 0.4f * std::max(0.0f, -k) } });
			// cloak
			f.Shape(kGrey, { { -0.5f, -1.6f + bob }, { 0.4f, -1.5f + bob }, { 0.1f, 0.4f + bob }, { -0.6f, 2.0f + bob }, { -1.5f - sway, 2.3f + bob },
				{ -2.2f - sway, 1.8f + bob }, { -1.6f, 0.0f + bob }, { -1.1f, -1.2f + bob } });
			// near leg and boot
			const float foot = 0.2f + 1.1f * s, lift = 3.05f - 0.4f * std::max(0.0f, k);
			f.Limb(kIvory, 0.75f, { { 0.2f, 1.0f + bob }, { 0.3f + 0.6f * s, 2.0f }, { foot, lift } });
			f.Limb(kDark, 0.5f, { { foot - 0.1f, lift }, { foot + 0.55f, lift } });
			// tunic and belt
			f.Shape(kIvory, { { -0.6f, -1.4f + bob }, { 0.7f, -1.4f + bob }, { 0.95f, 0.2f + bob }, { 1.1f, 1.4f + bob }, { -0.7f, 1.4f + bob },
				{ -0.75f, 0.0f + bob } });
			f.Limb(kDark, 0.3f, { { -0.7f, 0.35f + bob }, { 0.95f, 0.35f + bob } });
			// hood and face
			const float hy = -2.35f + bob;
			f.Shape(kIvory, { { -0.9f, hy + 1.0f }, { -1.15f, hy - 0.1f }, { -0.6f, hy - 1.05f }, { 0.35f, hy - 1.2f }, { 1.05f, hy - 0.6f },
				{ 1.25f, hy + 0.3f }, { 0.8f, hy + 1.05f }, { 0.0f, hy + 1.2f } });
			f.Shape(kDark, { { 0.2f, hy - 0.65f }, { 0.85f, hy - 0.35f }, { 1.0f, hy + 0.3f }, { 0.6f, hy + 0.8f }, { 0.1f, hy + 0.55f },
				{ -0.05f, hy - 0.1f } }, 0.12f);
			f.Dot(kIvory, 0.62f, hy + 0.0f, 0.13f, 0.0f);
			// staff and the arm that swings it
			const float hand = 1.8f + 0.35f * s;
			f.Limb(kGrey, 0.22f, { { hand - 0.35f - 0.3f * s, -2.4f + bob }, { hand + 0.45f + 0.3f * s, 3.0f } });
			f.Limb(kIvory, 0.6f, { { 0.3f, -0.9f + bob }, { 0.9f + 0.2f * s, 0.1f + bob }, { hand, -0.1f + bob } });
			f.Dot(kIvory, hand, -0.1f + bob, 0.32f);
		}

		// An iron helm with a spectacle guard, after the old northern finds: a plain round cap, no horns.
		template <class Canvas>
		void Helm(Figure<Canvas> f, float t)
		{
			const float bob = -0.3f * std::fabs(std::sin(t * 7.0f));
			auto        y = [&](float a_y) { return a_y + bob; };
			// the shadow it hovers over
			Oval(f, kDark, 0.0f, 2.9f, 1.8f, 0.45f);
			// cap
			f.Shape(kIvory, { { -2.5f, y(0.2f) }, { -2.4f, y(-1.0f) }, { -1.8f, y(-2.0f) }, { -0.8f, y(-2.6f) }, { 0.0f, y(-2.75f) },
				{ 0.8f, y(-2.6f) }, { 1.8f, y(-2.0f) }, { 2.4f, y(-1.0f) }, { 2.5f, y(0.2f) } });
			// its shaded side
			f.Shape(kGrey, { { 0.3f, y(-2.6f) }, { 0.8f, y(-2.6f) }, { 1.8f, y(-2.0f) }, { 2.4f, y(-1.0f) }, { 2.5f, y(0.2f) }, { 1.0f, y(0.2f) },
				{ 0.9f, y(-1.4f) } }, 0.05f);
			// ridge over the top and band round the brow
			f.Limb(kGrey, 0.4f, { { 0.0f, y(-2.95f) }, { 0.0f, y(0.0f) } });
			f.Limb(kGrey, 0.6f, { { -2.5f, y(0.25f) }, { 2.5f, y(0.25f) } });
			// the spectacle guard: two rings round the eyes and a bar down the nose
			f.Shape(kDark, { { -2.2f, y(0.5f) }, { 2.2f, y(0.5f) }, { 1.9f, y(1.5f) }, { 0.9f, y(1.9f) }, { 0.0f, y(1.1f) }, { -0.9f, y(1.9f) },
				{ -1.9f, y(1.5f) } }, 0.05f);
			for (const float side : { -1.0f, 1.0f }) {
				f.Limb(kIvory, 0.45f, { { side * 0.35f, y(0.6f) }, { side * 1.9f, y(0.6f) }, { side * 1.75f, y(1.4f) }, { side * 1.0f, y(1.75f) },
					{ side * 0.4f, y(1.25f) }, { side * 0.35f, y(0.6f) } });
			}
			f.Limb(kIvory, 0.55f, { { 0.0f, y(0.4f) }, { 0.0f, y(2.2f) } });
			for (const float x : { -2.0f, -1.0f, 1.0f, 2.0f }) f.Dot(kDark, x, y(0.25f), 0.13f, 0.0f);
		}
	}

	// a_at is the point on the road; a_dx, a_dy the direction of travel on screen. a_turn is -1 facing left,
	// +1 facing right, and passes smoothly between them, so a figure turns round instead of flipping.
	template <class Canvas>
	void Traveller(Canvas& c, int a_icon, Pt a_at, float a_dx, float a_dy, float a_turn, float u, float a_time)
	{
		if (a_icon == kAdventurer || a_icon == kHelm) {
			const float face = (a_turn < 0.0f ? -1.0f : 1.0f) * std::clamp(std::fabs(a_turn), 0.3f, 1.0f);
			const Detail::Figure<Canvas> figure{ c, { a_at.x, a_at.y - u * 3.0f }, u, a_icon == kHelm ? 1.0f : face };
			if (a_icon == kHelm) Detail::Helm(figure, a_time);
			else Detail::Adventurer(figure, a_time);
			return;
		}
		float fx = a_dx, fy = a_dy;
		if (const float length = std::hypot(fx, fy); length > 0.01f) {
			fx /= length;
			fy /= length;
		} else {
			fx = 0.0f;
			fy = -1.0f;
		}
		const float rx = -fy, ry = fx, s = u * 1.6f, x = a_at.x, y = a_at.y;
		c.Style(u * 0.35f, kInk, 100.0f);
		c.Fill(0xF5ECD2, 100.0f);
		c.Move(x + fx * s * 1.3f, y + fy * s * 1.3f);
		c.Line(x - fx * s + rx * s * 0.9f, y - fy * s + ry * s * 0.9f);
		c.Line(x - fx * s * 0.45f, y - fy * s * 0.45f);
		c.Line(x - fx * s - rx * s * 0.9f, y - fy * s - ry * s * 0.9f);
		c.Line(x + fx * s * 1.3f, y + fy * s * 1.3f);
		c.EndFill();
	}
}
