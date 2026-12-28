#include "RoadDatabase.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <mutex>
#include <thread>
#include <unordered_set>

#include <zlib.h>

namespace fta
{
	namespace
	{
		constexpr std::uint32_t kCacheVersion = 2;  // bump whenever parsing or classification changes
		constexpr char          kMagic[8] = { 'F', 'T', 'A', 'R', 'O', 'A', 'D', 'S' };
		constexpr int           kQuadVertices = 17 * 17;

		// ------------------------------------------------------------------ working data while building
		struct CellWork
		{
			std::int32_t                                x{ 0 }, y{ 0 };
			bool                                        hasLand{ false };
			std::array<std::uint8_t, kSamples * kSamples> land{};     // kRoadTexture | kSteep
			std::array<std::int16_t, kSamples * kSamples> landZ{};     // height / kZScale
			std::array<std::int16_t, kSamples * kSamples> navZ{};
			std::array<std::uint8_t, kSamples * kSamples> nav{};      // bit0 dry, bit1 water, bit2 preferred
			std::uint32_t                                 navCovered{ 0 };
		};

		struct WorldWork
		{
			std::unordered_map<std::uint64_t, std::unique_ptr<CellWork>> cells;

			CellWork& At(std::int32_t x, std::int32_t y)
			{
				auto& slot = cells[CellKey(x, y)];
				if (!slot) {
					slot = std::make_unique<CellWork>();
					slot->x = x;
					slot->y = y;
				}
				return *slot;
			}
		};

		std::int16_t PackZ(float z)
		{
			return static_cast<std::int16_t>(std::clamp(std::lround(z / kZScale), -32767L, 32767L));
		}
		float UnpackZ(std::int16_t z) { return static_cast<float>(z) * kZScale; }

		int FloorDiv(int a, int b)
		{
			return a >= 0 ? a / b : -((-a + b - 1) / b);
		}

		std::vector<std::string> SplitKeywords(const std::string& a_keywords)
		{
			std::vector<std::string> out;
			std::string              token;
			for (char c : a_keywords + ",") {
				if (c == ',') {
					const auto b = token.find_first_not_of(" \t");
					if (b != std::string::npos) out.push_back(LowerAscii(token.substr(b, token.find_last_not_of(" \t") - b + 1)));
					token.clear();
				} else {
					token.push_back(c);
				}
			}
			return out;
		}

		void RasterizeLand(const DecodedLand& land, const std::array<bool, 4>& baseRoad, const std::vector<bool>& layerRoad, float threshold, CellWork& cell)
		{
			// 1. road weight of every one of the 33 x 33 landscape vertices
			std::array<std::uint8_t, 33 * 33> road{};
			std::vector<std::size_t>          order(land.layers.size());
			for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
			std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return land.layers[a].layer > land.layers[b].layer; });

			for (int quad = 0; quad < 4; ++quad) {
				std::array<float, kQuadVertices> weight{};
				std::array<float, kQuadVertices> remaining;
				remaining.fill(1.0f);
				for (const auto index : order) {  // top layer first
					const auto& layer = land.layers[index];
					if (layer.quadrant != quad) continue;
					for (const auto& [vertex, opacity] : layer.opacity) {
						if (layerRoad[index]) weight[vertex] += opacity * remaining[vertex];
						remaining[vertex] *= 1.0f - opacity;
					}
				}
				int count = 0;
				for (int v = 0; v < kQuadVertices; ++v) {
					if (baseRoad[static_cast<std::size_t>(quad)]) weight[static_cast<std::size_t>(v)] += remaining[static_cast<std::size_t>(v)];
					if (weight[static_cast<std::size_t>(v)] >= threshold) ++count;
				}
				// A road is a strip. A "road" texture covering most of a quadrant is ordinary ground.
				if (count > kQuadVertices * 45 / 100) continue;
				for (int ly = 0; ly < 17; ++ly) {
					for (int lx = 0; lx < 17; ++lx) {
						if (weight[static_cast<std::size_t>(ly * 17 + lx)] >= threshold) {
							const int x = lx + (quad & 1) * 16;
							const int y = ly + (quad >> 1) * 16;
							road[static_cast<std::size_t>(y * 33 + x)] = 1;
						}
					}
				}
			}

