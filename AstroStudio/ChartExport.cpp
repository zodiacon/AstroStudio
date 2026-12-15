#include "pch.h"
#include "ChartExport.h"
#include "ChartImage.h"
#include "ChartColors.h"
#include "WheelOptions.h"
#include "MidpointSettings.h"
#include "TimeZones.h"
#include "StringHelper.h"
#include "DerivedCharts.h"
#include "ArabicParts.h"
#include "Midpoints.h"
#include <cmath>

namespace {
	CString Position(AstroPoint const& longitude) {
		return Helpers::FormatLongitude(longitude, FormatOptions::ShowSeconds | FormatOptions::ShowDegreeGlyph);
	}

	CString Cusp(AstroPoint const& longitude) {
		return Helpers::FormatLongitude(longitude, FormatOptions::ShowDegreeGlyph);
	}

	CString Number(double value, PCWSTR format) {
		CString text;
		text.Format(format, value);
		return text;
	}

	CString HouseNumber(int house) {
		CString text;
		if (house > 0)
			text.Format(L"%d", house);
		return text;
	}

	CString PointName(ChartPoint const& point) {
		switch (point.Kind) {
			case PointKind::Ascendant: return L"Ascendant";
			case PointKind::Midheaven: return L"Midheaven";
			default: return Helpers::GetPlanetName(point.Body);
		}
	}
}

std::vector<CString> ChartExport::DescriptionLines(ChartData const& chart, int zodiac, PCWSTR caption) {
	std::vector<CString> lines;
	auto& info = chart.Info();
	int offset = info.TimeZone.OffsetUT;
	auto local = TimeZones::UtToLocal(info.Time, info.TimeZone, &offset);
	CString line;
	line.Format(L"%04ld/%02ld/%02ld  %02ld:%02ld:%02ld  (UTC%s)", local.Year, local.Month, local.Day, local.Hour, local.Minute, local.Second,
		(PCWSTR)TimeZones::FormatOffset(offset));
	lines.push_back(line);
	CString place;
	for (auto const* part : { &info.City, &info.State, &info.Country })
		if (!part->empty())
			place += (place.IsEmpty() ? L"" : L", ") + CString(part->c_str());
	line.Format(L"%s%s%.4f%c%c  %.4f%c%c", (PCWSTR)place, place.IsEmpty() ? L"" : L"   ", std::fabs(info.Latitude), 0xb0, info.Latitude >= 0 ? L'N' : L'S',
		std::fabs(info.Longitude), 0xb0, info.Longitude >= 0 ? L'E' : L'W');
	lines.push_back(line);
	line.Format(L"House system: %s", StringHelper::HouseSystemToString(chart.GetHouseSystem()));
	if (chart.Harmonic() > 1)
		line.AppendFormat(L"   Harmonic: %d", chart.Harmonic());
	line.AppendFormat(L"   Zodiac: %s", (PCWSTR)Helpers::ZodiacText(zodiac));
	lines.push_back(line);
	if (caption && *caption)
		lines.push_back(caption);
	return lines;
}

Helpers::TableSource ChartExport::PlanetsTable(ChartData const& chart) {
	std::vector<std::vector<CString>> rows;
	for (auto const& planet : chart.AllPlanets()) {
		// (the retrograde mark is part of the position)
		rows.push_back({ CString(Helpers::GetPlanetName(planet.Planet)), Position(planet.Longitude), Number(planet.Speed, L"%.4f"),
			HouseNumber(DerivedCharts::HouseOf(chart.Houses(), planet.Longitude)) });
	}
	return Printing::TableFromRows({ L"Planet", L"Position", L"Speed", L"House" }, std::move(rows));
}

Helpers::TableSource ChartExport::HousesTable(ChartData const& chart) {
	std::vector<std::vector<CString>> rows;
	for (int i = 0; i < 12; i++)
		rows.push_back({ HouseNumber(i + 1), Cusp(chart.Houses().Cusps[i]) });
	rows.push_back({ L"Asc", Cusp(chart.Houses().Asc) });
	rows.push_back({ L"MC", Cusp(chart.Houses().MC) });
	return Printing::TableFromRows({ L"House", L"Cusp" }, std::move(rows));
}

Helpers::TableSource ChartExport::PositionsTable(ChartData const& chart) {
	std::vector<std::vector<CString>> rows;
	for (auto const& planet : chart.AllPlanets()) {
		rows.push_back({ CString(Helpers::GetPlanetName(planet.Planet)), Position(planet.Longitude), Helpers::GetZodiacSignName(planet.Longitude.Sign()),
			Number(planet.Longitude.Value, L"%.6f"), Number(planet.Latitude, L"%.6f"), Number(planet.Speed, L"%.6f"), planet.Speed < 0 ? L"R" : L"",
			HouseNumber(DerivedCharts::HouseOf(chart.Houses(), planet.Longitude)) });
	}
	return Printing::TableFromRows({ L"Planet", L"Position", L"Sign", L"Longitude", L"Latitude", L"Speed", L"Retrograde", L"House" }, std::move(rows));
}

