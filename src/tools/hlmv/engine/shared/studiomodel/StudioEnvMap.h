#ifndef ENGINE_SHARED_STUDIOMODEL_STUDIOENVMAP_H
#define ENGINE_SHARED_STUDIOMODEL_STUDIOENVMAP_H

#include <cstdint>
#include <string>
#include <vector>

#include "graphics/OpenGL.h"

/**
*	@file
*
*	Counter-Strike Online environment-map ("gold chrome") textures, as handled by hw.dll.
*
*	A texture whose name has '@' at byte 3 ("$20@003...") or byte 0 ("@004_...") carries a 4 byte token "@NNN".
*	The token selects shader/@NNN.txt ("type 0" = environment map; rows "idx name value": env, mulBright, addBright),
*	"env" is a row of shader/env.txt (cube map name), and the cube map is gfx/env/<name>{rt,bk,lf,ft,up,dn}.tga.
*	The engine resamples each face to 128x128 (nearest) and transforms it before upload:
*	rt, up, dn transpose; bk vertical flip; lf anti-transpose; ft horizontal flip.
*	Faces rt, bk, lf, ft, up, dn go to GL +X, +Y, -X, -Y, +Z, -Z (the engine's Z-up world axes).
*
*	The legacy forward shader (mdlrender.fs, CSO_ENV) then draws (diffuse * vertex colour + addBright) * cube(R),
*	with R = reflect(position - eye, normal) in world space and R.z negated. mulBright is uploaded but unused.
*	"$" names (so every "$20@NNN" texture) are fullbright: the vertex colour is the render colour (CSO_FULL_DLIGHT |
*	CSO_FINAL_WHITE); only leading "@" names without a "$" prefix are lit.
*/

namespace studiomdl
{
/**
*	@return The environment-map id (0..99) of a texture name, or -1 if the name has no token.
*/
int GetEnvMapTokenId( const char* pszTexName );

/**
*	The environment-map id of a weapon paint file name: hw.dll (sub_1806FB330) takes the first '@' anywhere in the
*	name and, if more than 4 characters follow, the two digits at '@' + 2 and '@' + 3 ("..._$20@004_x.bmp" = 4).
*	@return 0..99, or -1.
*/
int GetEnvMapTokenIdAnywhere( const char* pszName );

struct EnvMapMaterial
{
	int envIndex = -1;		//!< Row in shader/env.txt.
	float mulBright = 1.0f;	//!< Unused by the game's shaders.
	float addBright = 0.0f;
	std::string cubeName;	//!< gfx/env/<cubeName><face>.tga
};

/**
*	Resolves a game file for a model: tries the path relative to the model directory and each parent directory,
*	also below the CSO mod directories in the game's order (lstrike/common, fstrike, estrike, dstrike, cstrike, valve);
*	then the same below the
*	viewer's current directory.
*	@return Full path, or an empty string.
*/
std::string ResolveGameFile( const std::string& modelFilePath, const std::string& relativePath );

/**
*	The first step of ResolveGameFile only: the loose file in the model's directory or a parent directory (also below
*	the CSO mod directories). Empty for a model opened from the game archives.
*/
std::string ResolveLooseFileNearModel( const std::string& modelFilePath, const std::string& relativePath );

/**
*	Reads shader/@NNN.txt and shader/env.txt for a token id. Falls back to the table of the retail game files
*	when the files can't be found.
*	@return Whether a cube name is known.
*/
bool LoadEnvMapMaterial( const std::string& modelFilePath, int tokenId, EnvMapMaterial& material );

struct TgaImage
{
	int width = 0;
	int height = 0;
	std::vector<std::uint8_t> rgba;	//!< Top row first.
	bool bHasAlpha = false;
};

/**
*	Loads an uncompressed or RLE true-colour/greyscale TGA (types 2, 3, 10, 11; 8, 24 or 32 bpp).
*/
bool LoadTga( const std::string& fileName, TgaImage& image );

/**
*	Loads gfx/env/<cubeName>{rt,bk,lf,ft,up,dn}.tga into a cube map texture the way hw.dll does.
*	@return The texture, or 0 if a face is missing.
*/
GLuint LoadEnvCubeMap( const std::string& modelFilePath, const std::string& cubeName );
}

#endif //ENGINE_SHARED_STUDIOMODEL_STUDIOENVMAP_H
