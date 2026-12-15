#pragma once

#include "ChartData.h"
#include <optional>
#include <string>
#include <vector>

// Exporting charts from the command line, without the program's windows: what to make (a chart from its details or a chart file,
// and the files to write), read from the arguments and from an export settings file. This part only reads and checks - the
// running is CommandLine::Run.
//
//   AstroStudio.exe --date 1990-05-17 --time 14:30 --zone "Israel Standard Time" --lat 32.08 --lon 34.78 --name "Jane Doe"
//                   --wheel jane.png --pdf jane.pdf --aspects jane-aspects.csv
//   AstroStudio.exe --chart jane.chart --report jane.html
//   AstroStudio.exe --config charts.ini
//
// An export settings file is UTF-8 INI text: an [Export] section names the files to write (and the chart file to read, if the
// chart isn't written out in the same file in the four sections of a .chart file - [Chart], [Person], [Time], [Location] -
// where [Chart] Version can be left out). Several charts go in one file under prefixes: [Smith.Export], [Smith.Time], ...
// Every [<prefix>Export] section is one chart. Relative paths are relative to the settings file's folder. See Usage() for the keys.

enum class ExportKind {
	Wheel,			// the wheel as a PNG picture
	Sheet,			// the printed chart (wheel, planets and houses) as a PDF
	Report,			// the chart analysis report as a web page
	ReportPdf,		// ... as a PDF
	Positions,		// CSV tables
	Houses,
	Aspects,
	Midpoints,
	Parts,
	Analysis,
	Chart,			// the chart as a .chart file
};

struct ExportOutput {
	ExportKind Kind;
	std::wstring Path;		// absolute
};

struct ExportJob {
	std::wstring Name;			// the prefix of its sections in a settings file, without the dot (empty: none, or the command line)
	std::wstring ChartPath;		// a chart file (plain or derived) to export...
	ChartData Chart;			// ... or the chart given by its details (not calculated yet)
	bool Now{ false };			// the chart is for the moment the export runs
	std::wstring Title;			// what the pictures and reports call the chart; empty: the name in the chart, or the file's
	std::vector<ExportOutput> Outputs;
	// how things look; unset is the program's own setting
	int Size{ 1600 };
	bool Dark{ false };
	std::optional<int> Zodiac;			// -1 tropical, otherwise an SE_SIDM_ number
	std::optional<bool> PartOfFortune;
	std::wstring AspectSet, ColorSet;	// .aspects and .colors files
	std::wstring PdfPrinter;			// empty: Microsoft Print to PDF
};

struct ExportRequest {
	std::vector<ExportJob> Jobs;
	bool Help{ false };
	bool Quiet{ false };
};

namespace ExportCommand {
	// whether the program was started to export (or to say how): the first argument is an option ("--...", "-h", "/?")
	bool IsExportCommand(std::vector<std::wstring> const& args);
	// the arguments of a command line (without the program's own name)
	std::vector<std::wstring> SplitCommandLine(PCWSTR commandLine);

	// Reads the arguments (and the settings file they name). On failure error says what is wrong, in words for the user.
	bool Parse(std::vector<std::wstring> const& args, ExportRequest& request, std::wstring& error);

	// what an output's file holds, by the file's extension (--export): .png, .pdf, .html, .chart, .csv (the positions)
	std::optional<ExportKind> KindOfFile(std::wstring const& path);
	// "wheel", "pdf", ... (the option without its dashes, and the key in [Export])
	PCWSTR KindName(ExportKind kind);

	// a latitude or longitude: decimal degrees (north and east positive) or with the hemisphere - 32.08N, 118.24W, 32N05, 118W14'30
	bool ParseCoordinate(std::wstring_view text, bool latitude, double& degrees);

	// the text --help shows
	PCWSTR Usage();
}
