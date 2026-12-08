// A file saved whole or not at all (settings.ini, looks.ini, the backups): written beside the old one, through to the
// disk, then swapped in, so a crash or power-off mid-save leaves the previous one whole
#pragma once
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

// Writes a file's data through to the disk before it replaces the old one: a rename alone can reach the disk first,
// and a power cut (the Deck's button) would then leave an empty file
inline bool flush_to_disk(FILE *f)
{
	if (fflush(f) != 0) return false;
#ifdef _WIN32
	return _commit(_fileno(f)) == 0;
#else
	return fsync(fileno(f)) == 0;
#endif
}

// The new file (tmp) in the old one's place: std::filesystem::rename replaces it on Windows too (std::rename doesn't
// there: it fails while the old one's there). False, and the new one removed, if it couldn't
inline bool replace_file(const std::string &path, const std::string &tmp)
{
	std::error_code ec;
	std::filesystem::rename(tmp, path, ec);
	if (ec) { std::filesystem::remove(tmp, ec); return false; }
	return true;
}
