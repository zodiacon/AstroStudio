#include "pch.h"
#include "EphemerisView.h"
#include "Printing.h"
#include "ChartData.h"
#include "TimeZones.h"
#include "EphemerisOptionsDlg.h"
#include "Aspects.h"
#include "AppSettings.h"
#include <ToolbarHelper.h>

#include "ColorHelper.h"
#include "WTLHelper.h"
#include "DarkMode/DarkModeSubclass.h"

namespace {
	DateTime FromJd(double jd) {
		return DateTime(jd, DateTime::AfterPapalReform(jd));
	}

	// A UT instant as this machine's local wall-clock time (its calendar fields are what Helpers::FormatDateTime and DateTime::Year()/
	// Month()/Day() read; the DST rules in force at that instant are used, via TimeZones::Machine()'s Windows zone key).
	DateTime ToLocal(DateTime const& ut) {
		return TimeZones::FieldsToDateTime(TimeZones::UtToLocal(ut, TimeZones::Machine()));
	}

	PCWSTR EclipseKindName(EclipseKind kind) {
		switch (kind) {
			case EclipseKind::Total: return L"total";
			case EclipseKind::Annular: return L"annular";
			case EclipseKind::Hybrid: return L"hybrid";
			case EclipseKind::Partial: return L"partial";
			default: return L"penumbral";
		}
	}

	AspectType MajorAspectType(double angle) {
		if (angle == 0)
			return AspectType::Conjunction;
		if (angle == 60)
			return AspectType::Sextile;
		if (angle == 90)
			return AspectType::Square;
		if (angle == 120)
			return AspectType::Trine;
		return AspectType::Opposition;
	}
}

ColorOptions DarkColors{
	RGB(30, 30, 30),
	CLR_INVALID,
	{
		ColorHelper::Darken(RGB(255, 128, 0), 40),
		ColorHelper::Darken(RGB(224, 224, 0), 40),
		ColorHelper::Darken(RGB(0, 255, 128), 40),
		ColorHelper::Darken(RGB(0, 192, 255), 50)
	},
	true, true
};

void CPlanetStrip::SetText(PCWSTR label, HFONT labelFont, PCWSTR text, HFONT font, bool tinted, PCWSTR note) {
	m_Tinted = tinted;
	m_Note = note;
	m_Label = label;
	m_LabelFont = labelFont;
	m_Text = text;
	m_Font = font;
	if (m_hWnd)
		Invalidate();
}

LRESULT CPlanetStrip::OnPaint(UINT msg, WPARAM wp, LPARAM, BOOL&) {
	CPaintDC paintDc(msg == WM_PAINT ? m_hWnd : nullptr);
	CDCHandle dc(msg == WM_PAINT ? paintDc.m_hDC : (HDC)wp);

	CRect rc;
	GetClientRect(&rc);
	bool dark = WTLHelper::IsDarkMode();
	// the same purples as the void of course cells of the list
	dc.FillSolidRect(&rc, m_Tinted ? (dark ? RGB(95, 55, 175) : RGB(175, 145, 240)) :
		dark ? DarkMode::getCtrlBackgroundColor() : ::GetSysColor(COLOR_BTNFACE));
	dc.SetBkMode(TRANSPARENT);
	dc.SetTextColor(dark ? DarkMode::getTextColor() : ::GetSysColor(COLOR_BTNTEXT));
	rc.left += DpiHelper::Scale(6, m_hWnd);
	const UINT flags = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS;
	auto old = dc.SelectFont(m_LabelFont ? m_LabelFont : AtlGetDefaultGuiFont());
	CSize size;
	dc.GetTextExtent(m_Label, m_Label.GetLength(), &size);
	dc.DrawText(m_Label, m_Label.GetLength(), &rc, flags);
	rc.left += size.cx + DpiHelper::Scale(16, m_hWnd);
	dc.SelectFont(m_Font ? m_Font : AtlGetDefaultGuiFont());
	dc.GetTextExtent(m_Text, m_Text.GetLength(), &size);
	dc.DrawText(m_Text, m_Text.GetLength(), &rc, flags);
	if (!m_Note.IsEmpty()) {
		// in the label's font: the glyph font has no letters
		rc.left += size.cx + DpiHelper::Scale(16, m_hWnd);
		dc.SelectFont(m_LabelFont ? m_LabelFont : AtlGetDefaultGuiFont());
		dc.DrawText(m_Note, m_Note.GetLength(), &rc, flags);
	}
	dc.SelectFont(old);
	return 0;
}

CString CEphemerisView::GetColumnText(HWND h, int row, int col) {
	row = DataRow(row);
	auto type = GetColumnManager(h)->GetColumnTag<ColumnType>(col);
	CString text;
	switch (type) {
		case ColumnType::Time: return Helpers::FormatDateTime(ToLocal(RowTime(row)));
		case ColumnType::MoonVoid:
			EnsureRows(row + 2);
			CalcExtras(row);
			return (m_FormatOptions & FormatOptions::UseGlyphs) == FormatOptions::UseGlyphs ? m_Items[row].VoidGlyph : m_Items[row].VoidText;
		case ColumnType::Phenom: return GetRowPhenom(row, (m_FormatOptions & FormatOptions::UseGlyphs) == FormatOptions::UseGlyphs);

		default:
			EnsureRows(row + 2);
			ATLASSERT(row < m_Items.size());
			auto& item = m_Items[row];
			int index = int(type) - int(ColumnType::Planet);
			auto planet = (Planet)(int(type) - int(ColumnType::Planet));
			auto& pp = item.Planets[index];
			pp.Position.Longitude.Flags |= (pp.Position.Speed < 0 ? AstroPointFlags::Retro : AstroPointFlags::None);
			text = Helpers::FormatLongitude(pp.Position.Longitude, m_FormatOptions);
			text = ((m_FormatOptions & FormatOptions::UseGlyphs) == FormatOptions::UseGlyphs ?
				(PCWSTR)DefaultFont::Get().GetPlanetGlyphAsString(pp.Planet) : L"") + CString(L" ") + text;
			break;
	}
	return text;
}

bool CEphemerisView::IsSortable(HWND, int col) const {
	return false;
}

bool CEphemerisView::OnRightClickList(HWND, int row, int col, POINT const& pt) {
	CMenu menu;
	menu.LoadMenu(IDR_CONTEXT);
	return Frame()->TrackPopupMenu(menu.GetSubMenu(0), 0, pt.x, pt.y);
}

DWORD CEphemerisView::OnPrePaint(int, LPNMCUSTOMDRAW cd) {
	return CDRF_NOTIFYITEMDRAW;
}

