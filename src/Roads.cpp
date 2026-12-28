#include "Roads.h"

#include "Settings.h"

namespace Roads
{
	namespace
	{
		const std::filesystem::path kFolder{ "Data/SKSE/Plugins/RoadsideEncounters" };

		std::mutex                           g_lock;  // guards g_database and g_message
		std::shared_ptr<const fta::Database> g_database;
		std::string                          g_message{ "Not started yet." };
		fta::BuildProgress                   g_progress;
		std::atomic_bool                     g_running{ false };

		void SetMessage(std::string a_text)
		{
			logger::info("Road database: {}", a_text);
			std::scoped_lock l{ g_lock };
			g_message = std::move(a_text);
		}

		// Active plugins in load order. Main thread only.
		std::vector<fta::PluginSource> ActivePlugins()
		{
			std::vector<fta::PluginSource> out;
			auto*                          data = RE::TESDataHandler::GetSingleton();
			if (!data) return out;
			for (const auto* file : data->files) {
				if (!file || file->GetCompileIndex() == 0xFF) continue;  // 0xFF = present but not activated
				const std::string name{ file->GetFilename() };
				out.push_back({ name, std::filesystem::path("Data") / name, file->IsLight() });
			}
			return out;
		}

		void WriteDiagnostics(const fta::Database& a_db)
		{
			fta::WriteReport(a_db, kFolder / "RoadData.txt");
			for (const auto& [key, world] : a_db.worlds) {
				if (world.cells.size() < 200 || world.roadSamples == 0) continue;
				const auto name = world.editorID.empty() ? std::format("{:X}", key) : world.editorID;
				fta::WriteMapImage(world, kFolder / std::format("RoadMap_{}.bmp", name));
			}
		}

		void Run(std::vector<fta::PluginSource> a_plugins, fta::BuildConfig a_config, bool a_ignoreCache)
		{
			const auto started = std::chrono::steady_clock::now();
			const auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count(); };
			try {
				g_progress.stage = static_cast<int>(fta::BuildStage::CheckingCache);
				SetMessage(std::format("checking {} active plugins", a_plugins.size()));
				const auto fingerprint = fta::Fingerprint(a_plugins, a_config);
				const auto cache = kFolder / "RoadData.bin";
				std::shared_ptr<fta::Database> db;
				if (!a_ignoreCache) db = fta::LoadDatabase(cache, fingerprint);
				if (db) {
					SetMessage(std::format("loaded from cache in {:.1f} s ({} cells)", seconds(), db->CellCount()));
				} else {
					SetMessage("reading plugins (first start, or the load order changed)");
					db = fta::BuildDatabase(a_plugins, a_config, g_progress, [](bool warning, const std::string& text) {
						if (warning) logger::warn("{}", text);
						else logger::info("{}", text);
					});
					if (!db) {
						g_progress.stage = static_cast<int>(fta::BuildStage::Failed);
						SetMessage("FAILED: no landscape or navmesh could be read from the active plugins");
						g_running = false;
						return;
					}
					g_progress.stage = static_cast<int>(fta::BuildStage::Saving);
					const bool saved = fta::SaveDatabase(*db, cache, fingerprint);
					WriteDiagnostics(*db);
					SetMessage(std::format("built in {:.1f} s: {} cells, {} road points, {} unreadable record(s){}", seconds(), db->CellCount(),
						db->RoadSampleCount(), db->decodeFailures, saved ? "" : " - WARNING: the cache file could not be written"));
				}
				{
					std::scoped_lock l{ g_lock };
					g_database = std::move(db);
				}
				g_progress.stage = static_cast<int>(fta::BuildStage::Ready);
			} catch (const std::exception& e) {
				g_progress.stage = static_cast<int>(fta::BuildStage::Failed);
				SetMessage(std::format("FAILED: {}", e.what()));
			}
			g_running = false;
		}
	}

	void Start(bool a_ignoreCache)
	{
		if (g_running.exchange(true)) return;
		auto plugins = ActivePlugins();
		if (plugins.empty()) {
			g_running = false;
			SetMessage("FAILED: no active plugins found");
			g_progress.stage = static_cast<int>(fta::BuildStage::Failed);
			return;
		}
		const auto&      settings = Settings::Get();
		fta::BuildConfig config;
		config.roadKeywords = settings.roadTextureKeywords;
		config.textureMinWeight = settings.textureMinWeight;
		config.threads = static_cast<unsigned>(settings.buildThreads);
		{
			std::scoped_lock l{ g_lock };
			if (a_ignoreCache) g_database.reset();
		}
		// Detached on purpose: the game never unloads SKSE plugins, and joining at process exit can hang.
		std::thread(Run, std::move(plugins), std::move(config), a_ignoreCache).detach();
	}

	std::shared_ptr<const fta::Database> Get()
	{
		std::scoped_lock l{ g_lock };
		return g_database;
	}

	Status GetStatus()
	{
		Status s;
		s.stage = static_cast<fta::BuildStage>(g_progress.stage.load());
		s.pluginsDone = g_progress.pluginsDone;
		s.pluginsTotal = g_progress.pluginsTotal;
		s.records = g_progress.records;
		s.decodeDone = g_progress.decodeDone;
		s.decodeTotal = g_progress.decodeTotal;
		std::scoped_lock l{ g_lock };
		s.message = g_message;
		if (g_database) {
			s.cells = g_database->CellCount();
			s.roadSamples = g_database->RoadSampleCount();
		}
		return s;
	}

	fta::FormKey KeyFor(const fta::Database& a_db, const RE::TESForm* a_form)
	{
		const auto* file = a_form ? a_form->GetFile(0) : nullptr;
		if (!file) return 0;
		const auto name = fta::LowerAscii(std::string(file->GetFilename()));
		for (std::uint32_t i = 0; i < a_db.plugins.size(); ++i) {
			if (fta::LowerAscii(a_db.plugins[i]) == name) return fta::MakeKey(i, a_form->GetLocalFormID());
		}
		return 0;
	}

	RE::TESForm* Resolve(const fta::Database& a_db, fta::FormKey a_key)
	{
		auto* data = RE::TESDataHandler::GetSingleton();
		if (!data || !a_key || fta::KeyPlugin(a_key) >= a_db.plugins.size()) return nullptr;
		return data->LookupForm(fta::KeyLocal(a_key), a_db.plugins[fta::KeyPlugin(a_key)]);
	}
}
