// ExportCommand (AstroStudio/ExportJob.cpp, built into the tests like ChartFile.cpp): reading the command line and the settings
// file of an export from the command line - the chart, the files to write, and what is wrong when something is.
#include "TestCommon.h"
#include "ExportJob.h"
#include "ChartFile.h"
#include <filesystem>
#include <fstream>
#include <random>

namespace fs = std::filesystem;

namespace {
	std::string Narrow(std::wstring const& text) {
		std::string result;
		for (auto ch : text)
			result += ch < 128 ? (char)ch : '?';
		return result;
	}

	struct TempFolder {
		fs::path Path;
		TempFolder() {
			std::random_device random;
			Path = fs::temp_directory_path() / (L"astro export test " + std::to_wstring(random()) + L"_" + std::to_wstring(random()));
			fs::create_directories(Path);
		}
		~TempFolder() {
			std::error_code error;
			fs::remove_all(Path, error);
		}
		fs::path operator/(std::wstring const& relative) const {
			return Path / relative;
		}
	};

	void Write(fs::path const& path, std::string const& text) {
		std::ofstream(path, std::ios::binary) << text;
	}

	ExportRequest ParseOk(std::vector<std::wstring> const& args) {
		ExportRequest request;
		std::wstring error;
		bool ok = ExportCommand::Parse(args, request, error);
		INFO(Narrow(error));
		REQUIRE(ok);
		return request;
	}

	std::wstring ParseError(std::vector<std::wstring> const& args) {
		ExportRequest request;
		std::wstring error;
		REQUIRE_FALSE(ExportCommand::Parse(args, request, error));
		REQUIRE_FALSE(error.empty());
		return error;
	}

	bool Contains(std::wstring const& text, std::wstring const& part) {
		return text.find(part) != std::wstring::npos;
	}
}

TEST_CASE("Coordinates as they are written by hand", "[Export]") {
	double value = 0;
	CHECK(ExportCommand::ParseCoordinate(L"32.08", true, value));
	CHECK(value == Approx(32.08));
	CHECK(ExportCommand::ParseCoordinate(L"-33.87", true, value));
	CHECK(value == Approx(-33.87));
	CHECK(ExportCommand::ParseCoordinate(L"32.08N", true, value));
	CHECK(value == Approx(32.08));
	CHECK(ExportCommand::ParseCoordinate(L"33.87s", true, value));
	CHECK(value == Approx(-33.87));
	CHECK(ExportCommand::ParseCoordinate(L"32N05", true, value));
	CHECK(value == Approx(32 + 5 / 60.0));
	CHECK(ExportCommand::ParseCoordinate(L"118W14'30", false, value));
	CHECK(value == Approx(-(118 + 14 / 60.0 + 30 / 3600.0)));
	CHECK(ExportCommand::ParseCoordinate(L" 74 W 00 ", false, value));
	CHECK(value == Approx(-74));
	CHECK(ExportCommand::ParseCoordinate(L"151.2E", false, value));
	CHECK(value == Approx(151.2));

	CHECK_FALSE(ExportCommand::ParseCoordinate(L"95", true, value));			// past the pole
	CHECK_FALSE(ExportCommand::ParseCoordinate(L"181", false, value));
	CHECK_FALSE(ExportCommand::ParseCoordinate(L"32E05", true, value));		// a longitude's letter for a latitude
	CHECK_FALSE(ExportCommand::ParseCoordinate(L"-32N", true, value));		// a sign and a letter
	CHECK_FALSE(ExportCommand::ParseCoordinate(L"32.5N10", true, value));		// decimals and minutes
	CHECK_FALSE(ExportCommand::ParseCoordinate(L"32N61", true, value));
	CHECK_FALSE(ExportCommand::ParseCoordinate(L"north", true, value));
	CHECK_FALSE(ExportCommand::ParseCoordinate(L"", true, value));
}