DWORD CEphemerisView::OnItemPrePaint(int, LPNMCUSTOMDRAW cd) {
	return CDRF_NOTIFYSUBITEMDRAW;
}

DWORD CEphemerisView::OnSubItemPrePaint(int, LPNMCUSTOMDRAW cd) {
	auto lv = (NMLVCUSTOMDRAW*)cd;
	auto colType = GetColumnManager(m_List)->GetColumnTag<ColumnType>(lv->iSubItem);
	const bool glyphs = (m_FormatOptions & FormatOptions::UseGlyphs) == FormatOptions::UseGlyphs;
	const int row = DataRow((int)cd->dwItemSpec);
	// which rows have an eclipse or a void has to be known before the cell is drawn, which may be before its text was asked for
	if (m_ShowEclipses && colType == ColumnType::Phenom) {
		EnsureRows((size_t)row + 2);
		GetRowPhenom(row, glyphs);
	}
	if (m_ShowVoid && colType == ColumnType::MoonVoid) {
		EnsureRows((size_t)row + 2);
		CalcExtras(row);
	}
	if (row >= (int)m_Items.size())
		return CDRF_DODEFAULT;

	CDCHandle dc(cd->hdc);

	lv->clrTextBk = CLR_INVALID;
	auto& item = m_Items[row];
	// "today" is a local calendar date; the row's own date is UT, so it is converted before the two are compared
	auto localDate = ToLocal(item.Date);
	auto today = DateTime::Today(true);
	bool highlight = localDate.Year() == today.Year() && localDate.Month() == today.Month() && localDate.Day() == today.Day();
	if (colType >= ColumnType::Planet) {
		if (m_ColorOptions.PaintSigns) {
			int element = int(item.Planets[lv->iSubItem - 1].Position.Longitude.Sign()) % 4;
			lv->clrTextBk = m_ColorOptions.ElementBackColor[element];
		}
		if (m_ColorOptions.PaintRetro) {
			if (item.Planets[lv->iSubItem - 1].Position.Speed < 0) {
				if (m_ColorOptions.PaintSigns)
					lv->clrTextBk = Helpers::Darken(lv->clrTextBk, 10);
				else
					lv->clrTextBk = m_ColorOptions.RetroBackColor;
			}
		}
		if (highlight)
			lv->clrTextBk = Helpers::Lighten(lv->clrTextBk, 25);
	}
	else if (highlight && colType == ColumnType::Time)
		lv->clrTextBk = WTLHelper::IsDarkMode() ? RGB(20, 20, 0) : RGB(220, 220, 0);
	else if (colType == ColumnType::Phenom && item.HasEclipse)
		lv->clrTextBk = WTLHelper::IsDarkMode() ? RGB(110, 70, 0) : RGB(255, 215, 110);
	else if (colType == ColumnType::MoonVoid && !item.VoidText.IsEmpty()) {
		// The Moon is void of course: the longer it is in the row's stretch of time, the stronger the purple - from a hint
		// for an hour or two up to full strength for all of it.
		bool dark = WTLHelper::IsDarkMode();
		COLORREF none = dark ? RGB(38, 38, 38) : RGB(255, 255, 255), full = dark ? RGB(95, 55, 175) : RGB(175, 145, 240);
		double weight = 0.2 + 0.8 * item.VoidFraction;
		auto mix = [&](int shift) {
			int a = (none >> shift) & 0xff, b = (full >> shift) & 0xff;
			return (int)std::lround(a + (b - a) * weight);
		};
		lv->clrTextBk = RGB(mix(0), mix(8), mix(16));
	}

	bool glyphColumn = colType == ColumnType::Phenom || colType == ColumnType::MoonVoid || colType >= ColumnType::Planet;
	dc.SelectFont(glyphColumn && glyphs ? m_Font : m_StdFont);
	return CDRF_NEWFONT | CDRF_SKIPPOSTPAINT;
}

void CEphemerisView::UpdateUI(CUpdateUIBase& ui) {
	UpdateViewUI();
}

void CEphemerisView::TextFontChanged() {
	// the size of the chosen font becomes the ephemeris's
	if (int size = AppSettings::Get().TextFont().lfHeight; size > 0)
		m_FontSize = std::clamp(size, 70, 180);
	ApplyRowHeight();

	CreateFonts();
	SaveSettings();
	UpdateNowStrip();
	AutoSizeColumns();
	m_List.RedrawWindow();
	UpdateViewUI();
}

void CEphemerisView::ZodiacChanged() {
	// every position and sign ingress is different: start the list over
	EphemerisSettings settings;
	settings.Start = m_StartTime;
	settings.Step = m_Increment;
	settings.Planets = m_Planets;
	settings.Eclipses = m_ShowEclipses;
	settings.VoidOfCourse = m_ShowVoid;
	settings.Transits = m_ShowTransits;
	settings.TransitsNoMoon = m_TransitsNoMoon;
	settings.TransitsSunMoon = m_TransitsSunMoon;
	int top = m_List.GetTopIndex();
	ApplySettings(settings);
	if (int count = m_List.GetItemCount(); count > 0 && !m_EventsOnly) {
		m_List.EnsureVisible(count - 1, FALSE);
		m_List.EnsureVisible(std::min(top, count - 1), FALSE);
	}
}

bool CEphemerisView::GetStatusInfo(StatusInfo& info) const {
	// only the zodiac, and only when it isn't the usual one
	int zodiac = AstroCalculator::DefaultZodiac();
	if (!Zodiac::IsValid(zodiac))
		return false;
	info.Details = Helpers::ZodiacText(zodiac);
	return true;
}

void CEphemerisView::PageActivated(bool active) {
	if (active)
		UpdateViewUI();
	else {
		Frame()->GetUI().UIEnable(ID_FILE_EXPORT, FALSE);	// the next page enables it again if it can export
		Frame()->GetUI().UIEnable(ID_FILE_PRINT, FALSE);
		Frame()->GetUI().UIEnable(ID_FILE_PRINT_PREVIEW, FALSE);
	}
}

void CEphemerisView::UpdateList() {
	m_List.RedrawItems(m_List.GetTopIndex(), m_List.GetTopIndex() + m_List.GetCountPerPage());
}

