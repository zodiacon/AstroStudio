#include "pch.h"
#include "ExportJob.h"
#include "ChartFile.h"
#include "TimeZones.h"
#include "AstroCalculator.h"
#include <IniDocument.h>
#include <filesystem>
#include <shellapi.h>

namespace fs = std::filesystem;

namespace {
	// names match regardless of case, spaces, dashes and slashes ("House-System", "Fagan/Bradley")
	std::wstring Normalize(std::wstring_view text) {
		std::wstring result;
		for (auto ch : text)
			if (ch != L' ' && ch != L'\t' && ch != L'-' && ch != L'_' && ch != L'/')
				result += (wchar_t)towlower(ch);
		return result;
	}

	bool Same(std::wstring_view a, std::wstring_view b) {
		return a.size() == b.size() && _wcsnicmp(a.data(), b.data(), a.size()) == 0;
	}

	std::wstring Trim(std::wstring_view text) {
		size_t start = 0, end = text.size();
		while (start < end && iswspace(text[start]))
			start++;
		while (end > start && iswspace(text[end - 1]))
			end--;
		return std::wstring(text.substr(start, end - start));
	}

	struct KindKey {
		PCWSTR Name;
		ExportKind Kind;
	};
	const KindKey Kinds[] = {
		{ L"wheel", ExportKind::Wheel }, { L"pdf", ExportKind::Sheet }, { L"report", ExportKind::Report }, { L"report-pdf", ExportKind::ReportPdf },
		{ L"positions", ExportKind::Positions }, { L"houses", ExportKind::Houses }, { L"aspects", ExportKind::Aspects },
		{ L"midpoints", ExportKind::Midpoints }, { L"parts", ExportKind::Parts }, { L"analysis", ExportKind::Analysis }, { L"save", ExportKind::Chart },
	};

	// an option that is a detail of the chart, and where it goes in the chart's sections
	struct DetailOption {
		PCWSTR Option;
		PCWSTR Section, Key;
	};
	const DetailOption Details[] = {
		{ L"first", L"Person", L"FirstName" }, { L"middle", L"Person", L"MiddleName" }, { L"last", L"Person", L"LastName" }, { L"type", L"Person", L"Type" },
		{ L"date", L"Time", L"Date" }, { L"time", L"Time", L"Time" },
		{ L"lat", L"Location", L"Latitude" }, { L"latitude", L"Location", L"Latitude" }, { L"lon", L"Location", L"Longitude" }, { L"longitude", L"Location", L"Longitude" },
		{ L"city", L"Location", L"City" }, { L"state", L"Location", L"State" }, { L"country", L"Location", L"Country" }, { L"elevation", L"Location", L"Elevation" },
		{ L"house-system", L"Chart", L"HouseSystem" }, { L"harmonic", L"Chart", L"Harmonic" }, { L"bodies", L"Chart", L"Planets" },
	};

	// a value given on the command line for a key of the chart's sections
	struct Override {
		std::wstring Section, Key, Value;
		std::wstring Option;		// "--date", for the messages
	};

	// what the command line says, before it is put together with a settings file
	struct Arguments {
		std::wstring Config;
		std::wstring ChartPath, Title;
		bool Now{ false };
		std::vector<Override> Overrides;
		std::vector<ExportOutput> Outputs;
		std::optional<int> Size;
		std::optional<bool> Dark, PartOfFortune;
		std::optional<int> Zodiac;
		std::wstring AspectSet, ColorSet, PdfPrinter;

		bool HasChartPart() const {
			return !ChartPath.empty() || !Title.empty() || Now || !Overrides.empty() || !Outputs.empty();
		}
	};

	std::wstring Absolute(std::wstring const& path, fs::path const& folder = {}) {
		fs::path p(path);
		if (!p.is_absolute())
			p = folder.empty() ? fs::absolute(p) : folder / p;
		return p.lexically_normal().wstring();
	}