TEST_CASE("What a file is by its extension", "[Export]") {
	CHECK(ExportCommand::KindOfFile(L"a.PNG") == ExportKind::Wheel);
	CHECK(ExportCommand::KindOfFile(L"a.pdf") == ExportKind::Sheet);
	CHECK(ExportCommand::KindOfFile(L"a.htm") == ExportKind::Report);
	CHECK(ExportCommand::KindOfFile(L"a.csv") == ExportKind::Positions);
	CHECK(ExportCommand::KindOfFile(L"a.chart") == ExportKind::Chart);
	CHECK_FALSE(ExportCommand::KindOfFile(L"a.docx"));
}

TEST_CASE("Whether the program was started to export", "[Export]") {
	CHECK(ExportCommand::IsExportCommand({ L"--help" }));
	CHECK(ExportCommand::IsExportCommand({ L"/?" }));
	CHECK(ExportCommand::IsExportCommand({ L"--chart", L"a.chart" }));
	CHECK_FALSE(ExportCommand::IsExportCommand({}));
	CHECK_FALSE(ExportCommand::IsExportCommand({ L"something.chart" }));
	auto args = ExportCommand::SplitCommandLine(LR"(--name "Jane Doe" --wheel "C:\My Charts\jane.png")");
	REQUIRE(args.size() == 4);
	CHECK(args[1] == L"Jane Doe");
	CHECK(args[3] == LR"(C:\My Charts\jane.png)");
}

TEST_CASE("A chart from its details on the command line", "[Export]") {
	auto request = ParseOk({ L"--name", L"Jane Mary Doe", L"--date", L"1990-05-17", L"--time", L"14:30", L"--zone", L"+03:00",
		L"--lat", L"32N05", L"--lon=34.78E", L"--city", L"Tel Aviv", L"--house-system", L"Placidus", L"--harmonic", L"5",
		L"--wheel", L"out.png", L"--aspects", L"a.csv", L"--export", L"sheet.pdf", L"--size", L"800", L"--dark", L"--zodiac", L"lahiri" });
	REQUIRE(request.Jobs.size() == 1);
	auto const& job = request.Jobs[0];
	CHECK(job.ChartPath.empty());
	auto const& info = job.Chart.Info();
	CHECK(info.FirstName == L"Jane Mary");
	CHECK(info.LastName == L"Doe");
	CHECK(info.City == L"Tel Aviv");
	CHECK(info.Latitude == Approx(32 + 5 / 60.0));
	CHECK(info.Longitude == Approx(34.78));
	CHECK(info.TimeZone.Name.empty());
	CHECK(info.TimeZone.OffsetUT == 180);
	// 14:30 at UTC+3 is 11:30 UT
	long year, month, day, hour, minute;
	double second;
	info.Time.Get(year, month, day, hour, minute, second);
	CHECK(year == 1990);
	CHECK(month == 5);
	CHECK(day == 17);
	CHECK(hour == 11);
	CHECK(minute == 30);
	CHECK(job.Chart.GetHouseSystem() == HouseSystem::Placidus);
	CHECK(job.Chart.Harmonic() == 5);

	REQUIRE(job.Outputs.size() == 3);
	CHECK(job.Outputs[0].Kind == ExportKind::Wheel);
	CHECK(fs::path(job.Outputs[0].Path).is_absolute());
	CHECK(fs::path(job.Outputs[0].Path).filename() == L"out.png");
	CHECK(job.Outputs[1].Kind == ExportKind::Aspects);
	CHECK(job.Outputs[2].Kind == ExportKind::Sheet);
	CHECK(job.Size == 800);
	CHECK(job.Dark);
	REQUIRE(job.Zodiac);
	CHECK(*job.Zodiac == Zodiac::Lahiri);
}

