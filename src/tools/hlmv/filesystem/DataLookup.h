#ifndef FILESYSTEM_DATALOOKUP_H
#define FILESYSTEM_DATALOOKUP_H

#include <filesystem>
#include <string>
#include <vector>

namespace filesystem
{
/**
*	File lookup of the viewer. A game file (a relative game path such as "models/v_ak47.mdl" or "materials/common.json")
*	is searched, first found wins:
*	1. <folder of the opened model>/<file name of the path> (file name only);
*	2. <viewer folder>/data/<path> (user files outside any archive root);
*	3. <viewer folder>/data/<archive root>/<path> per archive root in the game's order (lstrike/common, fstrike, ...),
*	   where nartools / csopak extractions go (common_00000.pak -> data/lstrike/common/, fstrike.nar -> data/fstrike/);
*	4. the archives of the mounted CSO install, in the game's lookup order.
*	Files on disk so override the game archives, and a model can be tried without repacking.
*
*	Encrypted names (".cso" tables, ".jsoo" json; TEA, see cso::DecryptTable) have top priority: steps 1 to 4 are
*	searched for the encrypted file first, and only if it is nowhere (not even in the archives) again for its plain
*	twin (".csv", ".json"). The game itself has no such fallback (each call site reads one fixed name); this is the
*	viewer's. The caller decrypts only what IsEncryptedFileName says is encrypted. The single-step functions below
*	(FindFileNextToModel, FindDataFile, FindArchiveFile) look for the exact name only.
*	A model opened from the game archives (extracted to the archive cache) takes its files from the archives only (step 4).
*
*	The viewer's data folder is never the install's Data folder (NARs, Data/Packer PAKs): that one is read only through
*	the archives. The viewer's own json lives in data/csomv/ (engine_*.json, clients/, servers/, engines/, weaponpaints/).
*/

/**
*	@return <folder of the viewer executable>/data.
*/
const std::filesystem::path& GetDataDir();

/**
*	@return <folder of the viewer executable>/data/csomv: the viewer's own json files.
*/
std::filesystem::path GetCsomvDataDir();

/**
*	Archive roots in the game's lookup order, without slashes ("fixtrike", "lstrike/locale_kr", "lstrike/common", ...):
*	those of the mounted install (with its locale), else the default order without a locale.
*/
std::vector<std::string> GetArchiveRoots();

/**
*	@return Whether the model file was opened from the game archives (is in the archive cache of the mounted install).
*/
bool IsOpenedFromArchives( const std::string& modelFilePath );

/**
*	The plain twin of an encrypted game file name ("gfx/tattoo/tattoo.cso" -> "gfx/tattoo/tattoo.csv",
*	"a.jsoo" -> "a.json"), empty for any other name.
*/
std::string GetPlainFileName( const std::string& relativePath );

/**
*	@return Whether a file name or path is an encrypted game file (".cso", ".jsoo"; any case).
*/
bool IsEncryptedFileName( const std::string& path );

/**
*	Step 4 only: the archives of the mounted install.
*/
std::filesystem::path FindArchiveFile( const std::string& relativePath );

/**
*	Step 1: <folder of the model>/<file name of relativePath>. Empty for a model opened from the game archives, and for
*	a file inside the install's Data folder (loose files there do not override the archives).
*/
std::filesystem::path FindFileNextToModel( const std::string& modelFilePath, const std::string& relativePath );

/**
*	Steps 2 and 3: data/<path>, then data/<archive root>/<path>.
*/
std::filesystem::path FindDataFile( const std::string& relativePath );

/**
*	Steps 1 to 4 for a model's file (steps 2 to 4 without a model).
*	@param modelFilePath UTF-8 path of the opened model, may be empty.
*	@param relativePath Game path, '/' separated.
*	@return The file to read, empty if not found anywhere.
*/
std::filesystem::path ResolveFile( const std::string& modelFilePath, const std::string& relativePath );
}

#endif //FILESYSTEM_DATALOOKUP_H