	bool ParseZodiac(std::wstring const& text, int& zodiac) {
		auto wanted = Normalize(text);
		if (wanted == L"tropical") {
			zodiac = Zodiac::Tropical;
			return true;
		}
		for (int candidate : Zodiac::Offered) {
			auto name = Zodiac::Name(candidate);
			if (Normalize(std::wstring(name.begin(), name.end())) == wanted || wanted == std::to_wstring(candidate)) {
				zodiac = candidate;
				return true;
			}
		}
		return false;
	}

	std::wstring ZodiacChoices() {
		std::wstring text = L"Tropical";
		for (int candidate : Zodiac::Offered)
			if (candidate != Zodiac::Tropical) {
				auto name = Zodiac::Name(candidate);
				text += L", " + std::wstring(name.begin(), name.end());
			}
		return text;
	}

	bool ParseSize(std::wstring const& text, int& size) {
		wchar_t* end = nullptr;
		long value = wcstol(text.c_str(), &end, 10);
		if (text.empty() || *end || value < 100 || value > 10000)
			return false;
		size = static_cast<int>(value);
		return true;
	}

	bool ParseBool(std::wstring const& text, bool& value) {
		auto t = Normalize(text);
		if (t == L"1" || t == L"true" || t == L"yes" || t == L"on") {
			value = true;
			return true;
		}
		if (t == L"0" || t == L"false" || t == L"no" || t == L"off") {
			value = false;
			return true;
		}
		return false;
	}

	std::wstring FormatDegrees(double value) {
		wchar_t text[32];
		swprintf_s(text, L"%.9f", value);
		return text;
	}

	// The zone of a chart, as written by hand: a Windows zone, an IANA one ("Europe/London"), UTC, or an offset ("+05:30"). Sets
	// [Time] TimeZone and UtOffset; false if it is none of these.
	bool SetZone(IniDocument& ini, std::wstring const& section, std::wstring const& text) {
		auto value = Trim(text);
		auto n = Normalize(value);
		if (n == L"utc" || n == L"ut" || n == L"gmt" || n == L"z") {
			ini.SetString(section, L"TimeZone", L"");
			ini.SetString(section, L"UtOffset", L"+00:00");
			return true;
		}
		if (auto known = TimeZones::Find(value)) {
			ini.SetString(section, L"TimeZone", known->Key);
			ini.Remove(section, L"UtOffset");		// (the zone's own rules say what it was then)
			return true;
		}
		if (value.find(L'/') != std::wstring::npos) {
			if (auto key = TimeZones::WindowsKeyFromIana(value); !key.empty()) {
				ini.SetString(section, L"TimeZone", key);
				ini.Remove(section, L"UtOffset");
				return true;
			}
		}
		int minutes;
		if (!value.empty() && (value[0] == L'+' || value[0] == L'-') && TimeZones::ParseOffset(value.c_str(), minutes)) {
			ini.SetString(section, L"TimeZone", L"");
			ini.SetString(section, L"UtOffset", (PCWSTR)TimeZones::FormatOffset(minutes));
			return true;
		}
		return false;
	}

	// the keys an [Export] section can have, besides the outputs
	const PCWSTR ExportKeys[] = { L"Chart", L"Title", L"Now", L"Size", L"Dark", L"Zodiac", L"PartOfFortune", L"AspectSet", L"ColorSet", L"PdfPrinter" };

	struct JobReader {
		IniDocument& Ini;
		std::wstring Prefix;		// "Smith." or ""
		fs::path Folder;			// of the settings file (relative paths); empty: the current folder
		std::wstring& Error;

		bool Problem(std::wstring const& section, std::wstring const& key, std::wstring const& what) const {
			Error = L"[" + section + L"] " + key;
			if (int line = Ini.LineOf(section, key))
				Error += L" (line " + std::to_wstring(line) + L")";
			Error += L": " + what;
			return false;
		}