DateTime CEphemerisView::RowTime(int row) const {
	auto date = m_StartTime.AddDays(m_Increment * row);
	const bool noon = m_TimeOfDay == TimeOfDay::NoonUT || m_TimeOfDay == TimeOfDay::NoonLocal;
	if (m_TimeOfDay == TimeOfDay::MidnightUT || m_TimeOfDay == TimeOfDay::NoonUT)
		return noon ? date.AddDays(0.5) : date;

	// the same calendar date on this machine's clock, with the zone's DST rule for that day
	auto fields = TimeZones::DateTimeToFields(date);
	fields.Hour = noon ? 12 : 0;
	fields.Minute = fields.Second = 0;
	auto zone = TimeZones::Machine();
	return TimeZones::LocalToUt(fields, zone);
}

void CEphemerisView::EnsureRows(size_t count) {
	while (m_Items.size() < count) {
		RowData data;
		data.Date = RowTime((int)m_Items.size());
		for (auto p : m_Planets) {
			PlanetData pd;
			pd.Position = m_Calc.CalcPlanet(p, data.Date);
			pd.Planet = p;
			data.Planets.push_back(pd);
		}
		m_Items.push_back(std::move(data));
	}
}

CString CEphemerisView::GetRowPhenom(int row, bool glyphs) const {
	CString text;
	auto& item = m_Items[row];
	if (!item.PhenomCalculated) {
		auto& next = m_Items[row + 1];
		item.PhenomCalculated = true;
		auto count = (int)item.Planets.size();
		for (int i = 0; i < count; i++) {
			auto& c = next.Planets[i];
			auto& p = item.Planets[i];

			//
			// sign ingress
			//
			if (c.Position.Longitude.Sign() != p.Position.Longitude.Sign()) {
				if (!item.PhenomGlyph.IsEmpty())
					item.PhenomGlyph += L" | ";
				if (!item.PhenomText.IsEmpty())
					item.PhenomText += L" | ";
				auto ingress = m_Calc.CalcPlanetIngress(c.Planet, item.Date, c.Position.Speed < 0);
				item.PhenomGlyph += DefaultFont::Get().GetPlanetGlyphAsString(c.Planet) + CString(L" ") +
					DefaultFont::Get().GetSignGlyphAsString(c.Position.Longitude.Sign());
				item.PhenomText += Helpers::GetPlanetName(c.Planet) + CString(L" to ") +
					Helpers::GetZodiacSignName(c.Position.Longitude.Sign()).Left(3);
				auto dt = L" (" + Helpers::FormatDateTime(ToLocal(ingress.Time), DateTimeFormatOptions::TimeOnly) + L")";
				item.PhenomGlyph += dt;
				item.PhenomText += dt;
			}
			//
			// Retro/Direct
			//
			bool direct = c.Position.Speed > 0 && p.Position.Speed < 0;
			bool retro = c.Position.Speed < 0 && p.Position.Speed > 0;
			if (direct || retro) {
				auto station = m_Calc.CalcPlanetStation(c.Planet, item.Date);
				if (!item.PhenomGlyph.IsEmpty())
					item.PhenomGlyph += L" | ";
				if (!item.PhenomText.IsEmpty())
					item.PhenomText += L" | ";
				if (direct) {
					item.PhenomGlyph += DefaultFont::Get().GetPlanetGlyphAsString(c.Planet) + CString(L" ") + DefaultFont::Get().GetDirectGlyphAsString();
					item.PhenomText += Helpers::GetPlanetName(c.Planet) + CString(L" D");
				}
				else {
					item.PhenomGlyph += DefaultFont::Get().GetPlanetGlyphAsString(c.Planet) + CString(L" ") + DefaultFont::Get().GetRetroGlyphAsString();
					item.PhenomText += Helpers::GetPlanetName(c.Planet) + CString(L" R");
				}
				auto dt = L" (" + Helpers::FormatDateTime(ToLocal(station.Time), DateTimeFormatOptions::TimeOnly) + L")";
				item.PhenomGlyph += dt;
				item.PhenomText += dt;
			}
		}

		//
		// eclipses, when they are asked for: at the new moon or full moon, which is the Sun and Moon in conjunction or opposition
		//
		if (m_ShowEclipses) {
			const double from = item.Date.Julian(), to = next.Date.Julian();
			EnsureEclipses(to);
			for (auto const& eclipse : m_Eclipses) {
				double jd = eclipse.Maximum.Julian();
				if (jd < from || jd >= to)
					continue;
				if (!item.PhenomGlyph.IsEmpty())
					item.PhenomGlyph += L" | ";
				if (!item.PhenomText.IsEmpty())
					item.PhenomText += L" | ";
				// the time; with steps longer than a day the date too
				auto when = L" (" + Helpers::FormatDateTime(ToLocal(FromJd(jd)), to - from < 1.5 ? DateTimeFormatOptions::TimeOnly : DateTimeFormatOptions::None).Trim() + L")";
				auto& font = DefaultFont::Get();
				// the glyph font has no letters: Sun, conjunction or opposition, Moon
				item.PhenomGlyph += font.GetPlanetGlyphAsString(Planet::Sun) + CString(L" ") +
					font.GetAspectGlyphAsString(eclipse.Solar ? AspectType::Conjunction : AspectType::Opposition) + L" " + font.GetPlanetGlyphAsString(Planet::Moon) + when;
				item.PhenomText += CString(eclipse.Solar ? L"Solar " : L"Lunar ") + EclipseKindName(eclipse.Kind) + L" eclipse" + when;
				item.HasEclipse = true;
			}
		}

		//
		// the exact aspects between the bodies, when they are asked for
		//
		if (m_ShowTransits) {
			CalcExtras(row);
			if (!item.TransitText.IsEmpty()) {
				if (!item.PhenomGlyph.IsEmpty())
					item.PhenomGlyph += L" | ";
				if (!item.PhenomText.IsEmpty())
					item.PhenomText += L" | ";
				item.PhenomGlyph += item.TransitGlyph;
				item.PhenomText += item.TransitText;
			}
		}
	}
	return glyphs ? item.PhenomGlyph : item.PhenomText;
}

void CEphemerisView::CreateFonts() {
	// at the DPI of the window
	UINT dpi = DpiHelper::GetDpi(m_hWnd);
	Helpers::PointFont(m_Font, m_FontSize, L"HamburgSymbols", dpi);
	// the text font the user chose with Options > Font, or Consolas; its size is the toolbar's
	LOGFONT lf = AppSettings::Get().TextFont();
	if (lf.lfFaceName[0] == 0) {
		lf = {};
		wcscpy_s(lf.lfFaceName, L"Consolas");
		lf.lfWeight = FW_NORMAL;
	}
	lf.lfHeight = m_FontSize;
	Helpers::PointFontIndirect(m_StdFont, lf, dpi);
}

