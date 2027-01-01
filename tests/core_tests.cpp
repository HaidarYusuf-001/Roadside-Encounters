// Offline tests for the pure road core. Builds synthetic ESM/ESP/ESL files and runs the real parser.
//   g++ -std=c++23 -O2 -I../src core_tests.cpp ../src/{PluginIndex,RoadDatabase,RoadRouter}.cpp -lz -o core_tests
#include "FlatSheet.h"
#include "IniFile.h"
#include "PackRules.h"
#include "Theme.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <zlib.h>

#include "RoadDatabase.h"
#include "Planner.h"
#include "RoadRouter.h"

using Bytes = std::vector<std::uint8_t>;
namespace fs = std::filesystem;

static int g_failures = 0;
#define CHECK(x)                                                          \
	do {                                                                  \
		if (!(x)) {                                                       \
			std::printf("FAIL line %d: %s\n", __LINE__, #x);              \
			++g_failures;                                                 \
		}                                                                 \
	} while (0)

// ---------------------------------------------------------------- byte builders
template <class T>
void Put(Bytes& b, T v)
{
	const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
	b.insert(b.end(), p, p + sizeof(v));
}
void Append(Bytes& b, const Bytes& a) { b.insert(b.end(), a.begin(), a.end()); }
void Tag(Bytes& b, const char* t) { b.insert(b.end(), t, t + 4); }

Bytes Sub(const char* tag, const Bytes& data)
{
	Bytes b;
	if (data.size() > 0xFFFF) {
		Tag(b, "XXXX");
		Put<std::uint16_t>(b, 4);
		Put<std::uint32_t>(b, static_cast<std::uint32_t>(data.size()));
		Tag(b, tag);
		Put<std::uint16_t>(b, 0);
	} else {
		Tag(b, tag);
		Put<std::uint16_t>(b, static_cast<std::uint16_t>(data.size()));
	}
	Append(b, data);
	return b;
}
Bytes Z(const std::string& s)
{
	Bytes b(s.begin(), s.end());
	b.push_back(0);
	return b;
}
Bytes U32v(std::uint32_t v)
{
	Bytes b;
	Put(b, v);
	return b;
}

Bytes Record(const char* type, std::uint32_t id, const Bytes& body, std::uint32_t flags = 0, bool compressed = false)
{
	Bytes payload = body;
	if (compressed) {
		uLongf size = compressBound(static_cast<uLong>(body.size()));
		Bytes  packed(size);
		compress2(packed.data(), &size, body.data(), static_cast<uLong>(body.size()), 6);
		packed.resize(size);
		payload.clear();
		Put<std::uint32_t>(payload, static_cast<std::uint32_t>(body.size()));
		Append(payload, packed);
		flags |= 0x00040000u;
	}
	Bytes b;
	Tag(b, type);
	Put<std::uint32_t>(b, static_cast<std::uint32_t>(payload.size()));
	Put(b, flags);
	Put(b, id);
	Put<std::uint32_t>(b, 0);
	Put<std::uint32_t>(b, 44);
	Append(b, payload);
	return b;
}
Bytes Group(std::uint32_t label, std::uint32_t type, const Bytes& body)
{
	Bytes b;
	Tag(b, "GRUP");
	Put<std::uint32_t>(b, static_cast<std::uint32_t>(body.size() + 24));
	Put(b, label);
	Put(b, type);
	Put<std::uint32_t>(b, 0);
	Put<std::uint32_t>(b, 0);
	Append(b, body);
	return b;
}
std::uint32_t Label(const char* t)
{
	std::uint32_t v;
	std::memcpy(&v, t, 4);
	return v;
}
void WritePlugin(const fs::path& path, const std::vector<std::string>& masters, const Bytes& groups, std::uint32_t flags = 0)
{
	Bytes header;
	Append(header, Sub("HEDR", Bytes(12, 0)));
	for (const auto& m : masters) {
		Append(header, Sub("MAST", Z(m)));
		Append(header, Sub("DATA", Bytes(8, 0)));
	}
	Bytes file = Record("TES4", 0, header, flags);
	Append(file, groups);
	std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
}

// ---------------------------------------------------------------- record builders
// Flat (or constant-height) landscape with a grass base and an optional east-west road strip.
Bytes Land(float height, std::uint32_t grass, std::uint32_t road)
{
	Bytes body;
	Bytes vhgt;
	Put<float>(vhgt, height / 8.0f);
	vhgt.resize(4 + 33 * 33 + 3, 0);
	Append(body, Sub("VHGT", vhgt));
	for (int q = 0; q < 4; ++q) {
		Bytes b = U32v(grass);
		b.push_back(static_cast<std::uint8_t>(q));
		b.push_back(0);
		Put<std::int16_t>(b, -1);
		Append(body, Sub("BTXT", b));
	}
	if (road) {
		// Road along world y = cell middle (vertex row 32/2 = 16): top row of quadrants 0/1.
		for (int q = 0; q < 2; ++q) {
			Bytes a = U32v(road);
			a.push_back(static_cast<std::uint8_t>(q));
			a.push_back(0);
			Put<std::int16_t>(a, 0);
			Append(body, Sub("ATXT", a));
			Bytes v;
			for (int row = 14; row <= 16; ++row) {
				for (int x = 0; x < 17; ++x) {
					Put<std::uint16_t>(v, static_cast<std::uint16_t>(row * 17 + x));
					Put<std::uint16_t>(v, 0);
					Put<float>(v, 0.9f);
				}
			}
			Append(body, Sub("VTXT", v));
		}
	}
	return body;
}

struct Tri
{
	float         x0, y0, x1, y1;
	std::uint16_t flags;
};
// Navmesh made of axis-aligned rectangles (two triangles each).
Bytes Navm(std::uint32_t world, float z, const std::vector<Tri>& rects)
{
	Bytes n;
	Put<std::uint32_t>(n, 12);
	Put<std::uint32_t>(n, 0xA5E9A03C);
	Put<std::uint32_t>(n, world);
	Put<std::uint32_t>(n, 0);
	Put<std::uint32_t>(n, static_cast<std::uint32_t>(rects.size() * 4));
	for (const auto& r : rects) {
		for (const auto [x, y] : { std::pair{ r.x0, r.y0 }, std::pair{ r.x1, r.y0 }, std::pair{ r.x1, r.y1 }, std::pair{ r.x0, r.y1 } }) {
			Put<float>(n, x);
			Put<float>(n, y);
			Put<float>(n, z);
		}
	}
	Put<std::uint32_t>(n, static_cast<std::uint32_t>(rects.size() * 2));
	std::uint16_t base = 0;
	for (const auto& r : rects) {
		for (const auto [a, b, c] : { std::tuple{ 0, 1, 2 }, std::tuple{ 0, 2, 3 } }) {
			Put<std::uint16_t>(n, static_cast<std::uint16_t>(base + a));
			Put<std::uint16_t>(n, static_cast<std::uint16_t>(base + b));
			Put<std::uint16_t>(n, static_cast<std::uint16_t>(base + c));
			Put<std::int16_t>(n, -1);
			Put<std::int16_t>(n, -1);
			Put<std::int16_t>(n, -1);
			Put<std::uint16_t>(n, r.flags);
			Put<std::uint16_t>(n, 0);
		}
		base = static_cast<std::uint16_t>(base + 4);
	}
	return Sub("NVNM", n);
}
Bytes CellBody(int x, int y)
{
	Bytes xclc;
	Put<std::int32_t>(xclc, x);
	Put<std::int32_t>(xclc, y);
	Put<std::uint32_t>(xclc, 0);
	Bytes b = Sub("DATA", Bytes(2, 0));
	Append(b, Sub("XCLC", xclc));
	return b;
}
Bytes Achr(std::uint32_t base, float x, float y, float z)
{
	Bytes pos;
	for (float v : { x, y, z, 0.0f, 0.0f, 0.0f }) Put<float>(pos, v);
	Bytes b = Sub("NAME", U32v(base));
	Append(b, Sub("DATA", pos));
	return b;
}
Bytes ExteriorCell(std::uint32_t id, int x, int y, const Bytes& temporary)
{
	Bytes b = Record("CELL", id, CellBody(x, y));
	Append(b, Group(id, 6, Group(id, 9, temporary)));
	return b;
}
Bytes World(std::uint32_t id, const Bytes& cells, const Bytes& persistent = {})
{
	Bytes children = persistent;
	Append(children, Group(0, 4, Group(0, 5, cells)));
	Bytes top = Record("WRLD", id, Sub("EDID", Z("TestWorld")));
	Append(top, Group(id, 1, children));
	return Group(Label("WRLD"), 0, top);
}

constexpr float C = 4096.0f;

int main()
{
	const auto dir = fs::temp_directory_path() / "fta_core_tests";
	fs::remove_all(dir);
	fs::create_directories(dir);

	// Base.esm: cells x = 0..7, y = 0. Ground everywhere walkable except a rock block in cell 3 that
	// covers the road; the navmesh (and a preferred detour) goes around it to the north.
	Bytes txst = Record("TXST", 0x900, [] {
		Bytes b = Sub("EDID", Z("LandscapeRoad01"));
		Append(b, Sub("TX00", Z("landscape\\road01.dds")));
		return b;
	}());
	Bytes grassTxst = Record("TXST", 0x901, Sub("TX00", Z("landscape\\fieldgrass01.dds")));
	Bytes ltexBody = Sub("EDID", Z("LRoad01"));
	Append(ltexBody, Sub("TNAM", U32v(0x900)));
	Bytes grassBody = Sub("EDID", Z("LBroadleafGrass"));
	Append(grassBody, Sub("TNAM", U32v(0x901)));
	Bytes ltex = Record("LTEX", 0x800, ltexBody);
	Append(ltex, Record("LTEX", 0x801, grassBody));

	Bytes cells;
	for (int i = 0; i < 8; ++i) {
		const float left = i * C, right = (i + 1) * C;
		Bytes       temp = Record("LAND", 0x2000 + i, Land(1000.0f, 0x801, 0x800), 0, i % 2 == 0);
		std::vector<Tri> rects;
		if (i == 3) {
			// hole x in [left+1024, left+3072], y in [0, 2600]; preferred detour above it
			rects = { { left, 0, left + 1024, C, 0 }, { left + 3072, 0, right, C, 0 }, { left + 1024, 2600, left + 3072, C, 1u << 6 } };
		} else {
			rects = { { left, 0, right, C, 0 } };
		}
		Append(temp, Record("NAVM", 0x3000 + i, Navm(0x100, 1000.0f, rects), 0, i % 3 == 0));
		if (i == 5) Append(temp, Record("ACHR", 0x4000, Achr(0x5000, left + 500, 500, 1000)));
		if (i == 6) Append(temp, Record("ACHR", 0x4001, Achr(0x5001, left + 500, 500, 1000)));
		if (i == 6) Append(temp, Record("ACHR", 0x4002, Achr(0x5002, left + 600, 600, 1000), 0x200));  // corpse
		Append(cells, ExteriorCell(0x1000 + i, i, 0, temp));
	}
	Bytes groups = Group(Label("TXST"), 0, [&] {
		Bytes b = txst;
		Append(b, grassTxst);
		return b;
	}());
	Append(groups, Group(Label("LTEX"), 0, ltex));
	// An unrelated top group full of junk must be skipped without being parsed.
	Append(groups, Group(Label("WEAP"), 0, Record("WEAP", 0x777, Bytes(64, 0xEE))));
	Append(groups, World(0x100, cells));
	WritePlugin(dir / "Base.esm", {}, groups, 1);

	// Light.esl (master Base.esm): disables ACHR 4001, adds its own actor.
	Bytes lightTemp = Record("ACHR", 0x00004001, Achr(0x00005001, 6 * C + 500, 500, 1000), 0x800);
	Append(lightTemp, Record("ACHR", 0x01000801, Achr(0x01000802, 6 * C + 900, 700, 1000)));
	WritePlugin(dir / "Light.esl", { "base.esm" }, World(0x100, ExteriorCell(0x1006, 6, 0, lightTemp)), 0x200);

	// Patch.esp (masters Base.esm, Light.esl): repaints cell 7 without a road and deletes its navmesh road.
	Bytes patchTemp = Record("LAND", 0x2007, Land(1000.0f, 0x801, 0), 0, true);
	WritePlugin(dir / "Patch.esp", { "Base.esm", "Light.esl" }, World(0x100, ExteriorCell(0x1007, 7, 0, patchTemp)));
	std::ofstream(dir / "Broken.esp", std::ios::binary) << "not a plugin";

	std::vector<fta::PluginSource> plugins{ { "Base.esm", dir / "Base.esm", false }, { "Light.esl", dir / "Light.esl", true },
		{ "Patch.esp", dir / "Patch.esp", false }, { "Broken.esp", dir / "Broken.esp", false } };

	fta::BuildConfig   config;
	fta::BuildProgress progress;
	std::vector<std::string> warnings;
	const auto db = fta::BuildDatabase(plugins, config, progress, [&](bool w, const std::string& s) {
		if (w) warnings.push_back(s);
	});
	CHECK(db != nullptr);
	if (!db) return 1;
	CHECK(db->pluginFailures == 1);
	CHECK(warnings.size() == 1);
	CHECK(db->decodeFailures == 0);
	CHECK(db->landDecoded == 8);
	CHECK(db->navmeshDecoded == 8);
	CHECK(db->CellCount() == 8);

	const auto* world = db->FindWorld(fta::MakeKey(0, 0x100));
	CHECK(world != nullptr);
	if (!world) return 1;
	CHECK(world->editorID == "TestWorld");
	CHECK(world->roadSamples > 100);
	CHECK(world->textureRoadSamples > 100);
	CHECK(world->navRoadSamples > 50);

	// Road strip is at vertex rows 14..16 of the lower half => y in [1792, 2048].
	const auto at = [&](float x, float y) -> std::uint8_t {
		const int   cx = static_cast<int>(std::floor(x / C)), cy = static_cast<int>(std::floor(y / C));
		const auto* cell = world->Find(cx, cy);
		if (!cell) return 0;
		return cell->flags[static_cast<std::size_t>((static_cast<int>(y - cy * C) / 128) * 32 + static_cast<int>(x - cx * C) / 128)];
	};
	CHECK(fta::IsRoadSample(at(500, 1900)));
	CHECK(!fta::IsRoadSample(at(500, 3500)));                    // broadleaf grass is not a road
	CHECK(!fta::IsWalkSample(at(3 * C + 2048, 1900)));           // rock hole: painted road but no navmesh
	CHECK(!fta::IsRoadSample(at(3 * C + 2048, 1900)));
	CHECK(fta::IsRoadSample(at(3 * C + 2048, 3000)));            // preferred navmesh = road
	CHECK(!fta::IsRoadSample(at(7 * C + 500, 1900)));            // Patch.esp removed the paint

	// Route: end to end, must detour round the hole and stay mostly on the road.
	const auto route = fta::FindRoute(*world, { 200, 1900, 1000 }, { 8 * C - 200, 1900, 1000 });
	CHECK(route.has_value());
	if (route) {
		bool throughHole = false;
		for (const auto& p : route->points) {
			if (p.pos.x > 3 * C + 1100 && p.pos.x < 3 * C + 3000 && p.pos.y < 2500) throughHole = true;
		}
		CHECK(!throughHole);
		CHECK(route->length > 7.5f * C && route->length < 9.0f * C);
		CHECK(route->roadLength > 0.6f * route->length);
		// heading in the middle of a straight stretch is due east
		const auto index = fta::IndexAt(*route, C * 1.5f);
		CHECK(std::fabs(fta::HeadingAt(*route, index) - 1.5708f) < 0.15f);
	}


	// ---- planner -------------------------------------------------------------------------------
	{
		CHECK(fta::IsNightHour(23, 20, 6));
		CHECK(fta::IsNightHour(2, 20, 6));
		CHECK(fta::IsNightHour(26, 20, 6));
		CHECK(!fta::IsNightHour(12, 20, 6));
		CHECK(fta::IsNightHour(12, 10, 14));

		fta::ChanceInput in;
		in.longerTripsRiskier = false;
		CHECK(std::fabs(fta::ComputeChance(in) - 20.0f) < 0.01f);
		in.night = true;
		CHECK(std::fabs(fta::ComputeChance(in) - 35.0f) < 0.01f);
		in.followers = 2;
		in.followerBonus = 3;
		in.campBonus = 20;
		CHECK(std::fabs(fta::ComputeChance(in) - 61.0f) < 0.01f);
		in.chanceNight = 90;
		CHECK(fta::ComputeChance(in) == 100.0f);

		CHECK(route.has_value());
		std::mt19937 rng(7);
		for (int i = 0; i < 300 && route; ++i) {
			const auto ambush = fta::PickAmbush(*world, *route, 0.12f, 0.88f, {}, std::nullopt, rng);
			CHECK(ambush.has_value());
			if (!ambush) break;
			CHECK(fta::IsRoadSample(at(ambush->landing.x, ambush->landing.y)));
			CHECK(ambush->along >= route->length * 0.12f - 1 && ambush->along <= route->length * 0.88f + 1);
			const auto spots = fta::PickSpawnSpots(*world, *route, *ambush, 7, rng);
			CHECK(spots.size() == 7);
			for (std::size_t k = 0; k < spots.size(); ++k) {
				CHECK(fta::IsWalkSample(at(spots[k].x, spots[k].y)));  // never inside the rock
				CHECK(std::hypot(spots[k].x - ambush->landing.x, spots[k].y - ambush->landing.y) >= 139.0f);
				for (std::size_t m = k + 1; m < spots.size(); ++m) CHECK(std::hypot(spots[k].x - spots[m].x, spots[k].y - spots[m].y) >= 139.0f);
			}
		}
		if (route) {
			// a town covering the western half pushes the ambush east
			const std::vector<fta::Zone> town{ { 2 * C, 1900, 2 * C } };
			for (int i = 0; i < 100; ++i) {
				const auto a = fta::PickAmbush(*world, *route, 0.12f, 0.88f, town, std::nullopt, rng);
				CHECK(a && a->landing.x > 3.7f * C);
			}
			const auto camp = fta::PickAmbush(*world, *route, 0.12f, 0.88f, {}, route->length * 0.5f, rng);
			CHECK(camp && std::fabs(camp->along - route->length * 0.5f) < 600);
			CHECK(!fta::PickAmbush(*world, *route, 0.12f, 0.88f, { { 4 * C, 1900, 100 * C } }, std::nullopt, rng));
		}

		std::vector<fta::GroupCandidate> pool{ { 1, 0, 5.0f, { 100 } }, { 2, 0, 1.0f, { 100, 101 } }, { 3, 0, 1.0f, { 200 } }, { 4, 1, 2.0f, { 300 } } };
		for (int i = 0; i < 400; ++i) {
			const auto group = fta::ComposeGroup(pool, 5, rng);
			CHECK(group.size() == 5);
			bool bandit = false, other = false, wolf = false;
			for (auto id : group) {
				bandit |= id == 1 || id == 2;
				other |= id == 3;
				wolf |= id == 4;
			}
			CHECK(static_cast<int>(bandit) + static_cast<int>(other) + static_cast<int>(wolf) == 1);  // one side only
		}
		CHECK(fta::ComposeGroup({}, 3, rng).empty());
		CHECK(fta::ComposeGroup(pool, 0, rng).empty());
	}
	// Landing spot asked for inside the rock must come out on open road navmesh.
	fta::SpotRequest request;
	request.center = { 3 * C + 2048, 1900, 1000 };
	request.maxRadius = 2000;
	const auto spot = fta::FindSpot(*world, request);
	CHECK(spot.has_value());
	if (spot) {
		CHECK(fta::IsRoadSample(at(spot->x, spot->y)));
		CHECK(spot->x <= 3 * C + 1024 || spot->x >= 3 * C + 3072 || spot->y >= 2600);
		CHECK(std::fabs(spot->z - 1000) < 8);
	}

	// Actors: base actor kept, disabled one removed, light plugin actor added with a 12-bit id.
	const auto near = fta::ActorsNear(*world, { 6 * C, 500, 1000 }, 2 * C);
	CHECK(near.size() == 2);
	bool hasBase = false, hasLight = false, hasDisabled = false;
	for (const auto& a : near) {
		hasBase |= a.base == fta::MakeKey(0, 0x5000);
		hasLight |= a.base == fta::MakeKey(1, 0x802);
		hasDisabled |= a.base == fta::MakeKey(0, 0x5001);
	}
	CHECK(hasBase);
	CHECK(hasLight);
	CHECK(!hasDisabled);

	// Cache round trip.
	const auto print = fta::Fingerprint(plugins, config);
	CHECK(print == fta::Fingerprint(plugins, config));
	const auto cache = dir / "sub" / "RoadData.bin";
	CHECK(fta::SaveDatabase(*db, cache, print));
	CHECK(fta::SaveDatabase(*db, cache, print));  // overwrite existing
	CHECK(fta::LoadDatabase(cache, print + 1) == nullptr);
	const auto loaded = fta::LoadDatabase(cache, print);
	CHECK(loaded != nullptr);
	if (loaded) {
		CHECK(loaded->CellCount() == db->CellCount());
		CHECK(loaded->RoadSampleCount() == db->RoadSampleCount());
		CHECK(loaded->plugins == db->plugins);
		CHECK(loaded->textures.size() == db->textures.size());
		const auto* w = loaded->FindWorld(world->key);
		CHECK(w && w->walkSamples == world->walkSamples);
		CHECK(w && fta::ActorsNear(*w, { 6 * C, 500, 1000 }, 2 * C).size() == 2);
	}
	// Truncated cache must be rejected, not crash.
	fs::resize_file(cache, fs::file_size(cache) / 2);
	CHECK(fta::LoadDatabase(cache, print) == nullptr);

	fta::BuildConfig other = config;
	other.roadKeywords = "dirt";
	CHECK(fta::Fingerprint(plugins, other) != print);

	CHECK(fta::IsRoadTextureName("LandscapeRoad01", config.roadKeywords));
	CHECK(fta::IsRoadTextureName("landscape\\cobblestone.dds", config.roadKeywords));
	CHECK(!fta::IsRoadTextureName("BroadleafForestFloor", config.roadKeywords));

	fta::WriteReport(*db, dir / "report.txt");
	CHECK(fs::file_size(dir / "report.txt") > 100);
	CHECK(fta::WriteMapImage(*world, dir / "map.bmp"));

	// Truncating / corrupting a plugin at many points must never crash.
	{
		std::ifstream in(dir / "Base.esm", std::ios::binary);
		Bytes         original((std::istreambuf_iterator<char>(in)), {});
		std::uint32_t seed = 12345;
		for (int round = 0; round < 600; ++round) {
			Bytes bad = original;
			seed = seed * 1103515245u + 12345u;
			if (round % 3 == 0) {
				bad.resize(seed % bad.size());
			} else {
				for (int k = 0; k < 1 + round % 8; ++k) {
					seed = seed * 1103515245u + 12345u;
					bad[(seed >> 8) % bad.size()] = static_cast<std::uint8_t>(seed);
				}
			}
			std::ofstream(dir / "Fuzz.esm", std::ios::binary | std::ios::trunc).write(reinterpret_cast<const char*>(bad.data()), static_cast<std::streamsize>(bad.size()));
			fta::BuildProgress p;
			(void)fta::BuildDatabase({ { "Base.esm", dir / "Fuzz.esm", false } }, config, p, {});
		}
	}

	{
		const std::vector<std::string> passive{ "fish", "crab", "horker", "fox", "elk", "cow", "hare" };
		for (const char* name : { "SlaughterfishRace", "MudcrabRace", "Giant Mud Crab", "HorkerRace", "Snow Fox", "ElkRace", "DLC1DeerElkRace", "CowRace" }) {
			CHECK(fta::NameHasWord(name, passive));
		}
		for (const char* name : { "WolfRace", "Sabre Cat", "Cowardly Bandit", "WelkinRace", "FrostbiteSpiderRace", "Sharefang", "" }) {
			CHECK(!fta::NameHasWord(name, passive));
		}
	}

	{
		// The files other mods write.
		const auto ini = fta::ParseIni("\xEF\xBB\xBF; c\n[A]\nx = 1 ; note\nx=2\ncolor = #FF8000\nbad = zz\ntext = a;b\n");
		CHECK(ini.size() == 1);
		CHECK(ini[0].Number("X", 0.0f) == 2.0f);
		CHECK(ini[0].Color("color", 1) == 0xFF8000u);
		CHECK(ini[0].Color("bad", 7) == 7u);
		CHECK(ini[0].Text("text") == "a;b");

		const auto theme = Theme::Parse("[Colors]\npanel = 010203\npanelAlpha = 500\n[Text]\nrun = Lari\n[Spotlight]\nenabled = no\n");
		CHECK(theme.panel == 0x010203u);
		CHECK(theme.panelAlpha == 100.0f);
		CHECK(theme.runLabel == "Lari");
		CHECK(!theme.spotlight);

		std::vector<std::string> problems;
		const auto packs = fta::ParsePack(
			"[Encounter.Mod.A]\ntype = ambush\nactor = Skyrim.esm|0x1 * 3\nactor = B\ntime = night\nminLevel = 10\narea = 100, -200, 50\nglobal = G >= 2\n"
			"[Encounter.Mod.Story]\ntype = event\ntrigger = always\nchance = 0\npriority = 5\n"
			"[Encounter.Mod.Empty]\ntype = ambush\n"
			"[Encounter.Mod.Bad]\nactor = B\nglobal = nonsense\n"
			"[Other]\nx = 1\n",
			"t.ini", problems);
		CHECK(packs.size() == 2);
		CHECK(problems.size() == 2);
		if (packs.size() == 2) {
			const auto& a = packs[0];
			CHECK(a.id == "Mod.A" && a.actors.size() == 2 && a.actors[0].count == 3 && a.actors[0].spec == "Skyrim.esm|0x1");
			CHECK(a.hasArea && a.y == -200.0f && a.globals.size() == 1 && a.globals[0].op == 5);
			fta::PackContext context{ true, 12, 100.0f, -190.0f, true };
			CHECK(fta::FitsTrip(a, context));
			context.night = false;
			CHECK(!fta::FitsTrip(a, context));
			context.night = true;
			context.ambushRolled = false;
			CHECK(!fta::FitsTrip(a, context));
			CHECK(fta::FitsTrip(packs[1], context));
			context.ambushRolled = true;
			context.level = 5;
			CHECK(!fta::FitsTrip(a, context));
			std::mt19937 rng(1);
			std::vector<const fta::PackEncounter*> both{ &packs[0], &packs[1] };
			for (int i = 0; i < 50; ++i) CHECK(fta::PickPack(both, rng) == 0);  // the other one's chance is 0
		}
		CHECK(fta::Compare(2.0f, 3, 2.0f));
		CHECK(!fta::Compare(2.0f, 2, 2.0f));

		const std::vector<fta::Threat> two{ {}, {} };
		CHECK(fta::RunChance(two, 70, false) == 70);
		CHECK(fta::RunChance(two, 70, true) == 60);
		CHECK(fta::RunChance({ { true, false, false, false }, {} }, 70, false) == 45);
		CHECK(fta::RunChance({ { false, false, true, false } }, 70, false) == 35);
		CHECK(fta::RunChance({ { false, false, false, true } }, 90, false) == 15);
		CHECK(fta::RunChance(std::vector<fta::Threat>(9), 10, true) == 5);
	}

	{
		// The flat map's height: from another mod's file, and from what the game drew.
		const char* json = "{ \"whiteListedWorldSpaces\": [ { \"name\": \"a\", \"editorID\": \"Tamriel\", \"markerHeight\": 180000, \"enabled\": true },"
		                   " { \"name\": \"b\", \"editorID\": \"DLC2SolstheimWorld\", \"markerHeight\": 5.5e4, \"enabled\": false } ] }";
		CHECK(fta::FlatMarkerHeight(json, "tamriel") == 180000.0f);
		CHECK(!fta::FlatMarkerHeight(json, "DLC2SolstheimWorld"));
		CHECK(!fta::FlatMarkerHeight(json, "Blackreach"));
		CHECK(!fta::FlatMarkerHeight("{", "Tamriel"));

		// A camera straight above (0,0) at 310000, icons drawn at 180000.
		const float points[][2]{ { 40000, 10000 }, { -60000, 20000 }, { 10000, -50000 }, { -30000, -30000 }, { 55000, 35000 }, { 5000, 45000 }, { -45000, 5000 }, { 25000, -20000 } };
		auto screen = [](float a_value, float a_height) { return 0.5f + a_value / (310000.0f - a_height) * 0.9f; };
		auto error = [&](float a_height) {
			std::vector<float> all;
			for (const auto& p : points) all.push_back(std::hypot(screen(p[0], a_height) - screen(p[0], 180000.0f), screen(p[1], a_height) - screen(p[1], 180000.0f)));
			std::sort(all.begin(), all.end());
			return all[all.size() / 2];
		};
		const auto fit = fta::SolvePlane(error, 144073.0f, 224073.0f);
		CHECK(std::fabs(fit.height - 180000.0f) < 50.0f);
		CHECK(fit.certain);
		CHECK(!fta::SolvePlane([](float) { return 0.0f; }, 0.0f, 1000.0f).certain);
	}

	std::printf("%s (%d failures)\n", g_failures ? "FAILED" : "all core tests passed", g_failures);
	return g_failures ? 1 : 0;
}