Helpers::TableSource ChartExport::CuspsTable(ChartData const& chart) {
	std::vector<std::vector<CString>> rows;
	auto row = [&](CString name, AstroPoint const& longitude) {
		rows.push_back({ name, Position(longitude), Helpers::GetZodiacSignName(longitude.Sign()), Number(longitude.Value, L"%.6f") });
	};
	for (int i = 0; i < 12; i++)
		row(HouseNumber(i + 1), chart.Houses().Cusps[i]);
	row(L"Asc", chart.Houses().Asc);
	row(L"MC", chart.Houses().MC);
	return Printing::TableFromRows({ L"House", L"Cusp", L"Sign", L"Longitude" }, std::move(rows));
}

Helpers::TableSource ChartExport::AspectsTable(std::vector<AspectData> const& aspects) {
	std::vector<std::vector<CString>> rows;
	for (auto const& aspect : aspects)
		rows.push_back({ CString(Helpers::GetPlanetName(aspect.Planet1.Planet)), Position(aspect.Planet1.Longitude), CString(Helpers::GetPlanetName(aspect.Planet2.Planet)),
			Position(aspect.Planet2.Longitude), CString(Helpers::GetAspectName(aspect.Type)), Number(aspect.Orb, L"%.2f\x00b0"), aspect.Applying ? L"A" : L"S" });
	return Printing::TableFromRows({ L"Point 1", L"Position 1", L"Point 2", L"Position 2", L"Aspect", L"Orb", L"A/S" }, std::move(rows));
}

Helpers::TableSource ChartExport::MidpointsTable(ChartData const& chart) {
	// (as CMidpointListView::SetChartData makes its rows, without an overlay)
	auto& settings = MidpointSettings::Current();
	auto points = Midpoints::Points(chart, settings.Points(true));
	auto midpoints = Midpoints::Calculate(points);
	std::vector<CString> on(midpoints.size());
	for (auto const& contact : Midpoints::Contacts(midpoints, points, settings.ListContacts())) {
		CString angle = contact.Angle == 0 ? CString() : L" (" + CString(MidpointSettings::ShortAngleWords(contact.Angle)) + L")";
		CString text;
		text.Format(L"%s%s %.2f%c", (PCWSTR)PointName(contact.Point), (PCWSTR)angle, contact.Orb, 0xb0);
		auto& cell = on[contact.Midpoint];
		cell += (cell.IsEmpty() ? L"" : L", ") + text;
	}
	std::vector<std::vector<CString>> rows;
	for (size_t i = 0; i < midpoints.size(); i++) {
		auto const& m = midpoints[i];
		rows.push_back({ PointName(m.A), PointName(m.B), Position(m.Longitude), Number(m.Arc, L"%.2f\x00b0"),
			HouseNumber(DerivedCharts::HouseOf(chart.Houses(), m.Longitude)), on[i] });
	}
	return Printing::TableFromRows({ L"Point 1", L"Point 2", L"Midpoint", L"Arc", L"House", L"On the midpoint" }, std::move(rows));
}

Helpers::TableSource ChartExport::PartsTable(ChartData const& chart, AspectSettings const& settings) {
	// (as CPartListView::SetChartData: the user's choice of aspects and planets, but every orb one degree)
	auto parts = ArabicParts::Calculate(chart);
	auto tight = settings;
	tight.AspectOrb.fill(1);
	tight.PlanetOrbAdd.fill(0);
	std::vector<CString> aspects(parts.size());
	for (auto const& aspect : ArabicParts::Aspects(parts, chart.AllPlanets(), AspectCalculator(tight))) {
		CString text;
		text.Format(L"%s %s %.2f%c", Helpers::GetAspectName(aspect.Type), Helpers::GetPlanetName(aspect.Planet.Planet), aspect.Orb, 0xb0);
		auto& cell = aspects[aspect.Part];
		cell += (cell.IsEmpty() ? L"" : L", ") + text;
	}
	std::vector<std::vector<CString>> rows;
	for (size_t i = 0; i < parts.size(); i++) {
		auto const& part = parts[i];
		rows.push_back({ CString(part.Name.c_str()), Position(part.Longitude), HouseNumber(part.House), CString(part.Formula.c_str()), aspects[i] });
	}
	return Printing::TableFromRows({ L"Part", L"Position", L"House", L"Formula", L"Aspects" }, std::move(rows));
}

ChartDrawingParameters ChartExport::WheelParameters(bool dark, bool paper) {
	dark = dark && !paper;
	auto params = dark ? ChartDrawingParameters::Dark() : ChartDrawingParameters();
	params.Wheel = WheelOptions::Current();
	ChartColors::Current().Apply(params, dark);
	if (paper)
		params.BackColor = D2D1::ColorF(D2D1::ColorF::White);
	return params;
}

CComPtr<IWICBitmap> ChartExport::RenderWheel(ChartData& chart, std::vector<AspectData>& aspects, int size, bool dark, bool paper) {
	D2DChartDrawing drawing;
	drawing.Chart(&chart).Aspects(&aspects).DrawingParameters(WheelParameters(dark, paper));
	return ChartImage::Render(drawing, size);
}