void CEphemerisView::UpdateViewUI() {
	auto& ui = Frame()->GetUI();
	ui.UISetCheck(ID_VIEW_GLYPHS, (m_FormatOptions & FormatOptions::UseGlyphs) == FormatOptions::UseGlyphs);
	ui.UISetCheck(ID_VIEW_SECONDS, (m_FormatOptions & FormatOptions::ShowSeconds) == FormatOptions::ShowSeconds);
	ui.UIEnable(ID_FONT_BIGGER, m_FontSize < 180);
	ui.UIEnable(ID_FONT_SMALLER, m_FontSize > 70);
	ui.UIEnable(ID_FILE_EXPORT, TRUE);
	ui.UIEnable(ID_FILE_PRINT, TRUE);
	ui.UIEnable(ID_FILE_PRINT_PREVIEW, TRUE);
	ui.UISetCheck(ID_VIEW_GRIDLINES, (m_List.GetExtendedListViewStyle() & LVS_EX_GRIDLINES) != 0);
	ui.UISetCheck(ID_EPHEMERIS_EVENTSONLY, m_EventsOnly);
}

void CEphemerisView::UpdateNowStrip() {
	if (!m_NowStrip)
		return;

	// The whole line is in the glyph font when glyphs are on (the digits are in it too, like in the list),
	// with planet names instead of glyphs when they are off.
	bool glyphs = (m_FormatOptions & FormatOptions::UseGlyphs) == FormatOptions::UseGlyphs;
	// the time is read once: the label shows it to the second, and it is what the positions are for
	SYSTEMTIME st;
	::GetSystemTime(&st);
	DateTime now(st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond + st.wMilliseconds / 1000.0, true);
	// The positions depend only on the instant, which is what UT is; the label shows it as this machine's local time
	// (and how far that is from UT), which is the clock the user is looking at.
	SYSTEMTIME local;
	::GetLocalTime(&local);
	FILETIME ftUt, ftLocal;
	::SystemTimeToFileTime(&st, &ftUt);
	::SystemTimeToFileTime(&local, &ftLocal);
	auto diff = [](FILETIME const& f) { return (long long)((ULARGE_INTEGER{ f.dwLowDateTime, f.dwHighDateTime }).QuadPart); };
	int offset = (int)std::llround((diff(ftLocal) - diff(ftUt)) / 600000000.0);	// minutes east of UT
	CString label;
	label.Format(L"%04d/%02d/%02d %02d:%02d:%02d (UTC%c%02d:%02d) |", local.wYear, local.wMonth, local.wDay, local.wHour, local.wMinute, local.wSecond,
		offset < 0 ? L'-' : L'+', abs(offset) / 60, abs(offset) % 60);
	CString text;
	for (auto p : m_Planets) {
		// only the planets proper (Sun to Pluto); the nodes, Lilith, Chiron and the asteroids stay in the list's columns
		if (p > Planet::Pluto)
			continue;
		auto pos = m_Calc.CalcPlanet(p, now);
		pos.Longitude.Flags |= (pos.Speed < 0 ? AstroPointFlags::Retro : AstroPointFlags::None);
		if (!text.IsEmpty())
			text += L"    ";
		text += glyphs ? (PCWSTR)DefaultFont::Get().GetPlanetGlyphAsString(p) : (PCWSTR)CString(Helpers::GetPlanetName(p)).Left(3);
		text += L" " + Helpers::FormatLongitude(pos.Longitude, m_FormatOptions);
	}
	// Tinted purple while the Moon is void of course (only if the void column is on). The periods come from a fresh
	// calculation around now, so they don't depend on the rows the list has looked at.
	// After the positions, how long until the void ends (or, between voids, until the next one starts).
	bool isVoid = false;
	CString note;
	if (m_ShowVoid) {
		double jd = now.Julian();
		for (auto const& period : m_Calc.CalcVoidOfCourse(FromJd(jd - 3), FromJd(jd + 4))) {
			if (period.End.Julian() <= jd)
				continue;
			isVoid = period.Start.Julian() <= jd;
			double until = isVoid ? period.End.Julian() : period.Start.Julian();
			int minutes = (int)((until - jd) * 1440);
			// a day or more: "1d 07:05"
			CString days;
			if (minutes >= 1440)
				days.Format(L"%dd ", minutes / 1440);
			note.Format(L"| VOC %s in %s%02d:%02d", isVoid ? L"ending" : L"starting", (PCWSTR)days, minutes % 1440 / 60, minutes % 60);
			// and when, in local time like the label: the time alone if it is today, otherwise the date too
			auto at = ToLocal(isVoid ? period.End : period.Start);
			CString when;
			if (at.Year() == local.wYear && at.Month() == local.wMonth && at.Day() == local.wDay)
				when.Format(L" at %02d:%02d", at.Hour(), at.Minute());
			else
				when.Format(L" at %04d/%02d/%02d %02d:%02d", at.Year(), at.Month(), at.Day(), at.Hour(), at.Minute());
			note += when;
			break;
		}
	}
	m_NowStrip.SetText(label, m_StdFont, text, glyphs ? m_Font : m_StdFont, isVoid, note);

	// the band is as high as the text
	CClientDC dc(m_NowStrip);
	auto old = dc.SelectFont(glyphs ? m_Font : m_StdFont);
	TEXTMETRIC tm;
	dc.GetTextMetrics(&tm);
	dc.SelectFont(old);
	int height = tm.tmHeight + DpiHelper::Scale(8, m_hWnd);
	CReBarCtrl rebar(m_hWndToolBar);
	REBARBANDINFO info{ sizeof(info), RBBIM_CHILDSIZE };
	rebar.GetBandInfo(NowBand, &info);
	if ((int)info.cyMinChild != height) {
		info.cyMinChild = info.cyChild = info.cyMaxChild = height;
		rebar.SetBandInfo(NowBand, &info);
		UpdateLayout();
	}
}

void CEphemerisView::ApplyRowHeight() {
	// the rows are as high as the list's (empty) images: a sixth of the font size in tenths of a point, at 96 DPI
	auto images = m_List.GetImageList(LVSIL_SMALL);
	images.SetIconSize(1, DpiHelper::Scale(m_FontSize / 6, m_hWnd));
	m_List.SetImageList(images, LVSIL_SMALL);
}

void CEphemerisView::OnDpiChanged(UINT) {
	// the fonts, the rows and the columns for the new DPI, the toolbar and the strip of the planets now
	CreateFonts();
	ApplyRowHeight();
	m_Strip.Update();
	UpdateNowStrip();
	AutoSizeColumns();
	UpdateLayout();
	m_List.RedrawWindow();
}

