#include "TimezoneConfig.hpp"

#include <mutex>

#if defined(ESP_PLATFORM) || defined(ESP32) || defined(ARDUINO)
	#include "nvs.h"
#endif

namespace TimezoneConfig
{
namespace
{
	constexpr const char* kNvsNamespace = "pbxcfg";   // shared PBX config namespace (PbxPersist.hpp)
	constexpr const char* kKey = "tz_name";

	std::mutex g_mutex;
	std::string g_cache;
	bool g_loaded = false;

	bool isAlpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
	bool isDigit(char c) { return c >= '0' && c <= '9'; }

#if defined(ESP_PLATFORM) || defined(ESP32) || defined(ARDUINO)
	std::string loadFromNvs()
	{
		nvs_handle_t h;
		if (nvs_open(kNvsNamespace, NVS_READONLY, &h) != ESP_OK) return {};
		std::string out;
		size_t len = 0;
		if (nvs_get_str(h, kKey, nullptr, &len) == ESP_OK && len > 1 && len <= kMaxChars + 1)
		{
			out.assign(len, '\0');
			if (nvs_get_str(h, kKey, out.data(), &len) == ESP_OK) out.resize(len - 1);
			else out.clear();
		}
		nvs_close(h);
		return isValidName(out) ? out : std::string();   // a corrupt value reads as unset
	}

	bool writeNvs(const std::string* value)   // nullptr erases
	{
		nvs_handle_t h;
		if (nvs_open(kNvsNamespace, NVS_READWRITE, &h) != ESP_OK) return false;
		esp_err_t err = value ? nvs_set_str(h, kKey, value->c_str()) : nvs_erase_key(h, kKey);
		const bool ok = (err == ESP_OK || (!value && err == ESP_ERR_NVS_NOT_FOUND)) && nvs_commit(h) == ESP_OK;
		nvs_close(h);
		return ok;
	}
#endif
} // namespace

bool isValidName(std::string_view name)
{
	if (name.empty() || name == "UTC") return true;
	if (name.size() > kMaxChars) return false;
	size_t parts = 0;
	size_t i = 0;
	while (i <= name.size())
	{
		const size_t end = name.find('/', i);
		const std::string_view part = name.substr(i, end == std::string_view::npos ? std::string_view::npos : end - i);
		if (part.empty() || !isAlpha(part[0])) return false;
		for (char c : part)
		{
			if (!isAlpha(c) && !isDigit(c) && c != '_' && c != '-' && c != '+') return false;
		}
		++parts;
		if (end == std::string_view::npos) break;
		i = end + 1;
	}
	return parts >= 2 && parts <= 3;
}

std::string load()
{
	std::lock_guard<std::mutex> lk(g_mutex);
	if (!g_loaded)
	{
#if defined(ESP_PLATFORM) || defined(ESP32) || defined(ARDUINO)
		g_cache = loadFromNvs();
#endif
		g_loaded = true;
	}
	return g_cache;
}

size_t loadInto(char* out)
{
	std::lock_guard<std::mutex> lk(g_mutex);
	if (!g_loaded)
	{
#if defined(ESP_PLATFORM) || defined(ESP32) || defined(ARDUINO)
		g_cache = loadFromNvs();   // once per boot
#endif
		g_loaded = true;
	}
	const size_t n = g_cache.size() < kMaxChars ? g_cache.size() : kMaxChars;
	g_cache.copy(out, n);
	return n;
}

bool save(std::string_view name)
{
	if (!isValidName(name)) return false;
	std::lock_guard<std::mutex> lk(g_mutex);
	std::string value(name);
#if defined(ESP_PLATFORM) || defined(ESP32) || defined(ARDUINO)
	if (!writeNvs(value.empty() ? nullptr : &value)) return false;
#endif
	g_cache = std::move(value);
	g_loaded = true;
	return true;
}

bool clear()
{
	return save("");
}

} // namespace TimezoneConfig