		// the [<prefix>Export] section
		bool ReadExport(ExportJob& job) {
			auto section = Prefix + L"Export";
			for (auto const& key : Ini.Keys(section)) {
				auto value = Ini.GetString(section, key);
				auto kind = std::ranges::find_if(Kinds, [&](auto const& k) { return Normalize(k.Name) == Normalize(key); });
				if (kind != std::end(Kinds)) {
					if (value.empty())
						return Problem(section, key, L"needs the path of the file to write");
					job.Outputs.push_back({ kind->Kind, Absolute(value, Folder) });
					continue;
				}
				if (Same(key, L"Chart"))
					job.ChartPath = value.empty() ? L"" : Absolute(value, Folder);
				else if (Same(key, L"Title"))
					job.Title = value;
				else if (Same(key, L"Now")) {
					if (!ParseBool(value, job.Now))
						return Problem(section, key, L"must be true or false");
				}
				else if (Same(key, L"Size")) {
					if (!ParseSize(value, job.Size))
						return Problem(section, key, L"must be a whole number of pixels from 100 to 10000");
				}
				else if (Same(key, L"Dark")) {
					if (!ParseBool(value, job.Dark))
						return Problem(section, key, L"must be true or false");
				}
				else if (Same(key, L"Zodiac")) {
					int zodiac;
					if (!ParseZodiac(value, zodiac))
						return Problem(section, key, L"'" + value + L"' is not a zodiac; use one of " + ZodiacChoices());
					job.Zodiac = zodiac;
				}
				else if (Same(key, L"PartOfFortune")) {
					bool on;
					if (!ParseBool(value, on))
						return Problem(section, key, L"must be true or false");
					job.PartOfFortune = on;
				}
				else if (Same(key, L"AspectSet"))
					job.AspectSet = value.empty() ? L"" : Absolute(value, Folder);
				else if (Same(key, L"ColorSet"))
					job.ColorSet = value.empty() ? L"" : Absolute(value, Folder);
				else if (Same(key, L"PdfPrinter"))
					job.PdfPrinter = value;
				else {
					std::wstring known;
					for (auto const& k : Kinds)
						known += std::wstring(known.empty() ? L"" : L", ") + k.Name;
					for (auto k : ExportKeys)
						known += std::wstring(L", ") + k;
					return Problem(section, key, L"is not a key of an export section (they are " + known + L")");
				}
			}
			return true;
		}

		// what the user wrote by hand in a chart's sections, as the chart file reader wants it: a zone it knows, decimal degrees
		bool Tidy(bool zoneGiven) {
			auto time = Prefix + L"Time", location = Prefix + L"Location";
			if (auto zone = Ini.Get(time, L"TimeZone"); zone && !zone->empty() && !TimeZones::Find(*zone)) {
				std::wstring value = *zone;
				int line = Ini.LineOf(time, L"TimeZone");
				if (!SetZone(Ini, time, value) && !Ini.Has(time, L"UtOffset")) {
					Error = L"[" + time + L"] TimeZone" + (line ? L" (line " + std::to_wstring(line) + L")" : L"") + L": '" + value +
						L"' is not a time zone (use a Windows time zone name, an IANA one like Europe/London, UTC, or an offset like +05:30)";
					return false;
				}
			}
			if (!zoneGiven && !Ini.Has(time, L"TimeZone") && !Ini.Has(time, L"UtOffset"))
				Ini.SetString(time, L"TimeZone", TimeZones::Machine().Name);		// (no zone at all: this computer's)
			for (auto [key, latitude] : { std::pair{ L"Latitude", true }, std::pair{ L"Longitude", false } }) {
				auto text = Ini.Get(location, key);
				double degrees;
				if (text && !Ini.GetDouble(location, key) && ExportCommand::ParseCoordinate(*text, latitude, degrees))
					Ini.SetString(location, key, FormatDegrees(degrees));
			}
			return true;
		}
	};

	// The chart's details from the command line go into the chart's sections; the message of a problem with one of them names the
	// option rather than the key.
	bool ApplyOverrides(IniDocument& ini, std::wstring const& prefix, std::vector<Override> const& overrides, std::wstring& error) {
		for (auto const& o : overrides) {
			auto section = prefix + o.Section;
			if (o.Key == L"TimeZone") {
				if (!SetZone(ini, section, o.Value)) {
					error = o.Option + L": '" + o.Value + L"' is not a time zone (use a Windows time zone name such as \"Eastern Standard Time\", an IANA one like America/New_York, UTC, or an offset like +05:30)";
					return false;
				}
				continue;
			}
			ini.SetString(section, o.Key, o.Value);
		}
		return true;
	}