void CEphemerisView::AutoSizeColumns() {
	m_List.SetRedraw(FALSE);
	int count = m_List.GetHeader().GetItemCount();
	for (int i = 0; i < count; i++) {
		m_List.SetColumnWidth(i, LVSCW_AUTOSIZE);
		if (int least = DpiHelper::Scale(100, m_hWnd); m_List.GetColumnWidth(i) < least)
			m_List.SetColumnWidth(i, least);
	}
	m_List.SetRedraw(TRUE);
}

LRESULT CEphemerisView::OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
	// what the toolbar and the options dialog were set to last time (or the defaults)
	auto& settings = AppSettings::Get();
	m_FontSize = std::clamp(settings.EphemerisFontSize(), 70, 180);
	m_FormatOptions = FormatOptions::ShowDegreeGlyph;
	if (settings.EphemerisGlyphs())
		m_FormatOptions |= FormatOptions::UseGlyphs;
	if (settings.EphemerisSeconds())
		m_FormatOptions |= FormatOptions::ShowSeconds;
	m_Increment = std::clamp(settings.EphemerisStep(), 1, (int)EphemerisSettings::MaxStep);
	m_ShowEclipses = settings.EphemerisEclipses() && m_Increment <= EphemerisSettings::MaxEclipseStep;
	m_ShowVoid = settings.EphemerisVoid() && m_Increment <= EphemerisSettings::MaxVoidStep;
	m_ShowTransits = settings.EphemerisTransits() && m_Increment <= EphemerisSettings::MaxTransitStep;
	m_TransitsNoMoon = settings.EphemerisTransitsNoMoon();
	m_TransitsSunMoon = settings.EphemerisTransitsSunMoon();
	m_TimeOfDay = static_cast<TimeOfDay>(std::clamp(settings.EphemerisTime(), 0, 3));
	// the bodies: numbers of Planet values separated by commas
	m_Planets.clear();
	{
		CString bodies(settings.EphemerisBodies().c_str());
		int position = 0;
		for (auto token = bodies.Tokenize(L",", position); !token.IsEmpty(); token = bodies.Tokenize(L",", position)) {
			int value = _wtoi(token);
			auto planet = static_cast<Planet>(value);
			if (value >= 0 && value < (int)Planet::NumPlanets && planet != Planet::Earth && planet != Planet::PartOfFortune &&
				std::find(m_Planets.begin(), m_Planets.end(), planet) == m_Planets.end())
				m_Planets.push_back(planet);
		}
	}
	if (m_Planets.empty()) {
		m_Planets = Helpers::GetStandardPlanets();
		m_Planets.push_back(Planet::Chiron);
		m_Planets.push_back(Planet::Lilith);
		m_Planets.push_back(Planet::TrueNode);
	}

	m_hWndClient = m_List.Create(m_hWnd, rcDefault, nullptr,
		WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | 0*WS_CLIPCHILDREN
		| LVS_OWNERDATA | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER);
	m_List.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | (settings.EphemerisGridLines() ? LVS_EX_GRIDLINES : 0));
	CImageList images;
	images.Create(1, 16, ILC_COLOR32, 0, 1);
	m_List.SetImageList(images, LVSIL_SMALL);
	ApplyRowHeight();

	m_ColorOptions = WTLHelper::IsDarkMode() ? DarkColors : ColorOptions();

	ToolBarButtonInfo buttons[] = {
		{ ID_VIEW_GLYPHS, IDI_GLYPH, BTNS_CHECK, L"Glyphs" },
		{ ID_VIEW_SECONDS, IDI_CLOCK, BTNS_CHECK, L"Seconds" },
		{ 0 },
		{ ID_FONT_BIGGER, IDI_FONT_BIGGER },
		{ ID_FONT_SMALLER, IDI_FONT_SMALLER },
		{ ID_FONT_SIZE_DEFAULT, IDI_FONT_SIZE_DEFAULT },
		{ ID_VIEW_GRIDLINES, IDI_GRID, BTNS_CHECK },
		{ 0 },
		{ ID_EPHEMERIS_EVENTSONLY, IDI_EVENT, BTNS_CHECK, L"Events only" },
		{ ID_EPHEMERIS_OPTIONS, IDI_OPTIONS, 0, L"Options" },
	};

	CreateSimpleReBar(ATL_SIMPLE_REBAR_NOBORDER_STYLE);
	CToolBarCtrl tb(m_Strip.Create(m_hWndToolBar, buttons, _countof(buttons)));

	// The label and the time of day combo box live inside the toolbar, on separators made as wide as they are (made before
	// the toolbar joins the rebar, which sizes the band from its buttons).
	m_Strip.AddSeparator(10);
	int labelSlot = m_Strip.AddSeparator(80);	// "Time of day:"
	int comboSlot = m_Strip.AddSeparator(120);	// the choice

	AddSimpleReBarBand(tb);
	Frame()->AddToolBarToUI(tb);
	CreateFonts();

	{
		m_TimeLabel.Create(tb, rcDefault, L"Time of day:", WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_CENTERIMAGE);
		m_Strip.Place(m_TimeLabel, labelSlot);
		m_TimeCombo.Create(tb, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST, 0, IDC_EPH_TIME);
		m_Strip.Place(m_TimeCombo, comboSlot, 22, 120);
		// in the order of TimeOfDay
		for (auto text : { L"00:00 UT", L"12:00 UT", L"00:00 local", L"12:00 local" })
			m_TimeCombo.AddString(text);
		m_TimeCombo.SetCurSel(static_cast<int>(m_TimeOfDay));
	}

	// a second toolbar line with where the planets are right now
	{
		CClientDC dc(m_hWnd);
		auto old = dc.SelectFont(m_Font);
		TEXTMETRIC tm;
		dc.GetTextMetrics(&tm);
		dc.SelectFont(old);
		RECT rcStrip{ 0, 0, 100, tm.tmHeight + DpiHelper::Scale(8, m_hWnd) };
		m_NowStrip.Create(m_hWndToolBar, rcStrip, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS);
		AddSimpleReBarBand(m_NowStrip, nullptr, TRUE, 0, TRUE);
		UpdateNowStrip();
		SetTimer(NowTimerId, NowIntervalMs);
	}

	RebuildColumns();

	m_StartTime = DateTime::Today();
	m_StartTime = m_StartTime.AddDays(-30);
	m_Items.reserve(RowCount + 1);
	m_EventsOnly = settings.EphemerisEventsOnly() != 0;
	tb.CheckButton(ID_EPHEMERIS_EVENTSONLY, m_EventsOnly);	// the shared UI map may already think it is in this state
	ApplyFilter();

	DarkMode::setDarkWndNotifySafe(m_hWnd);

	return 0;
}

