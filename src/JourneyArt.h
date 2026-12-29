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
		kGoblin,
		kWolf,
		kFox,
		kIcons
	};

	constexpr std::uint32_t kInk = 0x1A140C;
	constexpr std::uint32_t kGold = 0xF2D37A;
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
	void Stroke(Canvas& c, const std::vector<std::vector<Pt>>& a_runs, float u)
	{
		for (const auto& [color, width, alpha] : { std::tuple{ kInk, 1.1f, 75.0f }, std::tuple{ kGold, 0.55f, 100.0f } }) {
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
	void Mark(Canvas& c, int a_style, Pt a_at, float u, float a_phase)
	{
		if (a_style == kDotted) {
			c.Style(u * 0.25f, kInk, 90.0f);
			c.Fill(kGold, 100.0f);
			Circle(c, a_at, u * 0.55f, 8);
			c.EndFill();
		} else if (a_style == kRings) {
			c.Style(u * 0.65f, kInk, 85.0f);
			Circle(c, a_at, u * 0.8f);
			c.Style(u * 0.32f, kGold, 100.0f);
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
	void Destination(Canvas& c, Pt p, float u)
	{
		const float s = u * 0.9f;
		c.Style(u * 0.3f, kInk, 100.0f);
		c.Fill(kGold, 100.0f);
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

		// Running, both arms stretched out to grab.
		template <class Canvas>
		void Goblin(Figure<Canvas> f, float t)
		{
			constexpr std::uint32_t skin = 0x7DA83C, shade = 0x5C8029, cloth = 0x7A4A24;
			const float             s = std::sin(t * 13.0f), k = std::cos(t * 13.0f);
			const float             bob = -std::fabs(k) * 0.35f;
			// far arm and leg
			f.Limb(shade, 0.55f, { { 0.3f, -0.4f + bob }, { 1.9f, -0.9f + bob - 0.25f * k }, { 3.2f, -0.7f + bob + 0.3f * k } });
			f.Limb(shade, 0.65f, { { -0.4f, 1.0f + bob }, { -0.5f - 1.0f * s, 2.0f }, { -0.8f - 1.6f * s, 3.0f - std::max(0.0f, -s) } });
			// body
			f.Shape(cloth, { { -1.0f, -0.6f + bob }, { 0.8f, -1.0f + bob }, { 1.0f, 0.6f + bob }, { 0.2f, 1.6f + bob }, { -0.3f, 1.0f + bob },
				{ -0.9f, 1.7f + bob }, { -1.3f, 0.8f + bob } });
			// near leg
			f.Limb(skin, 0.7f, { { -0.2f, 1.1f + bob }, { 0.1f + 1.1f * s, 2.0f }, { -0.2f + 1.7f * s, 3.1f - std::max(0.0f, s) } });
			// head with long ears
			const float hy = -2.0f + bob;
			f.Shape(skin, { { -0.3f, hy - 0.4f }, { -2.9f, hy - 1.5f }, { -0.7f, hy + 0.6f } });
			f.Shape(skin, { { -0.6f, hy - 1.1f }, { 0.7f, hy - 1.3f }, { 1.5f, hy - 0.5f }, { 2.4f, hy + 0.1f }, { 1.4f, hy + 0.35f },
				{ 1.2f, hy + 1.1f }, { 0.1f, hy + 1.2f }, { -0.8f, hy + 0.4f } });
			f.Dot(0xFFD92E, 0.75f, hy - 0.35f, 0.38f);
			f.Dot(kInk, 0.9f, hy - 0.33f, 0.14f);
			f.Limb(0x3A2410, 0.12f, { { 0.3f, hy + 0.6f }, { 1.15f, hy + 0.65f } });
			// near arm with claws
			const float hx = 3.6f, ay = 0.2f + bob - 0.3f * k;
			f.Limb(skin, 0.65f, { { 0.2f, -0.2f + bob }, { 1.9f, 0.4f + bob + 0.25f * k }, { hx, ay } });
			for (const float spread : { -0.55f, 0.0f, 0.55f }) f.Limb(skin, 0.2f, { { hx, ay }, { hx + 0.85f, ay + spread } });
		}

		// A wolf head that snaps its jaws as it advances.
		template <class Canvas>
		void Wolf(Figure<Canvas> f, float t)
		{
			constexpr std::uint32_t fur = 0x8C8F96, dark = 0x5E6169, light = 0xC9CBD0;
			const float             open = std::fabs(std::sin(t * 9.0f));  // 0 shut, 1 wide
			const float             up = -0.9f * open, down = 1.5f * open;
			// mouth behind the jaws
			f.Shape(0x8E2A2A, { { -0.4f, 0.4f }, { 3.0f, 0.3f + up }, { 2.6f, 0.6f + down } }, 0.1f);
			// lower jaw
			f.Shape(light, { { -1.2f, 0.3f }, { 0.4f, 0.6f + 0.2f * down }, { 2.7f, 0.7f + down }, { 2.3f, 1.4f + down }, { 0.2f, 1.9f + 0.4f * down },
				{ -1.6f, 1.5f } });
			// skull, ruff and upper jaw
			f.Shape(fur, { { -1.6f, -1.5f }, { -0.2f, -1.9f }, { 0.9f, -1.1f }, { 3.2f, -0.3f + up }, { 3.3f, 0.3f + up }, { 0.2f, 0.4f },
				{ -0.9f, 0.9f }, { -1.7f, 2.0f }, { -2.1f, 0.9f }, { -3.0f, 1.0f }, { -2.4f, 0.0f }, { -3.0f, -0.6f }, { -2.1f, -0.9f } });
			f.Shape(dark, { { -1.7f, -1.4f }, { -1.6f, -3.4f }, { -0.5f, -1.8f } });
			f.Shape(fur, { { -0.8f, -1.8f }, { -0.1f, -3.5f }, { 0.5f, -1.4f } });
			f.Dot(0xFFC222, 0.35f, -0.85f, 0.36f);
			f.Dot(kInk, 0.48f, -0.83f, 0.14f);
			f.Dot(kInk, 3.25f, -0.2f + up, 0.36f);
			// fangs
			if (open > 0.25f) {
				f.Shape(0xFFFFFF, { { 2.3f, 0.3f + 0.75f * up }, { 2.7f, 0.3f + 0.82f * up }, { 2.45f, 1.0f + 0.75f * up } }, 0.08f);
				f.Shape(0xFFFFFF, { { 1.8f, 0.7f + 0.7f * down }, { 2.2f, 0.7f + 0.8f * down }, { 2.05f, 0.05f + 0.75f * down } }, 0.08f);
			}
		}

		// A fox at full gallop, tail streaming.
		template <class Canvas>
		void Fox(Figure<Canvas> f, float t)
		{
			constexpr std::uint32_t fur = 0xD9701E, shade = 0xA34E12, white = 0xF7EFDF, sock = 0x2B1B10;
			const float             s = std::sin(t * 14.0f), k = std::cos(t * 14.0f);
			const float             bob = -0.3f * std::fabs(s);
			const float             wave = 0.45f * std::sin(t * 14.0f + 1.6f);
			// far legs
			f.Limb(shade, 0.45f, { { 1.1f, 0.6f + bob }, { 1.6f - 1.0f * s, 1.6f }, { 2.1f - 1.9f * s, 2.5f - std::max(0.0f, k) } });
			f.Limb(shade, 0.45f, { { -1.3f, 0.6f + bob }, { -1.7f + 1.0f * s, 1.6f }, { -2.2f + 1.9f * s, 2.5f - std::max(0.0f, -k) } });
			// tail
			f.Shape(fur, { { -1.7f, -0.3f + bob }, { -3.3f, -1.4f + bob + wave }, { -4.9f, -1.1f + bob - wave }, { -3.6f, 0.0f + bob + wave },
				{ -1.8f, 0.6f + bob } });
			f.Shape(white, { { -4.1f, -1.25f + bob - 0.3f * wave }, { -4.9f, -1.1f + bob - wave }, { -4.15f, -0.45f + bob } }, 0.1f);
			// body
			f.Shape(fur, { { -2.0f, -0.2f + bob }, { -0.6f, -0.9f + bob }, { 1.3f, -0.8f + bob }, { 1.9f, 0.3f + bob }, { 0.8f, 1.0f + bob },
				{ -1.4f, 0.9f + bob } });
			// near legs, with dark socks
			for (const auto& [x, phase] : { std::pair{ 1.3f, s }, std::pair{ -1.1f, -s } }) {
				const float lift = std::max(0.0f, x > 0.0f ? -k : k);
				f.Limb(fur, 0.5f, { { x, 0.6f + bob }, { x + 0.5f * (x > 0 ? 1.0f : -1.0f) + 1.0f * phase, 1.6f } });
				f.Limb(sock, 0.4f, { { x + 0.5f * (x > 0 ? 1.0f : -1.0f) + 1.0f * phase, 1.6f }, { x + (x > 0 ? 1.0f : -1.0f) + 1.9f * phase, 2.6f - lift } });
			}
			// head
			const float hy = -0.9f + bob;
			f.Shape(shade, { { 1.3f, hy - 0.5f }, { 1.2f, hy - 2.1f }, { 2.2f, hy - 0.8f } });
			f.Shape(fur, { { 0.9f, hy }, { 1.8f, hy - 1.0f }, { 2.8f, hy - 0.7f }, { 4.1f, hy + 0.35f }, { 2.6f, hy + 0.8f }, { 1.5f, hy + 0.9f } });
			f.Shape(white, { { 2.2f, hy + 0.35f }, { 4.1f, hy + 0.35f }, { 2.6f, hy + 0.8f } }, 0.1f);
			f.Shape(fur, { { 1.9f, hy - 0.8f }, { 2.3f, hy - 2.3f }, { 2.9f, hy - 0.6f } });
			f.Dot(kInk, 2.7f, hy - 0.15f, 0.22f);
			f.Dot(kInk, 4.1f, hy + 0.3f, 0.26f);
		}
	}

	// a_at is the point on the road; a_dx, a_dy the direction of travel on screen.
	template <class Canvas>
	void Traveller(Canvas& c, int a_icon, Pt a_at, float a_dx, float a_dy, float u, float a_time)
	{
		if (a_icon > kArrow && a_icon < kIcons) {
			// Figures stay upright and turn to face left or right.
			const float                face = a_dx < 0.0f ? -1.0f : 1.0f;
			const Detail::Figure<Canvas> figure{ c, { a_at.x, a_at.y - u * 1.6f }, u * 1.05f, face };
			if (a_icon == kGoblin) Detail::Goblin(figure, a_time);
			else if (a_icon == kWolf) Detail::Wolf(figure, a_time);
			else Detail::Fox(figure, a_time);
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
