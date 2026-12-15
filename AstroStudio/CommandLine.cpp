#include "pch.h"
#include "CommandLine.h"
#include "ExportJob.h"
#include "ChartExport.h"
#include "ChartFile.h"
#include "ChartImage.h"
#include "ChartColors.h"
#include "AspectOptions.h"
#include "WheelOptions.h"
#include "AnalysisReport.h"
#include "AppSettings.h"
#include "TimeZones.h"
#include "Project.h"
#include "DerivedCharts.h"
#include <filesystem>
#include <set>

namespace fs = std::filesystem;

namespace {
	// The console the program was started from: a GUI program has none of its own, so it attaches to its parent's (cmd, PowerShell),
	// unless the output was redirected to a file or a pipe, which it then writes to as UTF-8.
	class Console {
	public:
		Console() {
			m_Out = Handle(STD_OUTPUT_HANDLE);
			m_Err = Handle(STD_ERROR_HANDLE);
			if ((!m_Out || !m_Err) && ::AttachConsole(ATTACH_PARENT_PROCESS)) {
				// (the shell has written its prompt already: start on a line of our own)
				m_Attached = true;
				if (!m_Out)
					m_Out = Open();
				if (!m_Err)
					m_Err = Open();
				Write(m_Out, L"\n");
			}
		}
		~Console() {
			if (m_Attached)
				::FreeConsole();
		}
		void Out(std::wstring const& text) {
			Write(m_Out, text + L"\n");
		}
		void Err(std::wstring const& text) {
			Write(m_Err, text + L"\n");
		}

	private:
		static HANDLE Handle(DWORD which) {
			HANDLE h = ::GetStdHandle(which);
			return h == INVALID_HANDLE_VALUE ? nullptr : h;
		}
		static HANDLE Open() {
			HANDLE h = ::CreateFile(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
			return h == INVALID_HANDLE_VALUE ? nullptr : h;
		}
		static void Write(HANDLE h, std::wstring const& text) {
			if (!h)
				return;
			DWORD mode, written;
			if (::GetConsoleMode(h, &mode)) {
				::WriteConsoleW(h, text.c_str(), static_cast<DWORD>(text.size()), &written, nullptr);
				return;
			}
			auto utf8 = ToUtf8(text);
			::WriteFile(h, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
		}

	public:
		static std::string ToUtf8(std::wstring_view text) {
			if (text.empty())
				return {};
			int size = ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
			std::string result(size, '\0');
			::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
			return result;
		}

	private:
		HANDLE m_Out{}, m_Err{};
		bool m_Attached{ false };
	};

	std::wstring SystemMessage(DWORD code) {
		wchar_t text[256]{};
		if (!::FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, text, _countof(text), nullptr))
			swprintf_s(text, L"error %u", code);
		std::wstring result(text);
		while (!result.empty() && (result.back() == L'\r' || result.back() == L'\n' || result.back() == L' ' || result.back() == L'.'))
			result.pop_back();
		return result;
	}

	// writes the bytes to a file, making its folder if it isn't there
	bool WriteFileBytes(std::wstring const& path, std::string_view bytes, std::wstring& error) {
		std::error_code ec;
		fs::create_directories(fs::path(path).parent_path(), ec);
		HANDLE file = ::CreateFile(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE) {
			error = SystemMessage(::GetLastError());
			return false;
		}
		DWORD written = 0;
		bool ok = ::WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) && written == bytes.size();
		if (!ok)
			error = SystemMessage(::GetLastError());
		::CloseHandle(file);
		return ok;
	}

	// a table as CSV, UTF-8 with a byte order mark (which is how Excel knows it is UTF-8), like Export in the program
	bool WriteCsv(std::wstring const& path, Helpers::TableSource const& table, std::wstring& error) {
		std::vector<int> rows(table.Rows);
		for (int i = 0; i < table.Rows; i++)
			rows[i] = i;
		auto text = Helpers::TableText(table, rows, true);
		return WriteFileBytes(path, "\xEF\xBB\xBF" + Console::ToUtf8((PCWSTR)text), error);
	}

	void MakeFolder(std::wstring const& path) {
		std::error_code ec;
		fs::create_directories(fs::path(path).parent_path(), ec);
	}

	CString NameOf(ChartInfo const& info) {
		CString name;
		for (auto const* part : { &info.FirstName, &info.MiddleName, &info.LastName })
			if (!part->empty())
				name += (name.IsEmpty() ? L"" : L" ") + CString(part->c_str());
		return name;
	}

	// the program's settings as they were, so that what one chart of a settings file asks for doesn't go on to the next
	struct Defaults {
		int Zodiac{ AstroCalculator::DefaultZodiac() };
		AspectOptions Aspects{ AspectOptions::Current() };
		ChartColors Colors{ ChartColors::Current() };