void CEphemerisView::SaveSettings() {
	auto& settings = AppSettings::Get();
	settings.EphemerisGlyphs((m_FormatOptions & FormatOptions::UseGlyphs) == FormatOptions::UseGlyphs ? 1 : 0);
	settings.EphemerisSeconds((m_FormatOptions & FormatOptions::ShowSeconds) == FormatOptions::ShowSeconds ? 1 : 0);
	settings.EphemerisGridLines((m_List.GetExtendedListViewStyle() & LVS_EX_GRIDLINES) ? 1 : 0);
	settings.EphemerisEventsOnly(m_EventsOnly ? 1 : 0);
	settings.EphemerisFontSize(m_FontSize);
	settings.EphemerisStep((int)std::lround(m_Increment));
	settings.EphemerisEclipses(m_ShowEclipses ? 1 : 0);
	settings.EphemerisVoid(m_ShowVoid ? 1 : 0);
	settings.EphemerisTransits(m_ShowTransits ? 1 : 0);
	settings.EphemerisTransitsNoMoon(m_TransitsNoMoon ? 1 : 0);
	settings.EphemerisTransitsSunMoon(m_TransitsSunMoon ? 1 : 0);
	settings.EphemerisTime(static_cast<int>(m_TimeOfDay));
	std::wstring bodies;
	for (auto planet : m_Planets) {
		if (!bodies.empty())
			bodies += L',';
		bodies += std::to_wstring(static_cast<int>(planet));
	}
	settings.EphemerisBodies(bodies);
}

LRESULT CEphemerisView::OnViewGlyphs(WORD, WORD, HWND, BOOL&) {
	m_FormatOptions ^= FormatOptions::UseGlyphs;
	SaveSettings();
	UpdateNowStrip();
	UpdateList();
	AutoSizeColumns();
	m_List.RedrawWindow();

	return 0;
}

LRESULT CEphemerisView::OnViewSeconds(WORD, WORD, HWND, BOOL&) {
	m_FormatOptions ^= FormatOptions::ShowSeconds;
	SaveSettings();
	UpdateNowStrip();
	UpdateList();
	AutoSizeColumns();
	m_List.RedrawWindow();

	return 0;
}

LRESULT CEphemerisView::OnChangeFontSize(WORD, WORD id, HWND, BOOL&) {
	if (id == ID_FONT_SIZE_DEFAULT)
		m_FontSize = 100;
	else
		m_FontSize += id == ID_FONT_BIGGER ? 8 : -8;
	ApplyRowHeight();

	CreateFonts();
	SaveSettings();
	UpdateNowStrip();
	AutoSizeColumns();
	m_List.RedrawWindow();
	UpdateViewUI();

	return 0;
}

LRESULT CEphemerisView::OnViewGridLines(WORD, WORD, HWND, BOOL&) {
	auto style = m_List.GetExtendedListViewStyle() ^ LVS_EX_GRIDLINES;
	m_List.SetExtendedListViewStyle(style, LVS_EX_GRIDLINES);
	SaveSettings();

	return 0;
}

CString CEphemerisView::PlainCellText(int row, ColumnType type) {
	EnsureRows(row + 2);
	if (type == ColumnType::Time)
		return Helpers::FormatDateTime(ToLocal(RowTime(row))).Trim();
	if (type == ColumnType::Phenom)
		return GetRowPhenom(row, false);
	if (type == ColumnType::MoonVoid) {
		CalcExtras(row);
		return m_Items[row].VoidText;
	}

	auto& pp = m_Items[row].Planets[int(type) - int(ColumnType::Planet)];
	auto longitude = pp.Position.Longitude;
	if (pp.Position.Speed < 0)
		longitude.Flags |= AstroPointFlags::Retro;
	return Helpers::FormatLongitude(longitude, m_FormatOptions & ~FormatOptions::UseGlyphs);
}

CString CEphemerisView::BuildTable(std::vector<int> const& rows, bool csv) {
	const wchar_t separator = csv ? L',' : L'\t';
	auto cell = [&](CString text) {
		if (csv) {
			if (text.FindOneOf(L",\"\r\n") >= 0) {
				text.Replace(L"\"", L"\"\"");
				text = L"\"" + text + L"\"";
			}
		}
		else {
			text.Replace(L'\t', L' ');
		}
		return text;
	};

	int count = m_List.GetHeader().GetItemCount();
	std::vector<int> order(count);
	m_List.GetColumnOrderArray(count, order.data());
	auto columns = GetColumnManager(m_List);

	CString table;
	for (int i = 0; i < count; i++) {
		WCHAR name[128]{};
		LVCOLUMN column{ LVCF_TEXT };
		column.pszText = name;
		column.cchTextMax = _countof(name);
		m_List.GetColumn(order[i], &column);
		if (i > 0)
			table += separator;
		table += cell(name);
	}
	table += L"\r\n";

	for (int row : rows) {
		for (int i = 0; i < count; i++) {
			if (i > 0)
				table += separator;
			table += cell(PlainCellText(DataRow(row), columns->GetColumnTag<ColumnType>(order[i])));
		}
		table += L"\r\n";
	}
	return table;
}

void CEphemerisView::RebuildColumns() {
	auto cm = GetColumnManager(m_List);
	cm->Clear();
	cm->AddColumn(L"Date", LVCFMT_LEFT, 120, ColumnType::Time);
	int i = 0;
	for (auto& p : m_Planets)
		cm->AddColumn(Helpers::GetPlanetName(p), LVCFMT_LEFT, 100, ColumnType(int(ColumnType::Planet) + i++));
	cm->AddColumn(L"Phenomena", LVCFMT_LEFT, 320, ColumnType::Phenom);
	if (m_ShowVoid)
		cm->AddColumn(L"Moon void of course", LVCFMT_LEFT, 200, ColumnType::MoonVoid);
	cm->UpdateColumns();
}

void CEphemerisView::ApplySettings(EphemerisSettings const& settings) {
	CWaitCursor wait;
	m_StartTime = settings.Start;
	m_Increment = settings.Step;
	m_Planets = settings.Planets;
	m_ShowEclipses = settings.Eclipses;
	m_ShowVoid = settings.VoidOfCourse;
	m_ShowTransits = settings.Transits;
	m_TransitsNoMoon = settings.TransitsNoMoon;
	m_TransitsSunMoon = settings.TransitsSunMoon;
	SaveSettings();

	m_Items.clear();
	m_Items.reserve(RowCount + 1);
	m_Eclipses.clear();
	m_EclipsesUntil = 0;
	m_Voids.clear();
	m_VoidsUntil = 0;

	m_List.SetItemCount(0);
	RebuildColumns();
	ApplyFilter();
	m_List.EnsureVisible(0, FALSE);
	m_List.RedrawWindow();
	UpdateNowStrip();
}