TEST_CASE("A Windows zone, UTC and no zone at all", "[Export]") {
	auto request = ParseOk({ L"--date", L"2024-07-01", L"--zone", L"Eastern Standard Time", L"--lat", L"40.7", L"--lon", L"-74", L"--wheel", L"x.png" });
	CHECK(request.Jobs[0].Chart.Info().TimeZone.Name == L"Eastern Standard Time");
	CHECK(request.Jobs[0].Chart.Info().TimeZone.OffsetUT == -240);		// (summer time)

	request = ParseOk({ L"--date", L"2024-07-01", L"--zone", L"utc", L"--lat", L"40.7", L"--lon", L"-74", L"--wheel", L"x.png" });
	CHECK(request.Jobs[0].Chart.Info().TimeZone.Name.empty());
	CHECK(request.Jobs[0].Chart.Info().TimeZone.OffsetUT == 0);

	// this computer's
	request = ParseOk({ L"--date", L"2024-07-01", L"--lat", L"40.7", L"--lon", L"-74", L"--wheel", L"x.png" });
	DYNAMIC_TIME_ZONE_INFORMATION machine{};
	::GetDynamicTimeZoneInformation(&machine);
	CHECK(request.Jobs[0].Chart.Info().TimeZone.Name == machine.TimeZoneKeyName);
}

TEST_CASE("Now: the moment the export runs", "[Export]") {
	auto request = ParseOk({ L"--now", L"--lat", L"51.5", L"--lon", L"-0.12", L"--zone", L"GMT Standard Time", L"--report", L"r.html" });
	CHECK(request.Jobs[0].Now);
	CHECK(request.Jobs[0].Outputs[0].Kind == ExportKind::Report);
}

TEST_CASE("What is wrong with a command line", "[Export]") {
	CHECK(Contains(ParseError({ L"--frobnicate" }), L"is not an option"));
	CHECK(Contains(ParseError({ L"--wheel" }), L"needs a value"));
	CHECK(Contains(ParseError({ L"jane.chart" }), L"is not an option"));
	CHECK(Contains(ParseError({ L"--dark=1" }), L"takes no value"));
	CHECK(Contains(ParseError({ L"--date", L"1990-05-17", L"--lat", L"32", L"--lon", L"34" }), L"nothing to write"));
	CHECK(Contains(ParseError({ L"--wheel", L"x.png" }), L"which chart"));
	CHECK(Contains(ParseError({ L"--lat", L"32", L"--lon", L"34", L"--wheel", L"x.png" }), L"--date"));
	CHECK(Contains(ParseError({ L"--date", L"1990-05-17", L"--wheel", L"x.png" }), L"--lat"));
	// a problem with a detail names the option, not the key of a chart file
	auto error = ParseError({ L"--date", L"1990-02-30", L"--lat", L"32", L"--lon", L"34", L"--wheel", L"x.png" });
	CHECK(error.starts_with(L"--date"));
	error = ParseError({ L"--date", L"1990-02-01", L"--time", L"25:61", L"--lat", L"32", L"--lon", L"34", L"--wheel", L"x.png" });
	CHECK(error.starts_with(L"--time"));
	error = ParseError({ L"--date", L"1990-02-01", L"--house-system", L"Nonsense", L"--lat", L"32", L"--lon", L"34", L"--wheel", L"x.png" });
	CHECK(error.starts_with(L"--house-system"));
	CHECK(Contains(ParseError({ L"--date", L"1990-02-01", L"--zone", L"Nowhere Time", L"--lat", L"32", L"--lon", L"34", L"--wheel", L"x.png" }), L"--zone"));
	CHECK(Contains(ParseError({ L"--date", L"1990-02-01", L"--lat", L"32", L"--lon", L"200", L"--wheel", L"x.png" }), L"--lon"));
	CHECK(Contains(ParseError({ L"--chart", L"a.chart", L"--export", L"a.docx" }), L"--export"));
	CHECK(Contains(ParseError({ L"--chart", L"a.chart", L"--wheel", L"a.png", L"--size", L"5" }), L"--size"));
	CHECK(Contains(ParseError({ L"--chart", L"a.chart", L"--wheel", L"a.png", L"--zodiac", L"Martian" }), L"Lahiri"));

	ExportRequest request;
	std::wstring message;
	CHECK(ExportCommand::Parse({ L"--help" }, request, message));
	CHECK(request.Help);
}