	std::wstring RenameForOption(std::wstring const& error, std::wstring const& prefix, std::vector<Override> const& overrides) {
		for (auto const& o : overrides) {
			auto name = L"[" + prefix + o.Section + L"] " + o.Key;
			if (error.compare(0, name.size(), name) == 0) {
				auto rest = error.substr(name.size());
				return o.Option + rest;
			}
		}
		return error;
	}

	bool MakeChart(ExportJob& job, IniDocument& ini, std::wstring const& prefix, std::vector<Override> const& overrides, bool zoneGiven, std::wstring& error) {
		if (!ApplyOverrides(ini, prefix, overrides, error))
			return false;
		auto timeSection = prefix + L"Time";
		if (job.Now && !ini.Has(timeSection, L"Date")) {
			// (any date will do: the moment is set when the export runs; the zone is what matters)
			ini.SetString(timeSection, L"Date", L"2000-01-01");
		}
		JobReader reader{ ini, prefix, {}, error };
		if (!reader.Tidy(zoneGiven))
			return false;
		if (!ChartFile::ReadSections(ini, prefix, job.Chart, error, false)) {
			error = RenameForOption(error, prefix, overrides);
			return false;
		}
		return true;
	}

	bool ReadArguments(std::vector<std::wstring> const& args, Arguments& a, ExportRequest& request, std::wstring& error) {
		for (size_t i = 0; i < args.size(); i++) {
			auto const& arg = args[i];
			if (arg == L"-h" || arg == L"-?" || arg == L"/?" || arg == L"/h") {
				request.Help = true;
				continue;
			}
			if (arg.size() < 3 || arg[0] != L'-' || arg[1] != L'-') {
				error = L"'" + arg + L"' is not an option (options start with --; put a value with spaces in quotes)";
				return false;
			}
			std::wstring name = arg.substr(2), value;
			bool hasValue = false;
			if (auto eq = name.find(L'='); eq != std::wstring::npos) {
				value = name.substr(eq + 1);
				name.resize(eq);
				hasValue = true;
			}
			auto option = L"--" + name;
			std::ranges::transform(name, name.begin(), towlower);
			auto flag = [&](std::optional<bool>* target, bool on) {
				if (hasValue) {
					error = option + L" takes no value";
					return false;
				}
				if (target)
					*target = on;
				return true;
			};
			if (name == L"help") {
				request.Help = true;
				continue;
			}
			if (name == L"quiet") {
				if (!flag(nullptr, true))
					return false;
				request.Quiet = true;
				continue;
			}
			if (name == L"dark" || name == L"light") {
				if (!flag(&a.Dark, name == L"dark"))
					return false;
				continue;
			}
			if (name == L"fortune" || name == L"no-fortune") {
				if (!flag(&a.PartOfFortune, name == L"fortune"))
					return false;
				continue;
			}
			if (name == L"now") {
				if (!flag(nullptr, true))
					return false;
				a.Now = true;
				continue;
			}

			// the rest take a value
			static const PCWSTR ValueOptions[] = { L"config", L"chart", L"title", L"name", L"zone", L"export", L"size", L"zodiac", L"aspect-set",
				L"color-set", L"colour-set", L"pdf-printer" };
			bool known = std::ranges::any_of(ValueOptions, [&](PCWSTR o) { return name == o; }) ||
				std::ranges::any_of(Kinds, [&](auto const& k) { return name == k.Name; }) ||
				std::ranges::any_of(Details, [&](auto const& d) { return name == d.Option; });
			if (!known) {
				error = L"'" + option + L"' is not an option this program knows (--help lists them)";
				return false;
			}
			if (!hasValue) {
				if (i + 1 >= args.size()) {
					error = option + L" needs a value";
					return false;
				}
				value = args[++i];
			}

			if (name == L"config")
				a.Config = Absolute(value);
			else if (name == L"chart")
				a.ChartPath = Absolute(value);
			else if (name == L"title")
				a.Title = value;
			else if (name == L"name") {
				// the last word is the last name
				auto full = Trim(value);
				auto space = full.find_last_of(L' ');
				a.Overrides.push_back({ L"Person", L"FirstName", space == std::wstring::npos ? full : Trim(full.substr(0, space)), option });
				a.Overrides.push_back({ L"Person", L"LastName", space == std::wstring::npos ? L"" : full.substr(space + 1), option });
			}
			else if (name == L"zone")
				a.Overrides.push_back({ L"Time", L"TimeZone", value, option });
			else if (name == L"export") {
				auto kind = ExportCommand::KindOfFile(value);
				if (!kind) {
					error = option + L": can't tell what to write from the name '" + value + L"' (use .png, .pdf, .html, .csv or .chart, or an option such as --aspects)";
					return false;
				}
				a.Outputs.push_back({ *kind, Absolute(value) });
			}
			else if (name == L"size") {
				int size;
				if (!ParseSize(value, size)) {
					error = option + L" must be a whole number of pixels from 100 to 10000";
					return false;
				}
				a.Size = size;
			}
			else if (name == L"zodiac") {
				int zodiac;
				if (!ParseZodiac(value, zodiac)) {
					error = option + L": '" + value + L"' is not a zodiac; use one of " + ZodiacChoices();
					return false;
				}
				a.Zodiac = zodiac;
			}
			else if (name == L"aspect-set")
				a.AspectSet = Absolute(value);
			else if (name == L"color-set" || name == L"colour-set")
				a.ColorSet = Absolute(value);
			else if (name == L"pdf-printer")
				a.PdfPrinter = value;
			else if (auto kind = std::ranges::find_if(Kinds, [&](auto const& k) { return name == k.Name; }); kind != std::end(Kinds))
				a.Outputs.push_back({ kind->Kind, Absolute(value) });
			else if (auto detail = std::ranges::find_if(Details, [&](auto const& d) { return name == d.Option; }); detail != std::end(Details)) {
				std::wstring v = value;
				if (name == L"lat" || name == L"latitude" || name == L"lon" || name == L"longitude") {
					double degrees;
					bool latitude = name[1] == L'a';
					if (!ExportCommand::ParseCoordinate(value, latitude, degrees)) {
						error = option + L": '" + value + (latitude ? L"' is not a latitude (write it like 32.08, -33.87, 32.08N or 32N05)"
							: L"' is not a longitude (write it like 34.78, -118.24, 118.24W or 118W14)");
						return false;
					}
					v = FormatDegrees(degrees);
				}
				a.Overrides.push_back({ detail->Section, detail->Key, v, option });
			}
			else {
				error = L"'" + option + L"' is not an option this program knows (--help lists them)";
				return false;
			}
		}
		return true;
	}