LRESULT CEphemerisView::OnTimeOfDayChanged(WORD, WORD, HWND, BOOL&) {
	int selected = m_TimeCombo.GetCurSel();
	if (selected < 0 || selected == static_cast<int>(m_TimeOfDay))
		return 0;
	m_TimeOfDay = static_cast<TimeOfDay>(selected);

	// every row's moment changes: start the list over, as for new options
	EphemerisSettings settings;
	settings.Start = m_StartTime;
	settings.Step = m_Increment;
	settings.Planets = m_Planets;
	settings.Eclipses = m_ShowEclipses;
	settings.VoidOfCourse = m_ShowVoid;
	settings.Transits = m_ShowTransits;
	settings.TransitsNoMoon = m_TransitsNoMoon;
	settings.TransitsSunMoon = m_TransitsSunMoon;
	ApplySettings(settings);
	m_List.SetFocus();
	return 0;
}

LRESULT CEphemerisView::OnOptions(WORD, WORD, HWND, BOOL&) {
	EphemerisSettings settings;
	settings.Start = m_StartTime;
	settings.Step = m_Increment;
	settings.Planets = m_Planets;
	settings.Eclipses = m_ShowEclipses;
	settings.VoidOfCourse = m_ShowVoid;
	settings.Transits = m_ShowTransits;
	settings.TransitsNoMoon = m_TransitsNoMoon;
	settings.TransitsSunMoon = m_TransitsSunMoon;

	CEphemerisOptionsDlg dlg;
	dlg.SetSettings(settings);
	if (dlg.DoModal(m_hWnd) == IDOK)
		ApplySettings(dlg.GetSettings());
	return 0;
}


void CEphemerisView::EnsureEclipses(double until) const {
	if (m_EclipsesUntil == 0)
		m_EclipsesUntil = m_StartTime.Julian() - 1;
	while (m_EclipsesUntil < until) {
		double to = std::max(until, m_EclipsesUntil + 366);
		auto found = m_Calc.CalcEclipses(FromJd(m_EclipsesUntil), FromJd(to));
		m_Eclipses.insert(m_Eclipses.end(), found.begin(), found.end());
		m_EclipsesUntil = to;
	}
}

void CEphemerisView::EnsureVoids(double until) const {
	if (m_VoidsUntil == 0)
		m_VoidsUntil = m_StartTime.Julian() - 1;
	while (m_VoidsUntil < until) {
		double to = std::max(until, m_VoidsUntil + 30);
		// the first period found is the one that was in progress at the end of the last stretch: the same one again
		for (auto const& period : m_Calc.CalcVoidOfCourse(FromJd(m_VoidsUntil), FromJd(to)))
			if (m_Voids.empty() || period.End.Julian() > m_Voids.back().End.Julian() + 1e-6)
				m_Voids.push_back(period);
		m_VoidsUntil = to;
	}
}

void CEphemerisView::CalcExtras(int row) const {
	auto& item = m_Items[row];
	if (item.ExtrasCalculated)
		return;
	item.ExtrasCalculated = true;

	// the stretch of time the row stands for: from its date to the next row's
	const double from = item.Date.Julian(), to = m_Items[row + 1].Date.Julian();
	const bool oneDay = to - from < 1.5;
	// times only when the rows are days; with longer steps the date is needed as well
	auto stamp = [&](double jd) {
		return Helpers::FormatDateTime(ToLocal(FromJd(jd)), oneDay ? DateTimeFormatOptions::TimeOnly : DateTimeFormatOptions::None).Trim();
	};

	if (m_ShowVoid) {
		double voidTime = 0;
		EnsureVoids(to);
		for (auto const& period : m_Voids) {
			double start = period.Start.Julian(), end = period.End.Julian();
			if (end <= from || start >= to)
				continue;
			bool startsHere = start >= from, endsHere = end < to;
			voidTime += std::min(end, to) - std::max(start, from);
			// In words for the plain font; with glyphs, numbers and dashes only for the glyph font, which has no letters (a
			// dash is the open end of a void that began before the row or goes on after it).
			// The last aspect goes right after the start time, before any dash.
			CString text, glyphs;
			if (startsHere) {
				text = (endsHere ? L"" : L"from ") + stamp(start);
				glyphs = stamp(start);
				if (period.WholeSign) {
					text += L" (no aspect in the sign)";
					glyphs += L" (-)";
				}
				else {
					auto type = MajorAspectType(period.LastAngle);
					text += L" (" + CString(Helpers::GetAspectName(type)).MakeLower() + L" " + Helpers::GetPlanetName(period.LastPlanet) + L")";
					glyphs += L" (" + DefaultFont::Get().GetAspectGlyphAsString(type) + L" " + DefaultFont::Get().GetPlanetGlyphAsString(period.LastPlanet) + L")";
				}
				if (endsHere) {
					text += L" - " + stamp(end);
					glyphs += L" - " + stamp(end);
				}
				else
					glyphs += L" -";
			}
			else if (endsHere) {
				text = L"until " + stamp(end);
				glyphs = L"- " + stamp(end);
			}
			else {
				text = L"all through";
				glyphs = L"-";
			}
			if (!item.VoidText.IsEmpty()) {
				item.VoidText += L" | ";
				item.VoidGlyph += L" | ";
			}
			item.VoidText += text;
			item.VoidGlyph += glyphs;
		}
		item.VoidFraction = std::clamp(voidTime / (to - from), 0.0, 1.0);
	}

	if (m_ShowTransits) {
		// the exact aspects between the listed bodies: "Sun square Mars (14.05)", with glyphs "☉ □ ♂ (14.05)"
		auto& font = DefaultFont::Get();
		auto bodies = m_Planets;
		if (m_TransitsNoMoon)
			std::erase(bodies, Planet::Moon);
		auto aspects = m_Calc.CalcExactAspects(bodies, FromJd(from), FromJd(to));
		// the Sun/Moon aspects (the lunar phases) if asked for, when the list above doesn't have them already:
		// the Moon left out, or the Sun or the Moon not among the columns
		auto has = [&](Planet p) { return std::find(bodies.begin(), bodies.end(), p) != bodies.end(); };
		if (m_TransitsSunMoon && !(has(Planet::Sun) && has(Planet::Moon))) {
			auto lunar = m_Calc.CalcExactAspects({ Planet::Sun, Planet::Moon }, FromJd(from), FromJd(to));
			aspects.insert(aspects.end(), lunar.begin(), lunar.end());
			std::stable_sort(aspects.begin(), aspects.end(), [](auto const& x, auto const& y) { return x.Time.Julian() < y.Time.Julian(); });
		}
		for (auto const& aspect : aspects) {
			auto type = MajorAspectType(aspect.Angle);
			auto when = L" (" + stamp(aspect.Time.Julian()) + L")";
			if (!item.TransitText.IsEmpty()) {
				item.TransitText += L" | ";
				item.TransitGlyph += L" | ";
			}
			item.TransitText += Helpers::GetPlanetName(aspect.Planet1) + CString(L" ") + CString(Helpers::GetAspectName(type)).MakeLower() +
				L" " + Helpers::GetPlanetName(aspect.Planet2) + when;
			item.TransitGlyph += font.GetPlanetGlyphAsString(aspect.Planet1) + CString(L" ") + font.GetAspectGlyphAsString(type) +
				L" " + font.GetPlanetGlyphAsString(aspect.Planet2) + when;
		}
	}
}