TEST_CASE("A settings file with several charts", "[Export]") {
	TempFolder folder;
	Write(folder / L"jobs.ini",
		"; two charts and one from a file\n"
		"[Smith.Export]\n"
		"Wheel=out\\smith.png\n"
		"Positions=smith.csv\n"
		"Title=Mr Smith\n"
		"Size=1000\n"
		"[Smith.Person]\n"
		"FirstName=John\n"
		"LastName=Smith\n"
		"[Smith.Time]\n"
		"Date=1975-11-02\n"
		"Time=6:15 am\n"
		"TimeZone=Eastern Standard Time\n"
		"[Smith.Location]\n"
		"Latitude=40N43\n"
		"Longitude=74W00\n"
		"[Smith.Chart]\n"
		"HouseSystem=Equal / Whole Sign\n"
		"\n"
		"[Fixed.Export]\n"
		"Report-Pdf=fixed.pdf\n"
		"Dark=yes\n"
		"Zodiac=Fagan/Bradley\n"
		"[Fixed.Time]\n"
		"Date=2000-01-01\n"
		"UtOffset=+05:30\n"
		"[Fixed.Location]\n"
		"Latitude=19.07\n"
		"Longitude=72.88\n"
		"\n"
		"[Filed.Export]\n"
		"Chart=charts\\jane.chart\n"
		"Save=copy.chart\n");

	auto request = ParseOk({ L"--config", (folder / L"jobs.ini").wstring(), L"--quiet", L"--size", L"1200" });
	CHECK(request.Quiet);
	REQUIRE(request.Jobs.size() == 3);

	auto const& smith = request.Jobs[0];
	CHECK(smith.Name == L"Smith");
	CHECK(smith.Title == L"Mr Smith");
	CHECK(smith.Size == 1200);		// (the command line wins)
	REQUIRE(smith.Outputs.size() == 2);
	CHECK(fs::path(smith.Outputs[0].Path) == (folder / L"out" / L"smith.png").lexically_normal());
	CHECK(fs::path(smith.Outputs[1].Path) == (folder / L"smith.csv").lexically_normal());
	CHECK(smith.Chart.Info().LastName == L"Smith");
	CHECK(smith.Chart.Info().Latitude == Approx(40 + 43 / 60.0));
	CHECK(smith.Chart.Info().Longitude == Approx(-74));
	CHECK(smith.Chart.Info().TimeZone.OffsetUT == -300);		// (after summer time ended)
	CHECK(smith.Chart.GetHouseSystem() == HouseSystem::EqualWholeSign);

	auto const& fixed = request.Jobs[1];
	CHECK(fixed.Name == L"Fixed");
	CHECK(fixed.Dark);
	CHECK(*fixed.Zodiac == Zodiac::FaganBradley);
	CHECK(fixed.Outputs[0].Kind == ExportKind::ReportPdf);
	CHECK(fixed.Chart.Info().TimeZone.OffsetUT == 330);
	CHECK(fixed.Chart.Info().TimeZone.Name.empty());

	auto const& filed = request.Jobs[2];
	CHECK(fs::path(filed.ChartPath) == (folder / L"charts" / L"jane.chart").lexically_normal());
	CHECK(filed.Outputs[0].Kind == ExportKind::Chart);

	// the details of one chart can't go with a file of three
	CHECK(Contains(ParseError({ L"--config", (folder / L"jobs.ini").wstring(), L"--wheel", L"x.png" }), L"one chart"));
}