	// a job's chart and outputs together with what the command line adds
	bool FinishJob(ExportJob& job, IniDocument& ini, std::wstring const& prefix, Arguments const& a, bool zoneGiven, std::wstring& error) {
		if (!a.ChartPath.empty())
			job.ChartPath = a.ChartPath;
		if (!a.Title.empty())
			job.Title = a.Title;
		job.Now = job.Now || a.Now;
		job.Outputs.insert(job.Outputs.end(), a.Outputs.begin(), a.Outputs.end());

		if (!job.ChartPath.empty()) {
			if (a.Overrides.empty() && !job.Now)
				return true;		// (read when the export runs: it can be a derived chart)
			// a chart file with some of its details changed: a new chart
			IniDocument file;
			if (!file.Load(job.ChartPath.c_str())) {
				error = job.ChartPath + L": " + file.Error();
				return false;
			}
			if (file.HasSection(L"Derived")) {
				error = job.ChartPath + L" is a chart worked out from others: its details can't be changed (the options --date, --now, --lat, ... change a chart's details)";
				return false;
			}
			if (!MakeChart(job, file, L"", a.Overrides, true, error)) {
				error = job.ChartPath + L": " + error;
				return false;
			}
			job.Chart.SetFileId(L"");
			if (job.Title.empty())
				job.Title = fs::path(job.ChartPath).stem().wstring();
			job.ChartPath.clear();
			return true;
		}
		return MakeChart(job, ini, prefix, a.Overrides, zoneGiven, error);
	}
}