LRESULT CEphemerisView::OnEditCopy(WORD, WORD, HWND, BOOL&) {
	// the selected rows, as text for a spreadsheet or a text editor
	std::vector<int> rows;
	for (int row = m_List.GetNextItem(-1, LVNI_SELECTED); row >= 0; row = m_List.GetNextItem(row, LVNI_SELECTED))
		rows.push_back(row);
	if (rows.empty())
		return 0;

	CWaitCursor wait;
	if (!Helpers::CopyTextToClipboard(m_hWnd, BuildTable(rows, false)))
		AtlMessageBox(m_hWnd, L"The rows could not be copied to the clipboard.", L"Astro Studio", MB_ICONWARNING);
	return 0;
}

LRESULT CEphemerisView::OnExport(WORD, WORD, HWND, BOOL&) {
	static constexpr wchar_t filter[] = L"CSV files (*.csv)\0*.csv\0All files (*.*)\0*.*\0";
	CSimpleFileDialog dlg(FALSE, L"csv", L"Ephemeris", OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_EXPLORER | OFN_ENABLESIZING, filter, m_hWnd);
	WTLHelper::SuspendHook();
	auto ok = dlg.DoModal(m_hWnd) == IDOK;
	WTLHelper::ResumeHook();
	if (!ok)
		return 0;

	// every row of the list
	CWaitCursor wait;
	std::vector<int> rows(m_List.GetItemCount());
	for (int i = 0; i < (int)rows.size(); i++)
		rows[i] = i;
	CString table = BuildTable(rows, true);

	Helpers::SaveTextFileUtf8(m_hWnd, dlg.m_szFileName, table, L"The ephemeris");
	return 0;
}

LRESULT CEphemerisView::OnPrint(WORD, WORD id, HWND, BOOL&) {
	// every row of the list, in words, on as many pages as it takes (with many columns the paper is turned)
	std::unique_ptr<Printing::TableDocument> document;
	{
		CWaitCursor wait;
		std::vector<int> rows(m_List.GetItemCount());
		for (int i = 0; i < (int)rows.size(); i++)
			rows[i] = i;
		auto table = Printing::TableFromText(BuildTable(rows, false));
		bool wide = table.Headers.size() > 8;
		document = std::make_unique<Printing::TableDocument>(L"Ephemeris", L"", std::move(table), wide);
	}
	if (id == ID_FILE_PRINT_PREVIEW)
		Printing::Preview(m_hWnd, *document);
	else
		Printing::Print(m_hWnd, *document);
	return 0;
}

LRESULT CEphemerisView::OnNewChart(WORD, WORD, HWND, BOOL&) {
	int selected = m_List.GetSelectionMark();
	if (selected < 0 || selected >= (int)m_Items.size()) {
		Frame()->NewChartWithDialog();	// now, in this machine's time zone
		return 0;
	}

	// A chart from an ephemeris row is for the moment the row is for (see RowTime).
	// The dialog shows it, like any time, as local time in this machine's zone; UT is calculated from that.
	selected = DataRow(selected);
	if (selected >= (int)m_Items.size()) {
		Frame()->NewChartWithDialog();
		return 0;
	}
	auto info = Frame()->DefaultChartInfo();
	info.Time = m_Items[selected].Date;
	info.TimeZone = TimeZones::Machine();
	Frame()->NewChartWithDialog(&info);

	return 0;
}

void CEphemerisView::ApplyFilter() {
	m_Shown.clear();
	if (m_EventsOnly) {
		// every row's phenomena have to be known: with transits on this takes a moment
		CWaitCursor wait;
		EnsureRows(RowCount + 1);
		for (int row = 0; row < RowCount; row++)
			if (!GetRowPhenom(row, false).IsEmpty())
				m_Shown.push_back(row);
	}
	m_List.SetItemCount(m_EventsOnly ? (int)m_Shown.size() : RowCount);
	m_List.RedrawWindow();
}

LRESULT CEphemerisView::OnEventsOnly(WORD, WORD, HWND, BOOL&) {
	// keep the date at the top of the list in view as far as it can be
	int top = DataRow(m_List.GetTopIndex());
	m_EventsOnly = !m_EventsOnly;
	SaveSettings();
	ApplyFilter();
	int index = top;
	if (m_EventsOnly)
		index = (int)(std::lower_bound(m_Shown.begin(), m_Shown.end(), top) - m_Shown.begin());
	if (int count = m_List.GetItemCount(); count > 0) {
		index = std::min(index, count - 1);
		// to the end first, so that the row comes up at the top rather than at the bottom
		m_List.EnsureVisible(count - 1, FALSE);
		m_List.EnsureVisible(index, FALSE);
	}
	UpdateViewUI();
	return 0;
}

LRESULT CEphemerisView::OnDestroy(UINT, WPARAM, LPARAM, BOOL& handled) {
	KillTimer(NowTimerId);
	handled = FALSE;
	return 0;
}

LRESULT CEphemerisView::OnTimer(UINT, WPARAM id, LPARAM, BOOL& handled) {
	if (id != NowTimerId) {
		handled = FALSE;
		return 0;
	}
	UpdateNowStrip();
	return 0;
}

LRESULT CEphemerisView::OnThemeChanged(UINT, WPARAM, LPARAM, BOOL&) {
	m_ColorOptions = WTLHelper::IsDarkMode() ? DarkColors : ColorOptions();
	m_NowStrip.Invalidate();
	m_List.RedrawWindow();
	return 0;
}

