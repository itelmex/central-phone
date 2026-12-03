#ifndef TIMEZONE_CONFIG_HPP
#define TIMEZONE_CONFIG_HPP

// TimezoneConfig: the time zone the dashboard shows the board's clock in (phone-central).
//
// The firmware keeps every timestamp in UTC (TimeSync.hpp says why) and has no zone
// database. That stays true: this store holds only an IANA zone NAME such as
// "America/Mexico_City", and /api/status hands it to the browser together with the
// board's epoch seconds; the browser's Intl.DateTimeFormat does the conversion. The
// board never interprets the name, so a name the browser does not know is the
// browser's to report, and nothing on the board changes behaviour with it.
//
// Persistence: NVS namespace "pbxcfg" (the shared PBX config namespace), key "tz_name".
// Empty means "not set" (the dashboard then shows UTC). Host builds keep it in process
// memory for the run, like EmailConfigStore.

#include <string>
#include <string_view>

namespace TimezoneConfig
{
	// Longest accepted name. The longest IANA names are around 30 characters
	// (America/Argentina/ComodRivadavia is 32); 48 leaves room without inviting abuse.
	constexpr size_t kMaxChars = 48;

	// True for "" (unset), "UTC", or an IANA-shaped name: 2 or 3 slash-separated parts,
	// each starting with a letter and made of letters, digits, '_', '-' and '+'
	// ("America/Mexico_City", "America/Argentina/Buenos_Aires", "Etc/GMT+6").
	bool isValidName(std::string_view name);

	// The stored name, or "" when none was ever saved (or after clear()).
	std::string load();

	// The same, copied into out[0..n) with no allocation (the /api/status path, which
	// must not touch the heap); returns n, at most kMaxChars. `out` holds kMaxChars.
	size_t loadInto(char* out);

	// Store `name`. Returns false, storing nothing, when !isValidName(name) or the
	// write fails.
	bool save(std::string_view name);

	// Forget the stored name (factory reset).
	bool clear();
}

#endif
