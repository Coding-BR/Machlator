#pragma once

#include <string>

namespace machlator::frameworks {

// Steam Cloud saves on Android, download only (MACHLATOR_CLOUD_SAVES=download among the debug variables): before the
// game starts, its Auto-Cloud files are taken from the cloud into the folders its Steam Cloud rules give them on macOS
// in the game's home. The rules come from the launcher (<data_dir>/steam_cloud_rules.vdf, appinfo "ufs" read through
// its own Steam session), the files from Valve's client the game uses (Cloud.EnumerateUserFiles, then ISteamHTTP).
// A file here that differs is replaced only when the cloud's copy is newer, and kept first in
// <data_dir>/steam-cloud-backup/<time>/. Nothing is uploaded or deleted. Does nothing outside Steam mode, and nothing on
// other systems (the Linux build syncs both ways in its host).
void steam_cloud_before_start(const std::string& data_dir);

}  // namespace machlator::frameworks