			// 2. resample to the 32 x 32 sample centres
			cell.hasLand = true;
			for (int j = 0; j < kSamples; ++j) {
				for (int i = 0; i < kSamples; ++i) {
					const std::size_t corners[4] = { static_cast<std::size_t>(j * 33 + i), static_cast<std::size_t>(j * 33 + i + 1),
						static_cast<std::size_t>((j + 1) * 33 + i), static_cast<std::size_t>((j + 1) * 33 + i + 1) };
					int   roadCorners = 0;
					float sum = 0.0f, lo = std::numeric_limits<float>::max(), hi = std::numeric_limits<float>::lowest();
					for (const auto c : corners) {
						roadCorners += road[c];
						sum += land.heights[c];
						lo = std::min(lo, land.heights[c]);
						hi = std::max(hi, land.heights[c]);
					}
					const auto s = static_cast<std::size_t>(j * kSamples + i);
					cell.landZ[s] = PackZ(sum * 0.25f);
					cell.land[s] = 0;
					if (roadCorners >= 2) cell.land[s] |= kRoadTexture;
					if (hi - lo > 110.0f) cell.land[s] |= kSteep;
				}
			}
		}

		void MarkNav(WorldWork& world, int gx, int gy, float z, std::uint16_t triangleFlags)
		{
			const int cx = FloorDiv(gx, kSamples), cy = FloorDiv(gy, kSamples);
			auto&     cell = world.At(cx, cy);
			const auto s = static_cast<std::size_t>((gy - cy * kSamples) * kSamples + (gx - cx * kSamples));
			auto&      f = cell.nav[s];
			const bool water = (triangleFlags & kNavTriangleWater) != 0;
			if (f == 0) ++cell.navCovered;
			const bool hadDry = (f & 1) != 0;
			if (!water) {
				// Multi-level spots (bridges): keep the highest surface that is not buried under the terrain.
				const float land = cell.hasLand ? UnpackZ(cell.landZ[s]) : std::numeric_limits<float>::lowest() / 2;
				const bool  newValid = z >= land - 200.0f;
				const bool  oldValid = hadDry && UnpackZ(cell.navZ[s]) >= land - 200.0f;
				if (!hadDry || (newValid && (!oldValid || z > UnpackZ(cell.navZ[s])))) cell.navZ[s] = PackZ(z);
				f |= 1;
			} else {
				if (!hadDry) cell.navZ[s] = PackZ(z);
				f |= 2;
			}
			if (triangleFlags & kNavTrianglePreferred) f |= 4;
		}

		void RasterizeNavmesh(const DecodedNavmesh& mesh, WorldWork& world)
		{
			constexpr float kHalf = kSampleSize * 0.5f;
			for (const auto& t : mesh.triangles) {
				if (t.flags & kNavTriangleDeleted) continue;
				const auto& a = mesh.vertices[t.v0];
				const auto& b = mesh.vertices[t.v1];
				const auto& c = mesh.vertices[t.v2];
				const float minX = std::min({ a.x, b.x, c.x }), maxX = std::max({ a.x, b.x, c.x });
				const float minY = std::min({ a.y, b.y, c.y }), maxY = std::max({ a.y, b.y, c.y });
				if (!std::isfinite(minX) || !std::isfinite(maxX) || !std::isfinite(minY) || !std::isfinite(maxY)) continue;
				if (std::fabs(minX) > 1.0e7f || std::fabs(minY) > 1.0e7f || maxX - minX > 3 * kCellSize || maxY - minY > 3 * kCellSize) continue;

				const float area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
				if (std::fabs(area) < 1.0f) continue;
				const int x0 = static_cast<int>(std::ceil((minX - kHalf) / kSampleSize)), x1 = static_cast<int>(std::floor((maxX - kHalf) / kSampleSize));
				const int y0 = static_cast<int>(std::ceil((minY - kHalf) / kSampleSize)), y1 = static_cast<int>(std::floor((maxY - kHalf) / kSampleSize));
				bool      marked = false;
				for (int gy = y0; gy <= y1; ++gy) {
					for (int gx = x0; gx <= x1; ++gx) {
						const float px = gx * kSampleSize + kHalf, py = gy * kSampleSize + kHalf;
						const float wb = ((px - a.x) * (c.y - a.y) - (c.x - a.x) * (py - a.y)) / area;
						const float wc = ((b.x - a.x) * (py - a.y) - (px - a.x) * (b.y - a.y)) / area;
						if (wb < -0.001f || wc < -0.001f || wb + wc > 1.001f) continue;
						MarkNav(world, gx, gy, a.z + wb * (b.z - a.z) + wc * (c.z - a.z), t.flags);
						marked = true;
					}
				}
				// Narrow triangles can miss every sample centre; keep them connected through their centroid.
				if (!marked) {
					const float px = (a.x + b.x + c.x) / 3.0f, py = (a.y + b.y + c.y) / 3.0f;
					MarkNav(world, static_cast<int>(std::floor(px / kSampleSize)), static_cast<int>(std::floor(py / kSampleSize)), (a.z + b.z + c.z) / 3.0f, t.flags);
				}
			}
		}

		Cell Finalize(const CellWork& work)
		{
			Cell cell;
			cell.x = work.x;
			cell.y = work.y;
			const bool cellHasNav = work.navCovered > 24;
			for (std::size_t s = 0; s < cell.flags.size(); ++s) {
				std::uint8_t f = 0;
				float        z = work.hasLand ? UnpackZ(work.landZ[s]) : 0.0f;
				if (work.hasLand) f |= kHasData | work.land[s];
				const auto nav = work.nav[s];
				if (nav) {
					f |= kHasData;
					z = UnpackZ(work.navZ[s]);
					f |= (nav & 1) ? kWalk : kWater;
					if (nav & 4) f |= kRoadNav;
					// The engine stands the actor on whichever is higher unless the navmesh is a bridge or roof.
					if (work.hasLand) {
						const float land = UnpackZ(work.landZ[s]);
						if (land > z && land - z < 96.0f) z = land;
					}
				} else if (!cellHasNav && work.hasLand && !(work.land[s] & kSteep)) {
					f |= kAssumed;
				}
				cell.flags[s] = f;
				cell.z[s] = PackZ(z);
			}
			return cell;
		}

		void CountSamples(World& world)
		{
			world.roadSamples = world.textureRoadSamples = world.navRoadSamples = world.walkSamples = 0;
			for (const auto& [key, cell] : world.cells) {
				(void)key;
				for (const auto f : cell.flags) {
					if (IsWalkSample(f)) ++world.walkSamples;
					if (!IsRoadSample(f)) continue;
					++world.roadSamples;
					if (f & kRoadTexture) ++world.textureRoadSamples;
					if (f & kRoadNav) ++world.navRoadSamples;
				}
			}
		}

		// ------------------------------------------------------------------ binary cache
		struct Writer
		{
			std::vector<std::uint8_t> data;
			void Raw(const void* p, std::size_t n)
			{
				const auto* b = static_cast<const std::uint8_t*>(p);
				data.insert(data.end(), b, b + n);
			}
			template <class T>
			void Put(T v)
			{
				Raw(&v, sizeof(v));
			}
			void Str(const std::string& s)
			{
				Put(static_cast<std::uint32_t>(s.size()));
				Raw(s.data(), s.size());
			}
		};

		struct Reader
		{
			const std::vector<std::uint8_t>& data;
			std::size_t                      at{ 0 };
			bool                             ok{ true };
			bool Raw(void* p, std::size_t n)
			{
				if (!ok || n > data.size() - at) return ok = false;
				std::memcpy(p, data.data() + at, n);
				at += n;
				return true;
			}
			template <class T>
			T Get()
			{
				T v{};
				Raw(&v, sizeof(v));
				return v;
			}
			std::string Str()
			{
				const auto n = Get<std::uint32_t>();
				if (!ok || n > data.size() - at) {
					ok = false;
					return {};
				}
				std::string s(reinterpret_cast<const char*>(data.data() + at), n);
				at += n;
				return s;
			}
		};

		void Hash(std::uint64_t& h, const void* p, std::size_t n)
		{
			const auto* b = static_cast<const std::uint8_t*>(p);
			for (std::size_t i = 0; i < n; ++i) {
				h ^= b[i];
				h *= 1099511628211ull;
			}
		}
		void Hash(std::uint64_t& h, const std::string& s)
		{
			Hash(h, s.data(), s.size());
			const char zero = 0;
			Hash(h, &zero, 1);
		}
	}

	std::uint64_t Database::CellCount() const
	{
		std::uint64_t n = 0;
		for (const auto& [key, w] : worlds) n += w.cells.size();
		return n;
	}

	std::uint64_t Database::RoadSampleCount() const
	{
		std::uint64_t n = 0;
		for (const auto& [key, w] : worlds) n += w.roadSamples;
		return n;
	}

	bool IsRoadTextureName(const std::string& a_text, const std::string& a_keywords)
	{
		auto text = LowerAscii(a_text);
		// "broad" (broadleaf ...) must not count as "road".
		for (auto at = text.find("broad"); at != std::string::npos; at = text.find("broad")) text.replace(at, 5, "_____");
		for (const auto& word : SplitKeywords(a_keywords)) {
			if (text.find(word) != std::string::npos) return true;
		}
		return false;
	}

	std::shared_ptr<Database> BuildDatabase(const std::vector<PluginSource>& a_plugins, const BuildConfig& a_config,
		BuildProgress& a_progress, const LogFn& a_log, std::stop_token a_stop)
	{
		const auto log = [&](bool warning, const std::string& text) {
			if (a_log) a_log(warning, text);
		};
		const auto count = static_cast<std::uint32_t>(a_plugins.size());
		a_progress.stage = static_cast<int>(BuildStage::Indexing);
		a_progress.pluginsTotal = count;
		a_progress.pluginsDone = 0;
		a_progress.records = 0;
		if (count == 0) return nullptr;

		// ---- pass 1: index every plugin (parallel) ------------------------------------------------
		const auto               lookup = MakeLookup(a_plugins);
		std::vector<PluginIndex> indices(count);
		std::atomic<std::uint32_t> next{ 0 };
		auto worker = [&]() {
			for (;;) {
				const auto i = next.fetch_add(1);
				if (i >= count || a_stop.stop_requested()) return;
				try {
					indices[i] = IndexPlugin(a_plugins, lookup, i);
				} catch (const std::exception& e) {
					indices[i] = PluginIndex{};
					indices[i].error = e.what();
				}
				a_progress.records += indices[i].records;
				++a_progress.pluginsDone;
			}
		};
		{
			std::vector<std::jthread> threads;
			const auto extra = std::clamp(a_config.threads, 1u, 8u) - 1;
			for (unsigned t = 0; t < extra; ++t) threads.emplace_back(worker);
			worker();
		}
		if (a_stop.stop_requested()) return nullptr;

		// ---- merge in load order: later plugins override earlier ones ------------------------------
		auto db = std::make_shared<Database>();
		for (const auto& p : a_plugins) db->plugins.push_back(p.name);

		struct WorldMeta
		{
			FormKey       parent{ 0 };
			std::uint16_t parentFlags{ 0 };
			std::string   editorID;
		};
		struct CellMeta
		{
			FormKey      world{ 0 };
			std::int32_t x{ 0 }, y{ 0 };
		};
		std::unordered_map<FormKey, WorldMeta>                   worldMeta;
		std::unordered_map<FormKey, CellMeta>                    cellMeta;
		std::unordered_map<FormKey, std::vector<RecordLocation>> lands;
		std::unordered_map<FormKey, IndexedNavmesh>              navmeshes;
		std::unordered_map<FormKey, IndexedActor>                actors;
		std::unordered_map<FormKey, std::string>                 textureSets;
		std::unordered_map<FormKey, IndexedTexture>              landTextures;

		for (std::uint32_t i = 0; i < count; ++i) {
			auto& index = indices[i];
			if (!index.ok) {
				++db->pluginFailures;
				log(true, "Plugin '" + a_plugins[i].name + "' skipped: " + (index.error.empty() ? "unknown error" : index.error));
				index = PluginIndex{};
				continue;
			}
			for (auto& w : index.worlds) worldMeta[w.key] = { w.parent, w.parentFlags, w.editorID };
			for (const auto& c : index.cells) cellMeta[c.key] = { c.world, c.x, c.y };
			for (const auto& l : index.lands) lands[l.cell].push_back(l.at);
			for (const auto& n : index.navmeshes) navmeshes[n.key] = n;
			for (const auto& a : index.actors) actors[a.key] = a;
			for (auto& t : index.textureSets) textureSets[t.key] = std::move(t.text);
			for (auto& t : index.landTextures) landTextures[t.key] = std::move(t);
			index = PluginIndex{};
		}

		// Walled cities re-use the parent's landscape; their contents are not part of the open road network.
		auto usable = [&](FormKey world) {
			const auto it = worldMeta.find(world);
			return it != worldMeta.end() && !(it->second.parent && (it->second.parentFlags & 0x01));
		};

		// ---- road textures ------------------------------------------------------------------------
		std::unordered_set<FormKey> roadTextures;
		for (const auto& [key, texture] : landTextures) {
			std::string text = texture.text;
			if (const auto set = textureSets.find(texture.textureSet); set != textureSets.end()) text += " " + set->second;
			const bool road = IsRoadTextureName(text, a_config.roadKeywords);
			if (road) roadTextures.insert(key);
			db->textures.push_back({ text, road });
		}
		std::sort(db->textures.begin(), db->textures.end(), [](const TextureInfo& a, const TextureInfo& b) { return a.name < b.name; });

		// ---- pass 2: decode only the winning records ----------------------------------------------
		a_progress.stage = static_cast<int>(BuildStage::Decoding);
		struct Job
		{
			RecordLocation at;
			FormKey        cell;  // LAND jobs
			FormKey        world;
		};
		std::vector<Job> landJobs, navJobs;
		for (const auto& [cellKey, history] : lands) {
			const auto meta = cellMeta.find(cellKey);
			if (meta == cellMeta.end() || !usable(meta->second.world)) continue;
			landJobs.push_back({ history.back(), cellKey, meta->second.world });
		}
		for (const auto& [key, nav] : navmeshes) {
			if (!nav.deleted && usable(nav.world)) navJobs.push_back({ nav.at, 0, nav.world });
		}
		// One worldspace at a time (limits peak memory), each in file order (limits seeking).
		auto byFile = [](const Job& a, const Job& b) {
			if (a.world != b.world) return a.world < b.world;
			return a.at.plugin != b.at.plugin ? a.at.plugin < b.at.plugin : a.at.offset < b.at.offset;
		};
		std::sort(landJobs.begin(), landJobs.end(), byFile);
		std::sort(navJobs.begin(), navJobs.end(), byFile);
		a_progress.decodeDone = 0;
		a_progress.decodeTotal = landJobs.size() + navJobs.size();

		FileReader                             file;
		std::uint32_t                          openPlugin = std::numeric_limits<std::uint32_t>::max();
		std::vector<std::uint8_t>              payload;
		std::unordered_map<std::uint32_t, std::vector<std::string>> mastersCache;
		auto open = [&](std::uint32_t plugin) {
			if (plugin == openPlugin) return true;
			openPlugin = std::numeric_limits<std::uint32_t>::max();
			if (!file.Open(a_plugins[plugin].path)) return false;
			openPlugin = plugin;
			return true;
		};
		auto masters = [&](std::uint32_t plugin) -> const std::vector<std::string>& {
			auto it = mastersCache.find(plugin);
			if (it == mastersCache.end()) it = mastersCache.emplace(plugin, ReadMasters(file)).first;
			return it->second;
		};

		const float threshold = static_cast<float>(std::clamp(a_config.textureMinWeight, 1, 100)) / 100.0f;
		auto decodeLandAt = [&](const RecordLocation& at, DecodedLand& out) {
			return open(at.plugin) && ReadPayload(file, at, payload) && DecodeLand(payload, out);
		};
		DecodedLand land;
		DecodedNavmesh mesh;
		std::size_t    nextLand = 0, nextNav = 0;
		while (nextLand < landJobs.size() || nextNav < navJobs.size()) {
			FormKey current = std::numeric_limits<FormKey>::max();
			if (nextLand < landJobs.size()) current = landJobs[nextLand].world;
			if (nextNav < navJobs.size()) current = std::min(current, navJobs[nextNav].world);
			WorldWork working;
			for (; nextLand < landJobs.size() && landJobs[nextLand].world == current; ++nextLand) {
				const auto& job = landJobs[nextLand];
				if (a_stop.stop_requested()) return nullptr;
				++a_progress.decodeDone;
				RecordLocation at = job.at;
				bool           ok = decodeLandAt(at, land);
				// A partial override without a height map keeps the previous complete terrain.
				if (ok && !land.hasHeights) {
					const auto& history = lands[job.cell];
					for (auto it = history.rbegin() + 1; it != history.rend(); ++it) {
						at = *it;
						ok = decodeLandAt(at, land);
						if (!ok || land.hasHeights) break;
					}
				}
				if (!ok) {
					++db->decodeFailures;
					continue;
				}
				if (!land.hasHeights) continue;
				const FormResolver resolve(a_plugins, lookup, at.plugin, masters(at.plugin));
				std::array<bool, 4> baseRoad{};
				for (std::size_t q = 0; q < 4; ++q) baseRoad[q] = roadTextures.contains(resolve(land.baseTextureRawIDs[q]));
				std::vector<bool> layerRoad(land.layers.size());
				for (std::size_t i = 0; i < land.layers.size(); ++i) layerRoad[i] = roadTextures.contains(resolve(land.layers[i].textureRawID));
				const auto& meta = cellMeta[job.cell];
				RasterizeLand(land, baseRoad, layerRoad, threshold, working.At(meta.x, meta.y));
				++db->landDecoded;
			}
			for (; nextNav < navJobs.size() && navJobs[nextNav].world == current; ++nextNav) {
				const auto& job = navJobs[nextNav];
				if (a_stop.stop_requested()) return nullptr;
				++a_progress.decodeDone;
				if (!open(job.at.plugin) || !ReadPayload(file, job.at, payload) || !DecodeNavmesh(payload, mesh)) {
					++db->decodeFailures;
					continue;
				}
				RasterizeNavmesh(mesh, working);
				++db->navmeshDecoded;
			}

			if (!working.cells.empty()) {
				auto& world = db->worlds[current];
				world.key = current;
				world.editorID = worldMeta[current].editorID;
				for (auto& [key, cell] : working.cells) {
					world.cells.emplace(key, Finalize(*cell));
					cell.reset();
				}
				CountSamples(world);
			}
		}
		for (const auto& [key, actor] : actors) {
			if (actor.removed) continue;
			const auto it = db->worlds.find(actor.world);
			if (it == db->worlds.end()) continue;
			const auto cx = static_cast<std::int32_t>(std::floor(actor.x / kCellSize));
			const auto cy = static_cast<std::int32_t>(std::floor(actor.y / kCellSize));
			it->second.actors[CellKey(cx, cy)].push_back({ actor.base, actor.x, actor.y, actor.z });
		}

		if (db->CellCount() == 0) return nullptr;
		return db;
	}

	std::uint64_t Fingerprint(const std::vector<PluginSource>& a_plugins, const BuildConfig& a_config)
	{
		std::uint64_t h = 14695981039346656037ull;
		Hash(h, &kCacheVersion, sizeof(kCacheVersion));
		Hash(h, a_config.roadKeywords);
		Hash(h, &a_config.textureMinWeight, sizeof(a_config.textureMinWeight));
		for (const auto& p : a_plugins) {
			Hash(h, p.name);
			Hash(h, &p.light, sizeof(p.light));
			std::error_code ec;
			const auto      size = static_cast<std::uint64_t>(std::filesystem::file_size(p.path, ec));
			if (!ec) Hash(h, &size, sizeof(size));
			const auto time = std::filesystem::last_write_time(p.path, ec);
			if (!ec) {
				const auto ticks = static_cast<std::int64_t>(time.time_since_epoch().count());
				Hash(h, &ticks, sizeof(ticks));
			}
		}
		return h;
	}

	bool SaveDatabase(const Database& a_db, const std::filesystem::path& a_path, std::uint64_t a_fingerprint)
	{
		Writer w;
		w.Put(static_cast<std::uint32_t>(a_db.plugins.size()));
		for (const auto& p : a_db.plugins) w.Str(p);
		w.Put(static_cast<std::uint32_t>(a_db.textures.size()));
		for (const auto& t : a_db.textures) {
			w.Str(t.name);
			w.Put<std::uint8_t>(t.road);
		}
		w.Put(a_db.landDecoded);
		w.Put(a_db.navmeshDecoded);
		w.Put(a_db.decodeFailures);
		w.Put(a_db.pluginFailures);
		w.Put(static_cast<std::uint32_t>(a_db.worlds.size()));
		for (const auto& [key, world] : a_db.worlds) {
			w.Put(key);
			w.Str(world.editorID);
			w.Put(static_cast<std::uint32_t>(world.cells.size()));
			for (const auto& [ck, cell] : world.cells) {
				w.Put(cell.x);
				w.Put(cell.y);
				w.Raw(cell.flags.data(), cell.flags.size());
				w.Raw(cell.z.data(), cell.z.size() * sizeof(std::int16_t));
			}
			std::uint32_t actorCount = 0;
			for (const auto& [ck, list] : world.actors) actorCount += static_cast<std::uint32_t>(list.size());
			w.Put(actorCount);
			for (const auto& [ck, list] : world.actors) {
				for (const auto& a : list) {
					w.Put(a.base);
					w.Put(a.x);
					w.Put(a.y);
					w.Put(a.z);
				}
			}
		}

		uLongf                    packedSize = compressBound(static_cast<uLong>(w.data.size()));
		std::vector<std::uint8_t> packed(packedSize);
		if (compress2(packed.data(), &packedSize, w.data.data(), static_cast<uLong>(w.data.size()), 1) != Z_OK) return false;

		std::error_code ec;
		std::filesystem::create_directories(a_path.parent_path(), ec);
		auto temporary = a_path;
		temporary += ".tmp";
		{
			std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
			if (!out) return false;
			const std::uint64_t raw = w.data.size(), stored = packedSize;
			out.write(kMagic, sizeof(kMagic));
			out.write(reinterpret_cast<const char*>(&kCacheVersion), sizeof(kCacheVersion));
			out.write(reinterpret_cast<const char*>(&a_fingerprint), sizeof(a_fingerprint));
			out.write(reinterpret_cast<const char*>(&raw), sizeof(raw));
			out.write(reinterpret_cast<const char*>(&stored), sizeof(stored));
			out.write(reinterpret_cast<const char*>(packed.data()), static_cast<std::streamsize>(packedSize));
			out.flush();
			if (!out) return false;
		}
		std::filesystem::remove(a_path, ec);
		ec.clear();
		std::filesystem::rename(temporary, a_path, ec);
		if (!ec) return true;
		// Some virtual file systems refuse renames; copy instead.
		ec.clear();
		std::filesystem::copy_file(temporary, a_path, std::filesystem::copy_options::overwrite_existing, ec);
		std::error_code ignored;
		std::filesystem::remove(temporary, ignored);
		return !ec;
	}

	std::shared_ptr<Database> LoadDatabase(const std::filesystem::path& a_path, std::uint64_t a_fingerprint)
	{
		std::ifstream in(a_path, std::ios::binary);
		if (!in) return nullptr;
		char          magic[8]{};
		std::uint32_t version = 0;
		std::uint64_t fingerprint = 0, raw = 0, stored = 0;
		in.read(magic, sizeof(magic));
		in.read(reinterpret_cast<char*>(&version), sizeof(version));
		in.read(reinterpret_cast<char*>(&fingerprint), sizeof(fingerprint));
		in.read(reinterpret_cast<char*>(&raw), sizeof(raw));
		in.read(reinterpret_cast<char*>(&stored), sizeof(stored));
		if (!in || std::memcmp(magic, kMagic, sizeof(magic)) != 0 || version != kCacheVersion || fingerprint != a_fingerprint) return nullptr;
		if (raw > (1ull << 31) || stored > (1ull << 30)) return nullptr;
		std::vector<std::uint8_t> packed(static_cast<std::size_t>(stored));
		in.read(reinterpret_cast<char*>(packed.data()), static_cast<std::streamsize>(stored));
		if (!in) return nullptr;
		std::vector<std::uint8_t> data(static_cast<std::size_t>(raw));
		uLongf                    length = static_cast<uLongf>(raw);
		if (uncompress(data.data(), &length, packed.data(), static_cast<uLong>(stored)) != Z_OK || length != raw) return nullptr;

		Reader r{ data };
		auto   db = std::make_shared<Database>();
		for (auto n = r.Get<std::uint32_t>(); n > 0 && r.ok; --n) db->plugins.push_back(r.Str());
		for (auto n = r.Get<std::uint32_t>(); n > 0 && r.ok; --n) {
			auto name = r.Str();
			db->textures.push_back({ std::move(name), r.Get<std::uint8_t>() != 0 });
		}
		db->landDecoded = r.Get<std::uint64_t>();
		db->navmeshDecoded = r.Get<std::uint64_t>();
		db->decodeFailures = r.Get<std::uint64_t>();
		db->pluginFailures = r.Get<std::uint32_t>();
		for (auto n = r.Get<std::uint32_t>(); n > 0 && r.ok; --n) {
			const auto key = r.Get<FormKey>();
			auto&      world = db->worlds[key];
			world.key = key;
			world.editorID = r.Str();
			for (auto c = r.Get<std::uint32_t>(); c > 0 && r.ok; --c) {
				Cell cell;
				cell.x = r.Get<std::int32_t>();
				cell.y = r.Get<std::int32_t>();
				r.Raw(cell.flags.data(), cell.flags.size());
				r.Raw(cell.z.data(), cell.z.size() * sizeof(std::int16_t));
				if (r.ok) world.cells.emplace(CellKey(cell.x, cell.y), cell);
			}
			for (auto a = r.Get<std::uint32_t>(); a > 0 && r.ok; --a) {
				PlacedActor actor;
				actor.base = r.Get<FormKey>();
				actor.x = r.Get<float>();
				actor.y = r.Get<float>();
				actor.z = r.Get<float>();
				world.actors[CellKey(static_cast<std::int32_t>(std::floor(actor.x / kCellSize)), static_cast<std::int32_t>(std::floor(actor.y / kCellSize)))].push_back(actor);
			}
			CountSamples(world);
		}
		return r.ok ? db : nullptr;
	}

	void WriteReport(const Database& a_db, const std::filesystem::path& a_path)
	{
		std::ofstream out(a_path, std::ios::trunc);
		if (!out) return;
		out << "RoadsideEncounters road database report\n\n";
		out << "plugins in load order      : " << a_db.plugins.size() << "\n";
		out << "plugins that were skipped  : " << a_db.pluginFailures << "\n";
		out << "landscape records used     : " << a_db.landDecoded << "\n";
		out << "navmesh records used       : " << a_db.navmeshDecoded << "\n";
		out << "records that failed        : " << a_db.decodeFailures << "\n\n";
		out << "worldspace: cells | walkable samples | road samples (from texture / from preferred navmesh)\n";
		std::vector<const World*> worlds;
		for (const auto& [key, w] : a_db.worlds) worlds.push_back(&w);
		std::sort(worlds.begin(), worlds.end(), [](const World* a, const World* b) { return a->cells.size() > b->cells.size(); });
		for (const auto* w : worlds) {
			out << "  " << (w->editorID.empty() ? "(unnamed)" : w->editorID) << " [" << a_db.plugins[KeyPlugin(w->key)] << "]: " << w->cells.size()
				<< " | " << w->walkSamples << " | " << w->roadSamples << " (" << w->textureRoadSamples << " / " << w->navRoadSamples << ")\n";
		}
		out << "\nland textures ('ROAD' = counted as road, edit sRoadTextureKeywords to change):\n";
		for (const auto& t : a_db.textures) out << (t.road ? "  ROAD  " : "        ") << t.name << "\n";
	}

	bool WriteMapImage(const World& a_world, const std::filesystem::path& a_path)
	{
		if (a_world.cells.empty()) return false;
		int minX = 1 << 20, minY = 1 << 20, maxX = -(1 << 20), maxY = -(1 << 20);
		for (const auto& [key, cell] : a_world.cells) {
			minX = std::min(minX, cell.x);
			minY = std::min(minY, cell.y);
			maxX = std::max(maxX, cell.x);
			maxY = std::max(maxY, cell.y);
		}
		constexpr int kPixels = kSamples / 2;  // one pixel per 256 units
		const int     width = (maxX - minX + 1) * kPixels, height = (maxY - minY + 1) * kPixels;
		if (width <= 0 || height <= 0 || width > 8192 || height > 8192) return false;
		const int                 stride = (width + 3) & ~3;
		std::vector<std::uint8_t> pixels(static_cast<std::size_t>(stride) * static_cast<std::size_t>(height), 0);
		for (const auto& [key, cell] : a_world.cells) {
			for (int j = 0; j < kPixels; ++j) {
				for (int i = 0; i < kPixels; ++i) {
					std::uint8_t color = 0;  // palette index; BMP rows run south to north, like the world
					for (int dj = 0; dj < 2; ++dj) {
						for (int di = 0; di < 2; ++di) {
							const auto f = cell.flags[static_cast<std::size_t>((j * 2 + dj) * kSamples + i * 2 + di)];
							std::uint8_t c = 0;
							if (IsRoadSample(f)) c = (f & kRoadTexture) ? 5 : 4;
							else if (f & kWater) c = 3;
							else if (IsWalkSample(f)) c = 2;
							else if (f & kHasData) c = 1;
							color = std::max(color, c);
						}
					}
					pixels[static_cast<std::size_t>((cell.y - minY) * kPixels + j) * static_cast<std::size_t>(stride) + static_cast<std::size_t>((cell.x - minX) * kPixels + i)] = color;
				}
			}
		}
		//                              B G R: none, rock/blocked, walkable, water, preferred-nav road, texture road
		const std::uint8_t palette[6][4] = { { 0, 0, 0, 0 }, { 45, 45, 45, 0 }, { 60, 90, 70, 0 }, { 140, 80, 30, 0 }, { 0, 200, 255, 0 }, { 255, 255, 255, 0 } };
		std::ofstream      out(a_path, std::ios::binary | std::ios::trunc);
		if (!out) return false;
		auto put16 = [&](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
		auto put32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
		const std::uint32_t offset = 14 + 40 + 6 * 4;
		out.write("BM", 2);
		put32(offset + static_cast<std::uint32_t>(pixels.size()));
		put32(0);
		put32(offset);
		put32(40);
		put32(static_cast<std::uint32_t>(width));
		put32(static_cast<std::uint32_t>(height));
		put16(1);
		put16(8);
		put32(0);
		put32(static_cast<std::uint32_t>(pixels.size()));
		put32(2835);
		put32(2835);
		put32(6);
		put32(0);
		out.write(reinterpret_cast<const char*>(palette), sizeof(palette));
		out.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
		return static_cast<bool>(out);
	}
}
