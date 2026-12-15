// AstroStudio.cpp : main source file for AstroStudio.exe
//

#include "pch.h"
#include "MainFrm.h"
#include <WTLHelper.h>
#include "AppSettings.h"
#include "AspectOptions.h"
#include "WheelOptions.h"
#include "MidpointSettings.h"
#include "ChartColors.h"
#include "CommandLine.h"
#include "ExportJob.h"

CAppModule _Module;
AppSettings g_Settings;

int Run(LPTSTR /*lpstrCmdLine*/ = nullptr, int nCmdShow = SW_SHOWDEFAULT) {
	CMessageLoop theLoop;
	_Module.AddMessageLoop(&theLoop);

	CMainFrame wndMain;

	if (wndMain.CreateEx() == nullptr) {
		ATLTRACE(_T("Main window creation failed!\n"));
		return 0;
	}

	// where the window was when the program was last closed, if that place is still on a screen
	auto wp = AppSettings::Get().MainWindowPlacement();
	if (wp.length == sizeof(wp) && ::MonitorFromRect(&wp.rcNormalPosition, MONITOR_DEFAULTTONULL)) {
		if (wp.showCmd == SW_SHOWMINIMIZED) {
			wp.showCmd = SW_SHOWNORMAL;
			AppSettings::Get().MainWindowPlacement(wp);
		}
		AppSettings::Get().LoadWindowPosition(wndMain, L"MainWindowPlacement");
	}
	else {
		wndMain.ShowWindow(nCmdShow);
	}

	int nRet = theLoop.Run();

	_Module.RemoveMessageLoop();
	return nRet;
}

int WINAPI _tWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, LPTSTR lpstrCmdLine, int nCmdShow) {
	HRESULT hRes = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	ATLASSERT(SUCCEEDED(hRes));

	AtlInitCommonControls(ICC_BAR_CLASSES | ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES);

	hRes = _Module.Init(nullptr, hInstance);
	ATLASSERT(SUCCEEDED(hRes));

	AppSettings::Get().Load(AppSettings::RegistryKey);
	AstroCalculator::SetDefaultZodiac(AppSettings::Get().ZodiacMode());
	AspectOptions::LoadFromSettings();
	WheelOptions::LoadFromSettings();
	MidpointSettings::LoadFromSettings();
	D2DResources::Get().TextFontFamily(AppSettings::Get().TextFont().lfFaceName);
	ChartColors::LoadFromSettings();

	// started to export charts (AstroStudio.exe --help): no windows, and nothing is saved to the settings
	if (auto args = ExportCommand::SplitCommandLine(lpstrCmdLine); CommandLine::IsCommand(args)) {
		int code = CommandLine::Run(args);
		_Module.Term();
		::CoUninitialize();
		return code;
	}

	// dark or not as the user last chose, and as the system is until then
	int dark = AppSettings::Get().DarkMode();
	if (dark < 0)
		WTLHelper::InitDarkMode();
	else
		WTLHelper::InitDarkMode(dark ? DarkModeKind::Dark : DarkModeKind::Classic);

	int nRet = Run(lpstrCmdLine, nCmdShow);

	_Module.Term();
	::CoUninitialize();

	return nRet;
}