bool ExportCommand::IsExportCommand(std::vector<std::wstring> const& args) {
	if (args.empty())
		return false;
	auto const& first = args[0];
	return first.starts_with(L"--") || first == L"-h" || first == L"-?" || first == L"/?" || first == L"/h";
}

std::vector<std::wstring> ExportCommand::SplitCommandLine(PCWSTR commandLine) {
	std::vector<std::wstring> args;
	if (!commandLine || !*commandLine)
		return args;
	// (CommandLineToArgvW takes the first word for the program's name, so one is put in front)
	std::wstring line = L"x ";
	line += commandLine;
	int count = 0;
	if (auto argv = ::CommandLineToArgvW(line.c_str(), &count)) {
		for (int i = 1; i < count; i++)
			args.emplace_back(argv[i]);
		::LocalFree(argv);
	}
	return args;
}

bool ExportCommand::Parse(std::vector<std::wstring> const& args, ExportRequest& request, std::wstring& error) {
	request = {};
	Arguments a;
	if (!ReadArguments(args, a, request, error))
		return false;
	if (request.Help && a.Config.empty() && !a.HasChartPart())
		return true;

	bool zoneGiven = std::ranges::any_of(a.Overrides, [](auto const& o) { return o.Key == L"TimeZone"; });
	if (!a.Config.empty()) {
		IniDocument ini;
		if (!ini.Load(a.Config.c_str())) {
			error = a.Config + L": " + ini.Error();
			return false;
		}
		std::vector<std::wstring> prefixes;
		for (auto const& section : ini.Sections()) {
			if (Same(section, L"Export"))
				prefixes.push_back(L"");
			else if (section.size() > 7 && Same(std::wstring_view(section).substr(section.size() - 7), L".Export"))
				prefixes.push_back(section.substr(0, section.size() - 6));		// "Smith."
		}
		if (prefixes.empty()) {
			error = a.Config + L": there is no [Export] section (or [<name>.Export] for each of several charts)";
			return false;
		}
		if (prefixes.size() > 1 && a.HasChartPart()) {
			error = L"the chart's details, --chart, --title, --now and the files to write can be given on the command line only with a settings file of one chart; "
				+ a.Config + L" has " + std::to_wstring(prefixes.size());
			return false;
		}
		auto folder = fs::path(a.Config).parent_path();
		for (auto const& prefix : prefixes) {
			ExportJob job;
			job.Name = prefix.empty() ? L"" : prefix.substr(0, prefix.size() - 1);
			JobReader reader{ ini, prefix, folder, error };
			auto fail = [&]() {
				error = a.Config + L": " + error;
				return false;
			};
			if (!reader.ReadExport(job))
				return fail();
			bool place = ini.HasSection(prefix + L"Location") || std::ranges::any_of(a.Overrides, [](auto const& o) { return o.Key == L"Latitude"; });
			if (job.ChartPath.empty() && a.ChartPath.empty() && !place) {
				error = L"[" + prefix + L"Export] needs a Chart (a chart file) or the chart's details in [" + prefix + L"Time], [" + prefix + L"Location] ...";
				return fail();
			}
			if (!FinishJob(job, ini, prefix, a, zoneGiven, error))
				return job.ChartPath.empty() ? fail() : false;		// (a problem with the chart file names the file)
			request.Jobs.push_back(std::move(job));
		}
	}
	else {
		if (!a.HasChartPart()) {
			error = L"nothing to do: give the chart (--chart, or its details: --date, --time, --zone, --lat, --lon ...) and the files to write (--wheel, --pdf, ...), or --config";
			return false;
		}
		bool hasDetails = std::ranges::any_of(a.Overrides, [](auto const& o) { return o.Key == L"Date"; }) || a.Now;
		if (a.ChartPath.empty() && !hasDetails) {
			error = L"which chart? Give --chart <file>, or the chart's details with at least --date (or --now)";
			return false;
		}
		if (a.ChartPath.empty() && !std::ranges::any_of(a.Overrides, [](auto const& o) { return o.Key == L"Latitude"; })) {
			error = L"where? Give the place with --lat and --lon";
			return false;
		}
		ExportJob job;
		IniDocument ini;
		if (!FinishJob(job, ini, L"", a, zoneGiven, error))
			return false;
		request.Jobs.push_back(std::move(job));
	}

	// what the command line says about the look goes for every chart
	for (auto& job : request.Jobs) {
		if (a.Size)
			job.Size = *a.Size;
		if (a.Dark)
			job.Dark = *a.Dark;
		if (a.Zodiac)
			job.Zodiac = a.Zodiac;
		if (a.PartOfFortune)
			job.PartOfFortune = a.PartOfFortune;
		if (!a.AspectSet.empty())
			job.AspectSet = a.AspectSet;
		if (!a.ColorSet.empty())
			job.ColorSet = a.ColorSet;
		if (!a.PdfPrinter.empty())
			job.PdfPrinter = a.PdfPrinter;
		if (job.Outputs.empty() && !request.Help) {
			error = (job.Name.empty() ? std::wstring(L"nothing to write") : L"[" + job.Name + L".Export]: nothing to write") +
				L": name the files with --wheel, --pdf, --report, --positions, --aspects, ... (or keys of the same names in [Export])";
			return false;
		}
	}
	return true;
}