TEST_CASE("What is wrong with a settings file", "[Export]") {
	TempFolder folder;
	auto path = (folder / L"bad.ini").wstring();

	Write(path, "[Chart]\nHouseSystem=Koch\n");
	CHECK(Contains(ParseError({ L"--config", path }), L"no [Export] section"));

	Write(path, "[Export]\nWheel=a.png\nColour=red\n[Location]\nLatitude=1\nLongitude=2\n[Time]\nDate=2000-01-01\n");
	auto error = ParseError({ L"--config", path });
	CHECK(Contains(error, L"[Export] Colour (line 3)"));

	Write(path, "[Export]\nWheel=a.png\n");
	CHECK(Contains(ParseError({ L"--config", path }), L"needs a Chart"));

	Write(path, "[Export]\nWheel=a.png\n[Location]\nLatitude=1\nLongitude=2\n[Time]\nDate=2000-13-01\n");
	CHECK(Contains(ParseError({ L"--config", path }), L"[Time] Date (line 7)"));

	Write(path, "[Export]\nWheel=a.png\n[Location]\nLatitude=1\nLongitude=2\n[Time]\nDate=2000-01-01\nTimeZone=Nowhere\n");
	CHECK(Contains(ParseError({ L"--config", path }), L"[Time] TimeZone (line 8)"));

	Write(path, "[Export]\nSize=huge\nWheel=a.png\n");
	CHECK(Contains(ParseError({ L"--config", path }), L"[Export] Size (line 2)"));

	// one chart: the command line can add to it and change it
	Write(path, "[Export]\nWheel=a.png\n[Location]\nLatitude=1\nLongitude=2\n[Time]\nDate=2000-01-01\nTimeZone=UTC\n");
	auto request = ParseOk({ L"--config", path, L"--date", L"2001-02-03", L"--aspects", L"x.csv" });
	REQUIRE(request.Jobs.size() == 1);
	CHECK(request.Jobs[0].Outputs.size() == 2);
	long year, month, day, hour, minute;
	double second;
	request.Jobs[0].Chart.Info().Time.Get(year, month, day, hour, minute, second);
	CHECK(year == 2001);
	CHECK(hour == 12);		// (noon: no time given)
}

TEST_CASE("A chart file with some of its details changed", "[Export]") {
	TempFolder folder;
	auto path = folder / L"jane.chart";
	ChartData chart;
	chart.AddPlanets(std::vector<Planet>{ Planet::Sun, Planet::Moon });
	chart.SetHouseSystem(HouseSystem::Placidus);
	chart.SetFileId(L"6c4d1b3c-0000-4000-8000-000000000001");
	auto& info = chart.Info();
	info.FirstName = L"Jane";
	info.Time = DateTime(1990, 5, 17, 11, 30, 0);
	info.TimeZone.OffsetUT = 180;
	info.Latitude = 32;
	info.Longitude = 34.8;
	std::wstring error;
	REQUIRE(ChartFile::Save(chart, path.c_str(), error));

	// as it is: read when the export runs
	auto request = ParseOk({ L"--chart", path.wstring(), L"--wheel", L"x.png" });
	CHECK(request.Jobs[0].ChartPath == path.lexically_normal().wstring());

	// relocated by hand: a new chart, named after the file
	request = ParseOk({ L"--chart", path.wstring(), L"--lat", L"40", L"--lon", L"-74", L"--wheel", L"x.png" });
	auto const& job = request.Jobs[0];
	CHECK(job.ChartPath.empty());
	CHECK(job.Title == L"jane");
	CHECK(job.Chart.Info().FirstName == L"Jane");
	CHECK(job.Chart.Info().Latitude == Approx(40));
	CHECK(job.Chart.FileId().empty());
	CHECK(job.Chart.GetHouseSystem() == HouseSystem::Placidus);
	CHECK(job.Chart.Info().Time.Julian() == Approx(info.Time.Julian()));

	// a derived chart's details are its sources'
	Write(folder / L"composite.chart", "[Derived]\nVersion=1\nKind=Composite\n");
	CHECK(Contains(ParseError({ L"--chart", (folder / L"composite.chart").wstring(), L"--lat", L"1", L"--wheel", L"x.png" }), L"worked out from others"));
}
