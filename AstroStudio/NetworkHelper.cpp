#include "pch.h"
#include "NetworkHelper.h"
#include "ChartData.h"
#include "WinHttp.h"
#include "Json.h"
#include "StringHelper.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Devices.Geolocation.h>

#pragma comment(lib, "wininet")
#pragma comment(lib, "uuid")
#pragma comment(lib, "windowsapp")

std::string NetworkHelper::GetExternalIP() {
	std::string result;
	auto net = ::InternetOpen(L"IP retriever",
		INTERNET_OPEN_TYPE_PRECONFIG,
		nullptr, nullptr, 0);
	if (net) {
		auto conn = ::InternetOpenUrl(net,
			L"http://myexternalip.com/raw",
			nullptr, 0, INTERNET_FLAG_RELOAD, 0);
		if (conn) {
			char buffer[256];
			DWORD read;

			if (::InternetReadFile(conn, buffer, sizeof(buffer) / sizeof(buffer[0]), &read))
				result = std::string(buffer, read);
			::InternetCloseHandle(conn);
		}
		::InternetCloseHandle(net);
	}
	return result;
}

bool NetworkHelper::FillInfoFromLocal(ChartInfo& info) {
	auto ip = GetExternalIP();
	if (ip.empty())
		return false;

	//const std::wstring domain = L"tools.keycdn.com";
	//const std::wstring requestHeader = L"User-Agent: keycdn-tools:https://scorpiosoftware.net";
	//int port = 443;
	//bool https = true;

	//HttpRequest req(domain, port, https);
	//HttpResponse response;

	//if (req.Get(L"/geo.json?host=" + std::wstring(ip.begin(), ip.end()), requestHeader, response)) {
	//    using namespace nlohmann;
	//    try {
	//        auto json = json::parse(response.text.begin(), response.text.end());
	//        auto geo = json["data"]["geo"];
	//        info.Latitude = (double)geo["latitude"];
	//        info.Longitude = (double)geo["longitude"];
	//        auto country = (std::string)geo["country_name"];
	//        info.Country.assign(country.begin(), country.end());
	//        auto state = (std::string)geo["region_name"];
	//        if (!state.empty())
	//            info.State.assign(state.begin(), state.end());
	//        auto city = (std::string)geo["city"];
	//        info.City.assign(city.begin(), city.end());
	//    }
	//    catch (...) {
	//        return false;
	//    }
	//    return true;
	//}

	HttpRequest req(L"ipwho.is", 443, true);
	HttpResponse response;
	if (req.Get(L"/" + std::wstring(ip.begin(), ip.end()), L"", response)) {
		using namespace nlohmann;
		auto geo = json::parse(response.text.begin(), response.text.end());
		info.Latitude = (double)geo["latitude"];
		info.Longitude = (double)geo["longitude"];
		info.Country = StringHelper::Utf8ToWide(geo["country"].get<std::string>());
		auto state = (std::string)geo["region"];
		if (!state.empty())
			info.State = StringHelper::Utf8ToWide(state);
		info.City = StringHelper::Utf8ToWide(geo["city"].get<std::string>());
		return true;
	}
	return false;
}

bool NetworkHelper::FillInfoFromGPS(ChartInfo& info, DWORD timeoutMs) {
	// Windows.Devices.Geolocation (the Location API of LocationApi.h is deprecated). Its blocking waits are not
	// allowed in a single-threaded apartment, so this runs on a worker thread (BeginHere uses the thread pool)
	// that is in the multithreaded apartment while it does.
	auto hr = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	if (FAILED(hr))		// RPC_E_CHANGED_MODE: an STA thread, which must not block on these calls
		return false;
	struct ComUninit { ~ComUninit() { ::CoUninitialize(); } } uninit;

	try {
		using namespace winrt::Windows::Foundation;
		using namespace winrt::Windows::Devices::Geolocation;

		// Whether desktop apps may use the location is up to Settings > Privacy & security > Location; Windows
		// may ask the user here, so this waits longer than for the position itself.
		auto access = Geolocator::RequestAccessAsync();
		if (access.wait_for(std::chrono::seconds(60)) != AsyncStatus::Completed) {
			access.Cancel();
			return false;
		}
		if (access.GetResults() != GeolocationAccessStatus::Allowed)
			return false;

		Geolocator locator;
		locator.DesiredAccuracy(PositionAccuracy::Default);
		auto op = locator.GetGeopositionAsync();
		if (op.wait_for(std::chrono::milliseconds(timeoutMs)) != AsyncStatus::Completed) {
			op.Cancel();
			return false;
		}
		auto point = op.GetResults().Coordinate().Point();
		auto pos = point.Position();
		info.Latitude = pos.Latitude;
		info.Longitude = pos.Longitude;
		if (point.AltitudeReferenceSystem() != AltitudeReferenceSystem::Unspecified)
			info.Elevation = pos.Altitude;
		return true;
	}
	catch (winrt::hresult_error const&) {
		return false;
	}
}

bool NetworkHelper::FillInfoFromCurrentLocation(ChartInfo& info, HWND hParent, DWORD gpsTimeoutMs) {
	if (FillInfoFromGPS(info, gpsTimeoutMs)) {
		info.City = L"GPS location";
		info.State.clear();
		info.Country.clear();
		return true;
	}
	return FillInfoFromLocal(info);
}

bool NetworkHelper::SearchPlaces(std::wstring const& query, std::vector<PlaceResult>& results) {
	results.clear();

	auto search = [&](std::wstring const& text) {
		HttpRequest req(L"geocoding-api.open-meteo.com", 443, true, L"AstroStudio");
		HttpResponse response;
		auto path = L"/v1/search?count=10&language=en&format=json&name=" + StringHelper::UrlEncode(text);
		if (!req.Get(path, L"", response) || response.statusCode != 200)
			return false;

		try {
			using namespace nlohmann;
			auto doc = json::parse(response.text);
			auto found = doc.find("results");
			if (found == doc.end())
				return true;	// the service answered: nothing matches

			auto str = [](json const& item, char const* key) {
				auto it = item.find(key);
				return it != item.end() && it->is_string() ? StringHelper::Utf8ToWide(it->get<std::string>()) : std::wstring();
			};
			auto number = [](json const& item, char const* key) {
				auto it = item.find(key);
				return it != item.end() && it->is_number() ? it->get<double>() : 0.0;
			};
			for (auto const& item : *found) {
				PlaceResult place;
				place.Name = str(item, "name");
				place.State = str(item, "admin1");
				place.Country = str(item, "country");
				place.TimeZone = str(item, "timezone");
				place.Latitude = number(item, "latitude");
				place.Longitude = number(item, "longitude");
				place.Elevation = number(item, "elevation");
				place.Population = (long long)number(item, "population");
				results.push_back(std::move(place));
			}
		}
		catch (...) {
			results.clear();
			return false;
		}
		return true;
	};

	CString text(query.c_str());
	text.Trim();
	if (text.IsEmpty())
		return true;
	if (!search((PCWSTR)text))
		return false;

	// "Town, Region, Country" isn't always understood as a whole; fall back to the town alone
	int comma = text.Find(L',');
	if (results.empty() && comma > 0) {
		CString first(text.Left(comma));
		first.Trim();
		if (!first.IsEmpty())
			search((PCWSTR)first);
	}
	return true;
}