std::optional<ExportKind> ExportCommand::KindOfFile(std::wstring const& path) {
	auto extension = fs::path(path).extension().wstring();
	if (Same(extension, L".png"))
		return ExportKind::Wheel;
	if (Same(extension, L".pdf"))
		return ExportKind::Sheet;
	if (Same(extension, L".html") || Same(extension, L".htm"))
		return ExportKind::Report;
	if (Same(extension, L".csv"))
		return ExportKind::Positions;
	if (Same(extension, L".chart"))
		return ExportKind::Chart;
	return std::nullopt;
}

PCWSTR ExportCommand::KindName(ExportKind kind) {
	for (auto const& k : Kinds)
		if (k.Kind == kind)
			return k.Name;
	return L"";
}

bool ExportCommand::ParseCoordinate(std::wstring_view text, bool latitude, double& degrees) {
	auto s = Trim(text);
	size_t pos = 0;
	auto number = [&](double& value, bool decimals) {
		size_t start = pos;
		while (pos < s.size() && iswdigit(s[pos]))
			pos++;
		if (decimals && pos < s.size() && s[pos] == L'.') {
			pos++;
			while (pos < s.size() && iswdigit(s[pos]))
				pos++;
		}
		if (pos == start || (pos == start + 1 && s[start] == L'.'))
			return false;
		value = _wtof(s.substr(start, pos - start).c_str());
		return true;
	};
	auto skip = [&](std::wstring_view marks) {
		while (pos < s.size() && (marks.find(s[pos]) != std::wstring_view::npos || s[pos] == L' '))
			pos++;
	};

	int sign = 1;
	bool signed_ = false;
	if (pos < s.size() && (s[pos] == L'-' || s[pos] == L'+')) {
		sign = s[pos++] == L'-' ? -1 : 1;
		signed_ = true;
	}
	double whole;
	if (!number(whole, true))
		return false;
	bool hasDecimals = s.find(L'.') != std::wstring::npos;
	skip(L"\x00b0");
	double value = whole;
	if (pos < s.size()) {
		// a hemisphere letter, after the degrees (32N05) or at the end (32.08N)
		wchar_t letter = (wchar_t)towupper(s[pos]);
		bool ok = latitude ? (letter == L'N' || letter == L'S') : (letter == L'E' || letter == L'W');
		if (!ok || signed_)
			return false;
		pos++;
		if (letter == L'S' || letter == L'W')
			sign = -1;
		skip(L"");
		if (pos < s.size()) {
			double minutes = 0, seconds = 0;
			if (hasDecimals || !number(minutes, true) || minutes >= 60)
				return false;
			skip(L"'\x2032:");
			if (pos < s.size()) {
				if (!number(seconds, true) || seconds >= 60)
					return false;
				skip(L"\"\x2033");
			}
			if (pos != s.size())
				return false;
			value += minutes / 60 + seconds / 3600;
		}
	}
	value *= sign;
	if (std::abs(value) > (latitude ? 90 : 180))
		return false;
	degrees = value;
	return true;
}

