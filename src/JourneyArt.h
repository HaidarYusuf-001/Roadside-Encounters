#pragma once

// The vector art of the map journey: the road markings and the little traveller. All of it is original and
// drawn with straight lines, so it needs no files. Canvas has the usual movie-clip verbs: Style, NoStyle,
// Move, Line, Fill and EndFill. No engine types here.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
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
		kIcons,
		kCarriage = kIcons  // not a choice: shown on hired carriage trips
	};

	constexpr std::uint32_t kInk = 0x1A140C;
	constexpr std::uint32_t kGold = 0xF2D37A;
	constexpr std::uint32_t kIvory = 0xF0EDE4;  // the white of the map's own player marker
	constexpr std::uint32_t kGrey = 0xA8A59E;
	constexpr std::uint32_t kDark = 0x4A4843;
	constexpr std::uint32_t kLeather = 0x8A5A32;
	constexpr std::uint32_t kLeatherDark = 0x5A3A20;
	constexpr std::uint32_t kSkin = 0xE2B78C;
	constexpr std::uint32_t kHair = 0xB0682C;
	constexpr std::uint32_t kSteel = 0xC9CDD1;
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

		// An iron helm with a spectacle guard, after the old northern finds: a plain round cap, no horns.
		template <class Canvas>
		void Helm(Figure<Canvas> f, float t)
		{
			const float bob = 0.0f * t;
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

	namespace Detail
	{
		// A figure built in three dimensions, so that it can face any of eight ways. x is to its right, y ahead,
		// z up. It is seen from a little above; parts are painted from the farthest to the nearest.
		struct V
		{
			float x{ 0 }, y{ 0 }, z{ 0 };
		};

		template <class Canvas>
		struct Model
		{
			Canvas& c;
			Pt      at;  // where the feet are
			float   u;
			float   sine, cosine;  // of the heading: 0 away from the viewer, clockwise
			std::vector<std::pair<float, std::function<void()>>> parts;

			float Away(const V& p) const { return -p.x * sine + p.y * cosine; }
			float Near(const V& p) const { return -Away(p) * 0.87f + p.z * 0.5f; }
			Pt    P(const V& p) const { return { at.x + (p.x * cosine + p.y * sine) * u, at.y - (p.z * 0.87f + Away(p) * 0.5f) * u }; }

			void Path(const std::vector<V>& a_points, bool a_close) const
			{
				for (std::size_t i = 0; i < a_points.size(); ++i) {
					const auto q = P(a_points[i]);
					if (i == 0) c.Move(q.x, q.y);
					else c.Line(q.x, q.y);
				}
				if (a_close && !a_points.empty()) {
					const auto q = P(a_points.front());
					c.Line(q.x, q.y);
				}
			}
			// A thick coloured stroke with a dark edge.
			void Stroke(std::uint32_t a_color, float a_width, const std::vector<V>& a_points) const
			{
				for (const auto& [color, width] : { std::pair{ kInk, a_width + 0.32f }, std::pair{ a_color, a_width } }) {
					c.Style(u * width, color, 100.0f);
					Path(a_points, false);
				}
			}
			void Fill(std::uint32_t a_color, const std::vector<V>& a_points, float a_edge = 0.18f) const
			{
				c.Style(u * a_edge, kInk, 100.0f);
				c.Fill(a_color, 100.0f);
				Path(a_points, true);
				c.EndFill();
			}
			void Disc(std::uint32_t a_color, const V& a_centre, float a_radius, float a_edge = 0.18f) const
			{
				c.Style(u * a_edge, kInk, 100.0f);
				c.Fill(a_color, 100.0f);
				Circle(c, P(a_centre), u * a_radius, 12);
				c.EndFill();
			}

			static float Depth(const Model& a_model, const std::vector<V>& a_points)
			{
				float sum = 0.0f;
				for (const auto& p : a_points) sum += a_model.Near(p);
				return a_points.empty() ? 0.0f : sum / static_cast<float>(a_points.size());
			}
			void Add(float a_depth, std::function<void()> a_draw) { parts.emplace_back(a_depth, std::move(a_draw)); }
			void Tube(std::uint32_t a_color, float a_width, std::vector<V> a_points, float a_bias = 0.0f)
			{
				const float depth = Depth(*this, a_points) + a_bias;
				Add(depth, [this, a_color, a_width, points = std::move(a_points)] { Stroke(a_color, a_width, points); });
			}
			void Panel(std::uint32_t a_color, std::vector<V> a_points, float a_bias = 0.0f)
			{
				const float depth = Depth(*this, a_points) + a_bias;
				Add(depth, [this, a_color, points = std::move(a_points)] { Fill(a_color, points); });
			}
			void Ball(std::uint32_t a_color, const V& a_centre, float a_radius, float a_bias = 0.0f)
			{
				Add(Near(a_centre) + a_bias, [this, a_color, a_centre, a_radius] { Disc(a_color, a_centre, a_radius); });
			}
			void Paint()
			{
				std::stable_sort(parts.begin(), parts.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
				for (const auto& [depth, draw] : parts) draw();
				parts.clear();
			}
		};

		// A flat ring on the ground.
		inline std::vector<V> Ring(float rx, float ry, float z, int a_sides = 18)
		{
			std::vector<V> out;
			for (int i = 0; i < a_sides; ++i) {
				const float a = kTau * static_cast<float>(i) / static_cast<float>(a_sides);
				out.push_back({ rx * std::cos(a), ry * std::sin(a), z });
			}
			return out;
		}

		// A northern warrior as a standing figurine: axe in the right hand, round shield on the left arm.
		template <class Canvas>
		void Viking(Model<Canvas>& m)
		{
			// the stand: a disc with a visible edge
			m.Fill(kDark, Ring(2.3f, 2.3f, -0.45f), 0.2f);
			m.Fill(kGrey, Ring(2.3f, 2.3f, 0.0f), 0.2f);
			for (const float side : { -1.0f, 1.0f }) {
				m.Tube(kLeatherDark, 0.8f, { { side * 0.5f, 0.0f, 2.4f }, { side * 0.65f, 0.0f, 1.0f } });
				m.Tube(kLeather, 0.95f, { { side * 0.65f, 0.0f, 0.95f }, { side * 0.68f, 0.05f, 0.35f }, { side * 0.7f, 0.5f, 0.25f } });
				m.Tube(kIvory, 0.3f, { { side * 0.3f, 0.0f, 1.15f }, { side * 1.0f, 0.0f, 1.15f } }, 0.2f);
			}
			m.Tube(kLeatherDark, 1.9f, { { 0.0f, 0.0f, 2.45f }, { 0.0f, 0.0f, 2.75f } });
			m.Tube(kLeather, 2.0f, { { 0.0f, 0.0f, 3.0f }, { 0.0f, 0.0f, 3.9f } }, 0.05f);
			// the belt: only the half that can be seen
			{
				std::vector<V> front;
				for (const auto& p : Ring(1.02f, 0.95f, 2.75f, 24)) {
					if (m.Away(p) <= 0.2f) front.push_back(p);
				}
				std::sort(front.begin(), front.end(), [&](const V& a, const V& b) { return m.P(a).x < m.P(b).x; });
				m.Add(m.Near({ 0.0f, 0.0f, 3.2f }) + 0.2f, [&m, front] { m.Stroke(kInk, 0.3f, front); });
			}
			m.Ball(kSteel, { 0.0f, 1.05f, 2.75f }, 0.28f, 0.3f);
			m.Tube(kLeatherDark, 0.24f, { { -0.75f, 0.9f, 3.9f }, { 0.65f, 0.95f, 2.95f } }, 0.1f);
			m.Tube(kGrey, 0.6f, { { -1.15f, 0.0f, 4.05f }, { -0.6f, 0.65f, 4.15f }, { 0.6f, 0.65f, 4.15f }, { 1.15f, 0.0f, 4.05f },
				{ 0.6f, -0.65f, 4.15f }, { -0.6f, -0.65f, 4.15f }, { -1.15f, 0.0f, 4.05f } }, 0.45f);
			// the axe arm
			m.Tube(kSkin, 0.55f, { { 1.15f, 0.0f, 3.95f }, { 1.8f, 0.1f, 3.15f }, { 1.95f, 0.6f, 2.9f } }, 0.1f);
			m.Tube(kLeather, 0.65f, { { 1.83f, 0.2f, 3.08f }, { 1.93f, 0.5f, 2.94f } }, 0.15f);
			m.Tube(kLeatherDark, 0.28f, { { 1.98f, 0.65f, 1.3f }, { 1.98f, 0.65f, 5.5f } }, 0.2f);
			m.Panel(kSteel, { { 2.0f, 0.68f, 5.45f }, { 2.6f, 1.28f, 5.9f }, { 3.0f, 1.68f, 5.15f }, { 2.9f, 1.58f, 4.4f }, { 2.0f, 0.68f, 4.75f } }, 0.3f);
			m.Ball(kSkin, { 1.98f, 0.65f, 2.9f }, 0.34f, 0.35f);
			// the shield arm
			m.Tube(kSkin, 0.55f, { { -1.15f, 0.0f, 3.95f }, { -1.7f, 0.2f, 3.1f }, { -1.75f, 0.5f, 3.0f } });
			{
				const V    centre{ -1.85f, 0.55f, 2.95f };
				const auto disc = [centre](float r) {
					std::vector<V> out;
					for (int i = 0; i < 16; ++i) {
						const float a = kTau * static_cast<float>(i) / 16.0f;
						out.push_back({ centre.x + 0.75f * r * std::cos(a), centre.y + 0.66f * r * std::cos(a), centre.z + r * std::sin(a) });
					}
					return out;
				};
				const bool front = m.Away({ -0.66f, 0.75f, 0.0f }) < 0.0f;
				m.Add(m.Near(centre) + (front ? 0.6f : -0.1f), [&m, centre, disc, front] {
					m.Fill(kSteel, disc(1.4f), 0.22f);
					m.Fill(front ? kLeather : kLeatherDark, disc(1.12f), 0.12f);
					if (front) {
						for (const float x : { -0.5f, 0.5f }) {
							m.Stroke(kLeatherDark, 0.05f, { { centre.x + 0.75f * x, centre.y + 0.66f * x, centre.z - 0.85f },
								{ centre.x + 0.75f * x, centre.y + 0.66f * x, centre.z + 0.85f } });
						}
						m.Disc(kSteel, centre, 0.42f);
					}
				});
			}
			// head, beard and a plain round helmet with a nose guard
			const V head{ 0.0f, 0.0f, 5.05f };
			m.Add(m.Near(head) + 0.9f, [&m, head] {
				const auto seen = [&](const V& p) { return m.Away(p) < 0.1f; };
				const std::vector<V> beard{ { -0.62f, 0.55f, 4.95f }, { 0.0f, 0.85f, 4.85f }, { 0.62f, 0.55f, 4.95f }, { 0.42f, 0.75f, 4.3f },
					{ 0.0f, 0.85f, 3.75f }, { -0.42f, 0.75f, 4.3f } };
				const bool back = !seen({ 0.0f, 0.8f, 0.0f }) && m.Away({ 0.0f, 1.0f, 0.0f }) > 0.3f;
				if (back) m.Fill(kHair, beard, 0.14f);
				m.Disc(kSkin, head, 0.78f);
				if (back) {
					m.Disc(kHair, { 0.0f, 0.0f, 4.95f }, 0.66f, 0.1f);
				} else {
					for (const float side : { -1.0f, 1.0f }) {
						if (const V eye{ side * 0.3f, 0.72f, 5.15f }; seen(eye)) m.Disc(kInk, eye, 0.11f, 0.0f);
					}
					m.Fill(kHair, beard, 0.14f);
				}
				const Pt    top = m.P({ 0.0f, 0.0f, 5.35f });
				const float r = m.u * 0.9f;
				m.c.Style(m.u * 0.18f, kInk, 100.0f);
				m.c.Fill(kSteel, 100.0f);
				m.c.Move(top.x - r, top.y);
				for (int i = 0; i <= 10; ++i) {
					const float a = kTau * 0.5f + kTau * 0.5f * static_cast<float>(i) / 10.0f;
					m.c.Line(top.x + r * std::cos(a), top.y + r * 1.05f * std::sin(a));
				}
				m.c.Line(top.x - r, top.y);
				m.c.EndFill();
				m.c.Style(m.u * 0.22f, kDark, 100.0f);
				m.c.Move(top.x - r, top.y);
				m.c.Line(top.x + r, top.y);
				if (seen({ 0.0f, 0.85f, 0.0f })) m.Stroke(kSteel, 0.18f, { { 0.0f, 0.82f, 5.4f }, { 0.0f, 0.86f, 4.95f } });
			});
			m.Paint();
		}

		// A hired carriage: horse, cart and driver. a_stride below zero stands still; otherwise the horse trots
		// and the wheels turn.
		template <class Canvas>
		void Carriage(Model<Canvas>& m, float a_stride)
		{
			const bool  moving = a_stride >= 0.0f;
			const float bob = moving ? 0.14f * std::fabs(std::sin(a_stride)) : 0.0f;
			m.Fill(kDark, Ring(1.9f, 4.9f, 0.0f), 0.0f);
			// the bed: floor and four sides
			constexpr float kW = 1.25f, kBack = -4.3f, kFront = -0.5f, kLow = 1.5f, kHigh = 2.6f;
			m.Panel(kLeatherDark, { { -kW, kBack, kLow }, { kW, kBack, kLow }, { kW, kFront, kLow }, { -kW, kFront, kLow } }, -1.0f);
			for (const float side : { -1.0f, 1.0f }) {
				const std::vector<V> wall{ { side * kW, kBack - 0.3f, kHigh }, { side * kW, kFront + 0.2f, kHigh }, { side * kW, kFront, kLow },
					{ side * kW, kBack, kLow } };
				const float depth = Model<Canvas>::Depth(m, wall);
				m.Add(depth, [&m, wall, side] {
					m.Fill(kLeather, wall);
					m.Stroke(kLeatherDark, 0.06f, { { side * kW, -4.3f, 2.05f }, { side * kW, -0.45f, 2.05f } });
				});
			}
			m.Panel(kLeather, { { -kW, kFront + 0.1f, kHigh }, { kW, kFront + 0.1f, kHigh }, { kW, kFront, kLow }, { -kW, kFront, kLow } });
			m.Panel(kLeather, { { -kW, kBack - 0.2f, kHigh }, { kW, kBack - 0.2f, kHigh }, { kW, kBack, kLow }, { -kW, kBack, kLow } });
			// wheels
			for (const float side : { -1.0f, 1.0f }) {
				const V     hub{ side * 1.6f, -2.6f, 1.25f };
				const float turn = moving ? a_stride * 0.55f : 0.2f;
				m.Add(m.Near(hub) + 0.3f, [&m, hub, turn] {
					std::vector<V> rim;
					for (int i = 0; i <= 20; ++i) {
						const float a = kTau * static_cast<float>(i) / 20.0f;
						rim.push_back({ hub.x, hub.y + 1.25f * std::cos(a), hub.z + 1.25f * std::sin(a) });
					}
					m.Stroke(kLeatherDark, 0.3f, rim);
					for (int i = 0; i < 4; ++i) {
						const float a = turn + kTau * static_cast<float>(i) / 8.0f;
						const float dy = 1.2f * std::cos(a), dz = 1.2f * std::sin(a);
						m.Stroke(kLeather, 0.12f, { { hub.x, hub.y - dy, hub.z - dz }, { hub.x, hub.y + dy, hub.z + dz } });
					}
					m.Disc(kSteel, hub, 0.28f);
				});
			}
			// shafts and reins
			for (const float side : { -1.0f, 1.0f }) m.Tube(kLeatherDark, 0.22f, { { side * 0.8f, -0.5f, 1.7f }, { side * 0.85f, 2.7f, 2.2f + bob } });
			m.Add(m.Near({ 0.0f, 2.0f, 3.2f }), [&m, bob] {
				m.c.Style(m.u * 0.09f, kInk, 100.0f);
				m.Path({ { -0.3f, -0.4f, 3.3f }, { -0.3f, 4.6f, 3.65f + bob } }, false);
				m.Path({ { 0.3f, -0.4f, 3.3f }, { 0.3f, 4.6f, 3.65f + bob } }, false);
			});
			// the driver
			for (const float side : { -1.0f, 1.0f }) {
				m.Tube(kDark, 0.55f, { { side * 0.35f, -1.3f, 2.55f }, { side * 0.4f, -0.45f, 2.6f }, { side * 0.4f, -0.3f, 1.9f } });
				m.Tube(kGrey, 0.4f, { { side * 0.6f, -1.15f, 3.75f }, { side * 0.65f, -0.75f, 3.1f }, { side * 0.3f, -0.4f, 3.3f } }, 0.15f);
			}
			m.Tube(kGrey, 1.15f, { { 0.0f, -1.25f, 2.8f }, { 0.0f, -1.15f, 3.65f } }, 0.1f);
			const V head{ 0.0f, -1.05f, 4.4f };
			m.Add(m.Near(head) + 0.4f, [&m, head] {
				m.Disc(kSkin, head, 0.52f);
				auto brim = Ring(0.82f, 0.82f, 4.72f, 14);
				for (auto& p : brim) p.y += head.y;
				m.Fill(kLeatherDark, brim, 0.14f);
				m.Disc(kLeatherDark, { 0.0f, -1.05f, 4.98f }, 0.4f, 0.14f);
			});
			// the horse
			const float legs[4][3]{ { -0.55f, 3.35f, 0.0f }, { 0.55f, 3.35f, kTau * 0.5f }, { -0.55f, 1.55f, kTau * 0.5f }, { 0.55f, 1.55f, 0.0f } };
			for (const auto& leg : legs) {
				const float swing = moving ? 0.6f * std::sin(a_stride + leg[2]) : 0.0f;
				const float lift = moving ? 0.55f * std::max(0.0f, std::cos(a_stride + leg[2])) : 0.0f;
				const V     hip{ leg[0], leg[1], 2.1f + bob }, knee{ leg[0], leg[1] + swing * 0.4f + lift * 0.35f, 1.15f + lift * 0.4f },
					foot{ leg[0], leg[1] + swing, 0.15f + lift };
				m.Tube(kLeather, 0.46f, { hip, knee, foot });
				m.Tube(kInk, 0.3f, { foot, { foot.x, foot.y + 0.18f, foot.z } }, 0.05f);
			}
			m.Tube(kHair, 0.5f, { { 0.0f, 1.25f, 2.7f + bob }, { 0.0f, 0.75f, 2.25f + bob }, { 0.0f, 0.65f, 1.35f } });
			m.Tube(kLeather, 1.55f, { { 0.0f, 1.65f, 2.4f + bob }, { 0.0f, 3.2f, 2.45f + bob } }, 0.2f);
			m.Tube(kLeather, 0.85f, { { 0.0f, 3.35f, 2.75f + bob }, { 0.0f, 4.1f, 3.9f + bob } }, 0.25f);
			m.Tube(kHair, 0.3f, { { 0.0f, 2.95f, 3.2f + bob }, { 0.0f, 3.75f, 4.2f + bob } }, 0.4f);
			m.Tube(kLeather, 0.66f, { { 0.0f, 4.05f, 4.05f + bob }, { 0.0f, 4.95f, 3.45f + bob } }, 0.45f);
			for (const float side : { -1.0f, 1.0f }) m.Tube(kLeather, 0.18f, { { side * 0.22f, 4.05f, 4.3f + bob }, { side * 0.3f, 3.95f, 4.75f + bob } }, 0.5f);
			m.Paint();
		}
	}

	namespace Detail
	{
		// Pieces seen from straight above, turned to the way of travel and centred on the point, so they read
		// as part of the map: nothing stands up from it.
		template <class Canvas>
		struct Flat
		{
			Canvas& c;
			Pt      at;
			float   u, fx, fy;  // unit, and the way forward on screen

			Pt P(float a_right, float a_ahead) const
			{
				return { at.x + u * (-fy * a_right + fx * a_ahead), at.y + u * (fx * a_right + fy * a_ahead) };
			}
			void Path(const std::vector<std::pair<float, float>>& a_points, bool a_close) const
			{
				const auto first = P(a_points.front().first, a_points.front().second);
				c.Move(first.x, first.y);
				for (const auto& [r, a] : a_points) {
					const auto p = P(r, a);
					c.Line(p.x, p.y);
				}
				if (a_close) c.Line(first.x, first.y);
			}
			void Shape(std::uint32_t a_color, const std::vector<std::pair<float, float>>& a_points, float a_line = 0.18f) const
			{
				c.Style(u * a_line, kInk, 100.0f);
				c.Fill(a_color, 100.0f);
				Path(a_points, true);
				c.EndFill();
			}
			void Oval(std::uint32_t a_color, float a_right, float a_ahead, float a_wide, float a_long, float a_line = 0.18f) const
			{
				std::vector<std::pair<float, float>> points;
				for (int i = 0; i < 14; ++i) {
					const float a = kTau * static_cast<float>(i) / 14.0f;
					points.emplace_back(a_right + a_wide * std::cos(a), a_ahead + a_long * std::sin(a));
				}
				Shape(a_color, points, a_line);
			}
			void Stroke(std::uint32_t a_color, float a_width, const std::vector<std::pair<float, float>>& a_points) const
			{
				c.Style(u * a_width, a_color, 100.0f);
				Path(a_points, false);
			}
		};

		template <class Canvas>
		void FlatViking(const Flat<Canvas>& f)
		{
			// the pointer ahead, then the man from above: cloak, shield on the left, axe on the right, helm
			f.Shape(kGold, { { 0.0f, 3.9f }, { 0.85f, 2.75f }, { -0.85f, 2.75f } });
			f.Oval(kIvory, 0.0f, 0.0f, 2.6f, 2.6f, 0.28f);
			f.Oval(kLeather, 0.0f, -0.15f, 1.9f, 1.25f);
			f.Stroke(kLeatherDark, 0.42f, { { 1.55f, -0.6f }, { 1.6f, 1.85f } });
			f.Shape(kSteel, { { 1.6f, 1.85f }, { 2.35f, 2.05f }, { 2.45f, 1.05f }, { 1.6f, 1.25f } });
			f.Oval(kLeatherDark, -1.55f, 0.55f, 0.85f, 0.85f, 0.24f);
			f.Oval(kSteel, -1.55f, 0.55f, 0.28f, 0.28f);
			for (const float side : { -1.0f, 1.0f }) {
				f.Shape(kGold, { { side * 0.6f, 0.35f }, { side * 1.3f, 0.75f }, { side * 1.25f, 1.6f }, { side * 0.95f, 0.95f }, { side * 0.55f, 0.75f } }, 0.12f);
			}
			f.Oval(kSteel, 0.0f, 0.2f, 0.82f, 0.9f);
			f.Stroke(kDark, 0.16f, { { 0.0f, -0.65f }, { 0.0f, 1.05f } });
		}

		// Horse, cart and driver from above. a_stride below zero stands still.
		template <class Canvas>
		void FlatCarriage(const Flat<Canvas>& f, float a_stride)
		{
			const bool moving = a_stride >= 0.0f;
			const float phase[4]{ 0.0f, kTau * 0.5f, kTau * 0.5f, 0.0f };
			const float legs[4][2]{ { -0.55f, 3.4f }, { 0.55f, 3.4f }, { -0.55f, 1.7f }, { 0.55f, 1.7f } };
			for (int i = 0; i < 4; ++i) {
				const float swing = moving ? 0.6f * std::sin(a_stride + phase[i]) : 0.0f;
				f.Stroke(kInk, 0.34f, { { legs[i][0] * 0.6f, legs[i][1] }, { legs[i][0] * 2.1f, legs[i][1] + swing } });
			}
			for (const float side : { -1.0f, 1.0f }) f.Stroke(kLeatherDark, 0.22f, { { side * 0.85f, -0.3f }, { side * 0.85f, 2.9f } });
			f.Stroke(kHair, 0.3f, { { 0.0f, 1.4f }, { 0.0f, 0.7f } });
			f.Oval(kLeather, 0.0f, 2.55f, 0.72f, 1.35f);
			f.Oval(kLeather, 0.0f, 4.15f, 0.36f, 0.8f);
			for (const float side : { -1.0f, 1.0f }) f.Shape(kLeather, { { side * 0.15f, 4.1f }, { side * 0.55f, 3.9f }, { side * 0.4f, 4.4f } }, 0.1f);
			f.Stroke(kHair, 0.26f, { { 0.0f, 2.9f }, { 0.0f, 4.3f } });
			// wheels, their rims turning
			for (const float side : { -1.0f, 1.0f }) {
				f.Shape(kLeatherDark, { { side * 1.45f, -3.9f }, { side * 1.95f, -3.9f }, { side * 1.95f, -1.4f }, { side * 1.45f, -1.4f } });
				const float turn = moving ? std::fmod(a_stride * 0.25f, 1.0f) : 0.3f;
				for (int i = 0; i < 3; ++i) {
					const float at = -3.9f + 2.5f * (static_cast<float>(i) + turn) / 3.0f;
					f.Stroke(kLeather, 0.12f, { { side * 1.45f, at }, { side * 1.95f, at } });
				}
			}
			f.Shape(kLeather, { { -1.35f, -4.5f }, { 1.35f, -4.5f }, { 1.35f, -0.4f }, { -1.35f, -0.4f } }, 0.24f);
			for (const float r : { -0.65f, 0.0f, 0.65f }) f.Stroke(kLeatherDark, 0.1f, { { r, -4.4f }, { r, -1.9f } });
			// the driver on the front bench, reins to the horse
			for (const float side : { -1.0f, 1.0f }) f.Stroke(kInk, 0.09f, { { side * 0.3f, -0.5f }, { side * 0.25f, 3.9f } });
			f.Oval(kGrey, 0.0f, -1.15f, 0.95f, 0.55f);
			f.Oval(kLeatherDark, 0.0f, -1.05f, 0.7f, 0.7f);
			f.Oval(kLeather, 0.0f, -1.05f, 0.36f, 0.36f);
		}

		// A round token with a helm on it, upright like the map's own icons.
		template <class Canvas>
		void FlatHelm(const Flat<Canvas>& f)
		{
			f.Oval(kIvory, 0.0f, 0.0f, 2.5f, 2.5f, 0.28f);
			std::vector<std::pair<float, float>> dome;
			for (int i = 0; i <= 10; ++i) {
				const float a = kTau * 0.5f * static_cast<float>(i) / 10.0f;
				dome.emplace_back(-1.25f * std::cos(a), -0.35f + 1.55f * std::sin(a));
			}
			f.Shape(kSteel, dome);
			f.Shape(kDark, { { -1.4f, -0.3f }, { 1.4f, -0.3f }, { 1.4f, -0.75f }, { -1.4f, -0.75f } });
			f.Stroke(kDark, 0.4f, { { 0.0f, -0.7f }, { 0.0f, -1.6f } });
			f.Stroke(kInk, 0.16f, { { 0.0f, -0.3f }, { 0.0f, 1.2f } });
		}
	}

	// The traveller lying flat on the map. a_dx, a_dy is the direction of travel on screen.
	template <class Canvas>
	void FlatTraveller(Canvas& c, int a_icon, Pt a_at, float a_dx, float a_dy, float u, float a_stride)
	{
		float fx = a_dx, fy = a_dy;
		if (const float length = std::hypot(fx, fy); length > 0.01f) {
			fx /= length;
			fy /= length;
		} else {
			fx = 0.0f;
			fy = -1.0f;
		}
		if (a_icon == kCarriage) Detail::FlatCarriage(Detail::Flat<Canvas>{ c, a_at, u * 1.05f, fx, fy }, a_stride);
		else if (a_icon == kAdventurer) Detail::FlatViking(Detail::Flat<Canvas>{ c, a_at, u * 1.1f, fx, fy });
		else Detail::FlatHelm(Detail::Flat<Canvas>{ c, a_at, u * 1.1f, 0.0f, -1.0f });
	}

	// a_at is the point on the road; a_dx, a_dy the direction of travel on screen, used by the arrow. a_octant
	// is the way a figure faces: 0 up the screen, then clockwise in eighths. a_stride drives the carriage's
	// walk and is negative while it stands.
	template <class Canvas>
	void Traveller(Canvas& c, int a_icon, Pt a_at, float a_dx, float a_dy, int a_octant, float u, float a_stride)
	{
		if (a_icon == kAdventurer || a_icon == kCarriage) {
			const float             heading = kTau * static_cast<float>(a_octant) / 8.0f;
			Detail::Model<Canvas> model{ c, a_at, a_icon == kAdventurer ? u * 1.15f : u * 1.05f, std::sin(heading), std::cos(heading), {} };
			if (a_icon == kAdventurer) Detail::Viking(model);
			else Detail::Carriage(model, a_stride);
			return;
		}
		if (a_icon == kHelm) {
			Detail::Helm(Detail::Figure<Canvas>{ c, { a_at.x, a_at.y - u * 3.0f }, u, 1.0f }, 0.0f);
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