		void Restore() const {
			AstroCalculator::SetDefaultZodiac(Zodiac);
			AspectOptions::Current() = Aspects;
			ChartColors::Current() = Colors;
		}
	};

	// one chart and its files; false if anything couldn't be done (what could, is)
	bool RunJob(ExportJob const& job, Console& console, bool quiet) {
		std::wstring label = job.Name.empty() ? L"" : L"[" + job.Name + L"] ";
		auto fail = [&](std::wstring const& what) {
			console.Err(L"error: " + label + what);
			return false;
		};

		// how it is worked out and drawn
		if (job.Zodiac)
			AstroCalculator::SetDefaultZodiac(*job.Zodiac);
		std::wstring error;
		if (!job.AspectSet.empty() && !AspectOptions::Current().Load(job.AspectSet.c_str(), error))
			return fail(job.AspectSet + L": " + error);
		if (!job.ColorSet.empty() && !ChartColors::Current().Load(job.ColorSet.c_str(), error))
			return fail(job.ColorSet + L": " + error);

		// the chart
		AstroCalculator calc;
		ChartData chart;
		std::optional<DerivedRecipe> recipe;
		CString title = job.Title.c_str();
		if (!job.ChartPath.empty()) {
			ChartFile::Loaded loaded;
			if (!ChartFile::LoadFile(job.ChartPath.c_str(), loaded, error))
				return fail(job.ChartPath + L": " + error);
			for (auto const& source : loaded.Unlinked)
				console.Err(L"warning: " + label + job.ChartPath + L": the chart it was made from wasn't found (" + source + L"); the copy kept in the file is used");
			if (loaded.Derived) {
				chart = DerivedCharts::Build(calc, loaded.Recipe);
				recipe = std::move(loaded.Recipe);
			}
			else {
				chart = std::move(loaded.Chart);
				calc.Calculate(chart);
			}
			if (title.IsEmpty())
				title = fs::path(job.ChartPath).stem().c_str();
		}
		else {
			chart = job.Chart;
			if (job.Now) {
				auto& info = chart.Info();
				info.Time = DateTime::Now();
				int offset = info.TimeZone.OffsetUT;
				TimeZones::UtToLocal(info.Time, info.TimeZone, &offset);
				info.TimeZone.OffsetUT = offset;
			}
			calc.Calculate(chart);
		}
		if (title.IsEmpty())
			title = NameOf(chart.Info());
		if (title.IsEmpty())
			title = job.Name.empty() ? L"Chart" : job.Name.c_str();		// (the name of its sections in a settings file)

		// the bodies the wheel options add, and the Part of Fortune, as a chart's tab has them (CChartView::SyncExtraBodies and
		// SyncPartOfFortune); a chart saved again leaves them out
		std::set<Planet> added;
		if (!recipe) {
			auto options = WheelOptions::Current();
			auto& planets = chart.AllPlanets();
			for (int i = 0; i < static_cast<int>(Planet::NumPlanets); i++) {
				auto planet = static_cast<Planet>(i);
				if (WheelOptions::IsExtra(planet) && options.WantsExtra(planet) && std::ranges::find(planets, planet, &PlanetPosition::Planet) == planets.end()) {
					planets.push_back(calc.CalcPlanet(planet, chart.Info().Time, chart.Harmonic()));
					added.insert(planet);
				}
			}
		}
		if (job.PartOfFortune.value_or(AppSettings::Get().ShowPartOfFortune() != 0)) {
			auto& planets = chart.AllPlanets();
			if (std::ranges::find(planets, Planet::PartOfFortune, &PlanetPosition::Planet) == planets.end()) {
				chart.AddPlanets({ Planet::PartOfFortune });
				chart.UpdatePartOfFortune(&calc);
			}
		}
		auto aspects = AspectCalculator(AspectOptions::Current().Chart).Calculate(chart.AllPlanets());
		auto lines = ChartExport::DescriptionLines(chart, AstroCalculator::DefaultZodiac());

		// the chart analysis, if a file wants it
		std::optional<std::vector<AnalysisReport::Section>> sections;
		auto analysis = [&]() -> std::vector<AnalysisReport::Section> const& {
			if (!sections) {
				ChartAnalysisOptions options;
				options.Rulers = AppSettings::Get().ChartAnalysisModernRulers() ? RulerSystem::Modern : RulerSystem::Traditional;
				options.Weighted = AppSettings::Get().ChartAnalysisWeighted() != 0;
				auto result = ChartAnalysis::Run(chart, AspectCalculator(AspectOptions::Current().Chart), options);
				sections = AnalysisReport::Build(chart, result, options);
			}
			return *sections;
		};
		auto reportTitle = L"Chart Analysis: " + title;
		// the wheel on white, for paper and reports
		auto paperWheel = [&](int size) {
			return ChartExport::RenderWheel(chart, aspects, size, false, true);
		};

		bool ok = true;
		for (auto const& output : job.Outputs) {
			auto const& path = output.Path;
			error.clear();
			bool done = false;
			switch (output.Kind) {
				case ExportKind::Wheel:
					MakeFolder(path);
					if (auto image = ChartExport::RenderWheel(chart, aspects, job.Size, job.Dark, false))
						done = ChartImage::SavePng(image, path.c_str(), error);
					else
						error = L"the chart could not be drawn";
					break;

				case ExportKind::Sheet: {
					Printing::ChartSheet sheet;
					sheet.Title = title;
					sheet.Lines = lines;
					if (auto image = paperWheel(2400))
						sheet.Wheel = ChartImage::ToDib(image);
					sheet.Planets = ChartExport::PlanetsTable(chart);
					sheet.Houses = ChartExport::HousesTable(chart);
					auto document = Printing::MakeChartDocument(std::move(sheet));
					MakeFolder(path);
					done = Printing::PrintToFile(*document, job.PdfPrinter.c_str(), path.c_str(), error);
					break;
				}

				case ExportKind::ReportPdf: {
					std::vector<BYTE> wheel;
					if (auto image = paperWheel(2400))
						wheel = ChartImage::ToDib(image);
					auto document = Printing::MakeReportDocument(AnalysisReport::ToReport(analysis(), reportTitle, lines, std::move(wheel)));
					MakeFolder(path);
					done = Printing::PrintToFile(*document, job.PdfPrinter.c_str(), path.c_str(), error);
					break;
				}

				case ExportKind::Report: {
					std::vector<BYTE> png;
					if (auto image = paperWheel(ChartImage::DefaultSize))
						png = ChartImage::EncodePng(image);
					auto html = AnalysisReport::ToHtml(analysis(), reportTitle, lines, png);
					done = WriteFileBytes(path, "\xEF\xBB\xBF" + Console::ToUtf8((PCWSTR)html), error);
					break;
				}

				case ExportKind::Positions: done = WriteCsv(path, ChartExport::PositionsTable(chart), error); break;
				case ExportKind::Houses: done = WriteCsv(path, ChartExport::CuspsTable(chart), error); break;
				case ExportKind::Aspects: done = WriteCsv(path, ChartExport::AspectsTable(aspects), error); break;
				case ExportKind::Midpoints: done = WriteCsv(path, ChartExport::MidpointsTable(chart), error); break;
				case ExportKind::Parts: done = WriteCsv(path, ChartExport::PartsTable(chart, AspectOptions::Current().Chart), error); break;
				case ExportKind::Analysis: done = WriteCsv(path, AnalysisReport::ToTable(analysis()), error); break;

				case ExportKind::Chart: {
					MakeFolder(path);
					// a file of its own: an id of its own (unless it is written over the file it came from)
					bool same = !job.ChartPath.empty() && _wcsicmp(fs::path(job.ChartPath).lexically_normal().c_str(), fs::path(path).lexically_normal().c_str()) == 0;
					if (recipe) {
						auto copy = *recipe;
						if (!same)
							copy.Id = Project::NewId();
						done = ChartFile::SaveDerived(copy, path.c_str(), error);
					}
					else {
						auto copy = chart;
						for (auto planet : added)
							copy.RemovePlanets({ planet });
						if (!same || copy.FileId().empty())
							copy.SetFileId(Project::NewId());
						done = ChartFile::Save(copy, path.c_str(), error);
					}
					break;
				}
			}
			if (done) {
				if (!quiet)
					console.Out(L"wrote " + path);
			}
			else {
				fail(path + L": " + (error.empty() ? std::wstring(L"could not be written") : error));
				ok = false;
			}
		}
		return ok;
	}
}

bool CommandLine::IsCommand(std::vector<std::wstring> const& args) {
	return ExportCommand::IsExportCommand(args);
}

int CommandLine::Run(std::vector<std::wstring> const& args) {
	Console console;
	ExportRequest request;
	std::wstring error;
	if (!ExportCommand::Parse(args, request, error)) {
		console.Err(L"error: " + error);
		console.Err(L"(AstroStudio.exe --help says what can be given)");
		return 2;
	}
	if (request.Help) {
		console.Out(ExportCommand::Usage());
		if (request.Jobs.empty())
			return 0;
	}

	Defaults defaults;
	bool ok = true;
	for (auto const& job : request.Jobs) {
		defaults.Restore();
		ok = RunJob(job, console, request.Quiet) && ok;
	}
	defaults.Restore();
	return ok ? 0 : 1;
}