PCWSTR ExportCommand::Usage() {
	return
		LR"(Astro Studio - exporting charts from the command line

  AstroStudio.exe [chart] [files to write] [options]
  AstroStudio.exe --config <settings file> [options]

The chart: a chart file, or its details
  --chart <file>         a .chart file (an ordinary chart, or one worked out from others: composite, progressed...)
  --name "<first last>"  or --first, --middle, --last
  --type <t>             Unknown, Male, Female or Event
  --date <YYYY-MM-DD>    the local date (before 15 October 1582: Julian; years are astronomical, 0 is 1 BC)
  --time <HH:MM[:SS]>    the local time (noon if left out; 9:30pm, 2145 also work)
  --now                  the moment the export runs (instead of --date and --time)
  --zone <zone>          a Windows time zone ("Eastern Standard Time"), an IANA one (America/New_York), UTC, or an
                         offset (+05:30); this computer's zone if left out
  --lat <latitude>       decimal degrees (north positive), or 32.08N, 32N05
  --lon <longitude>      decimal degrees (east positive), or 118.24W, 118W14
  --city, --state, --country, --elevation <meters>
  --house-system <name>  Placidus, Koch, Regiomontanus, Campanus, Equal, "Equal / Whole Sign", Porphyrius,
                         Topocentric, Alcabitus, ... (Koch if left out)
  --harmonic <n>
  --bodies "<list>"      the planets and points, e.g. "Sun, Moon, Mercury, Chiron, True Node"
  Details given with --chart change that chart (an ordinary one only).

Files to write (any number of them)
  --wheel <file.png>     the chart wheel as a picture
  --pdf <file.pdf>       the chart as it prints: the wheel, the planets and the houses
  --report <file.html>   the chart analysis report as a web page
  --report-pdf <file.pdf>  the chart analysis report as it prints
  --positions <file.csv> the planets: position, speed, house
  --houses <file.csv>    the house cusps and the angles
  --aspects <file.csv>   the aspects
  --midpoints <file.csv> the midpoints, with the points on them
  --parts <file.csv>     the Arabic parts and their aspects to the planets
  --analysis <file.csv>  the chart analysis as a table
  --save <file.chart>    the chart as a chart file
  --export <file>        by the file's extension: .png, .pdf, .html, .csv (the positions) or .chart

How it looks and is worked out (the program's own settings if not given)
  --size <pixels>        of the wheel picture (1600)
  --dark, --light        the dark or light look for the picture (light)
  --zodiac <z>           Tropical, Lahiri, Fagan/Bradley, Raman, Krishnamurti, ...
  --aspect-set <file>    a .aspects file (orbs, which aspects and planets)
  --color-set <file>     a .colors file
  --fortune, --no-fortune  the Part of Fortune among the planets, or not
  --pdf-printer <name>   the printer that writes PDF files (Microsoft Print to PDF)
  --title <text>         what the pictures and reports call the chart
  --quiet                say only what went wrong
  --help                 this text

A settings file (--config) is UTF-8 INI text. [Export] has the files to write - keys Wheel, Pdf, Report, Report-Pdf,
Positions, Houses, Aspects, Midpoints, Parts, Analysis, Save - and Chart (a chart file), Title, Now, Size, Dark, Zodiac,
PartOfFortune, AspectSet, ColorSet, PdfPrinter. Unless Chart names a file, the chart is written as in a .chart file:
  [Person]   FirstName, LastName, Type
  [Time]     Date, Time, TimeZone (or UtOffset)
  [Location] City, Country, Latitude, Longitude
  [Chart]    HouseSystem, Harmonic, Planets
Several charts go in one file under prefixes: [Smith.Export], [Smith.Time], ... Relative paths are from the file's folder.
Options on the command line go for every chart of the file.

The exit code is 0 when everything was written, 1 if some file couldn't be, 2 if the command line or the settings are wrong.
)";
}
