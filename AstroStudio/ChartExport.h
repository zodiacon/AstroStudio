#pragma once

#include "Helpers.h"
#include "Printing.h"
#include "D2DChartDrawing.h"
#include "Aspects.h"
#include <wincodec.h>

// What a chart is exported and printed as, made from the chart alone (no window): the lines that describe it, its tables in words
// and the wheel as a picture. The chart view prints with these, and the command line (CommandLine::Run) exports with them.
namespace ChartExport {
	// the moment in the chart's own zone, the place, and the house system, harmonic and zodiac; the caption, if given, after them
	std::vector<CString> DescriptionLines(ChartData const& chart, int zodiac, PCWSTR caption = nullptr);

	// the planets (Planet, Position, Speed, House) and the houses (House, Cusp; then Asc and MC) as the printed chart has them
	Helpers::TableSource PlanetsTable(ChartData const& chart);
	Helpers::TableSource HousesTable(ChartData const& chart);
	// the same for a file: with the longitude and the speed as plain numbers too, for programs that read them
	Helpers::TableSource PositionsTable(ChartData const& chart);
	Helpers::TableSource CuspsTable(ChartData const& chart);
	// the chart's aspects, as the aspect list has them (no overlay)
	Helpers::TableSource AspectsTable(std::vector<AspectData> const& aspects);
	// the chart's midpoints and the points on them, as the Midpoints tab has them (MidpointSettings: the points, the orb and the
	// kind of contact of the list)
	Helpers::TableSource MidpointsTable(ChartData const& chart);
	// the standard Arabic parts and their aspects to the planets, as the Arabic Parts tab has them (a one degree orb)
	Helpers::TableSource PartsTable(ChartData const& chart, AspectSettings const& settings);

	// the drawing parameters of the wheel: the light or dark look with the user's colours (Options > Chart Colors) and wheel options
	// on top; for paper on white
	ChartDrawingParameters WheelParameters(bool dark, bool paper);
	// the wheel as a size x size picture (the chart is not changed, but the drawing needs it writable); null if it couldn't be drawn
	CComPtr<IWICBitmap> RenderWheel(ChartData& chart, std::vector<AspectData>& aspects, int size, bool dark, bool paper);
}
