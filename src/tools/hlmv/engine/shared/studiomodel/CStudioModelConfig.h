#ifndef GAME_STUDIOMODEL_CSTUDIOMODELCONFIG_H
#define GAME_STUDIOMODEL_CSTUDIOMODELCONFIG_H

#include <string>
#include <unordered_map>
#include <vector>

#include "graphics/OpenGL.h"
#include "studio.h"

namespace sprite
{
struct msprite_t;
}

namespace studiomdl
{

struct BindSprSequenceConfig
{
	int index = -1;
	bool isLoop = false;
	bool isSyncFrame = false;
	int offsetFrame = 0;
	int startFrame = 0;
	int endFrame = 0;
	float frameRate = 1.0f;
};

struct BindSprEntry
{
	int texIndex = -1;
	std::string sprName;
	float sprFPS = 30.0f;
	std::vector<BindSprSequenceConfig> sequences;
	sprite::msprite_t* pSprite = nullptr;
};

struct BindTexEntry
{
	int texIndex = -1;
	std::string texName;
	int resolvedTexIndex = -1;
};

struct FadeTexSequenceConfig
{
	int index = -1;
	float fadeIn = 0.0f;
	float fadeOut = 0.0f;
	float holdTime = 0.0f;
	float alphaMin = 0.0f;
	float alphaMax = 1.0f;
	bool isFadeInOnce = false;
	float r = 1.0f;
	float g = 1.0f;
	float b = 1.0f;
	float brightness = 1.0f;
	bool tintMode = false;
};

struct FadeTexEntry
{
	int texIndex = -1;
	std::vector<FadeTexSequenceConfig> sequences;
};

struct ColorTexSequenceConfig
{
	int index = -1;
	float r = 1.0f;
	float g = 1.0f;
	float b = 1.0f;
	float brightness = 1.0f;
	bool tintMode = false;
};

struct ColorTexEntry
{
	int texIndex = -1;
	std::vector<ColorTexSequenceConfig> sequences;
};

struct UVScrollSequenceConfig
{
	int index = -1;
	float uSpeed = 0.0f;
	float vSpeed = 0.0f;
};

struct UVScrollEntry
{
	int texIndex = -1;
	std::string texName;
	float uSpeed = 0.0f;
	float vSpeed = 0.0f;
	bool additive = false;
	std::vector<UVScrollSequenceConfig> sequences;
};

/**
*	Render state encoded in a CSO texture name of the form "$" b1 b2 [b3...], as decoded by the engine (hw.dll).
*	b1 is read as a byte: bit 0 = face culling on, bit 1 = depth writes on. b2 selects the blend:
*	'0' = none, 'a' = (SRC_ALPHA, ONE_MINUS_SRC_ALPHA), 'b' = (ONE, ONE), or (SRC_ALPHA, ONE) if b3 == 'a'.
*	Only b1 in '0'..'3' and b2 in '0', 'a', 'b' occur in the game files.
*/
enum class TextureNameBlend
{
	None,
	Alpha,			//!< SRC_ALPHA, ONE_MINUS_SRC_ALPHA
	Additive,		//!< ONE, ONE
	AdditiveAlpha	//!< SRC_ALPHA, ONE
};

struct TextureNameState
{
	bool bPrefixed = false;		//!< Name starts with '$' and has b1 and b2.
	bool bCull = true;
	bool bDepthWrite = true;
	TextureNameBlend blend = TextureNameBlend::None;

	bool IsBlended() const { return blend != TextureNameBlend::None; }
};

/**
*	Per-texture overrides from materials/common.json (the game's lstrike/common/materials/common.json, looked up like any
*	game file: next to the model, data/, data/<archive root>/, then the archives), "Materials" array
*	(key "OriginalTexture" = "<model path>/<texture name>"). Only the keys the classic renderer uses are kept.
*/
enum class MaterialCullMode
{
	Unset,
	Front,
	Back,
	Off
};

enum class MaterialBlendMode
{
	Unset,
	Opaque,
	Masked,		//!< Parsed, but the engine never reads it.
	Translucent,
	Additive,
	Modulate	//!< Parsed, but the engine never reads it.
};

struct MaterialOverride
{
	MaterialCullMode cull = MaterialCullMode::Unset;
	MaterialBlendMode blend = MaterialBlendMode::Unset;
	bool bBaseColor = false;							//!< "BaseColor" is set (Material::FromJson +236..248).
	float baseColor[ 4 ] = { 1.0f, 1.0f, 1.0f, 1.0f };	//!< RGBA; the alpha is the glass's 0.3 of v_bloodhunter.

	bool IsTransparent() const { return blend == MaterialBlendMode::Translucent || blend == MaterialBlendMode::Additive; }
};

/**
*	Environment map ("$xx@NNN" texture names) of one texture. See StudioEnvMap.h.
*/
struct TextureEnvMap
{
	GLuint cubeTexture = 0;	//!< 0 = no environment map.
	float addBright = 0.0f;
};

struct TextureUVConfig
{
	float flUScrollSpeed = 0.0f;
	float flVScrollSpeed = 0.0f;
};

/**
*	What an entity draws instead of one texture of its model: a weapon paint (hw.dll WeaponPaintItemTable,
*	sub_1806FB330) or a character / tattoo hand texture (sub_180B7C4F0). Indexed by the raw texture index.
*/
struct TextureOverride
{
	GLuint textureId = 0;		//!< Image to bind instead of the model's, 0 = keep the model's.
	int uvWidth = 0;			//!< Size the texture coordinates are divided by, 0 = keep the model's.
	int uvHeight = 0;

	bool bNameState = false;	//!< The paint file name has a "$" state: it replaces the one of the model texture name.
	TextureNameState nameState;

	bool bEnvMap = false;		//!< Replaces the model texture's environment map (envCubeTexture 0 = none).
	GLuint envCubeTexture = 0;
};

class CStudioModelConfig final
{
public:
	CStudioModelConfig() = default;
	~CStudioModelConfig();

	CStudioModelConfig(const CStudioModelConfig&) = delete;
	CStudioModelConfig& operator=(const CStudioModelConfig&) = delete;

	bool LoadFromModelPath(const std::string& modelFilePath, const studiohdr_t* pTextureHdr);
	void Clear();

	bool HasConfig() const { return m_bLoaded; }

	GLuint GetBoundSpriteTextureId(int texIndex, int iSequence, float flModelFrame, float flCurrentTime) const;
	int ResolveTextureIndex(int texIndex) const;
	void GetColorModulation(int texIndex, int iSequence, float flCurrentTime, float& r, float& g, float& b, float& a) const;
	bool GetUVScroll(int texIndex, const char* pszTexName, int iSequence, float& outUSpeed, float& outVSpeed, bool& bOutAdditive) const;

	const std::vector<UVScrollEntry>& GetUVScrollEntries() const { return m_UVScrolls; }

	static bool IsAdditiveTextureName(const char* pszTexName);
	static TextureNameState DecodeTextureName(const char* pszTexName);

	/**
	*	The "$" state of a weapon paint file name: hw.dll (sub_1806FBE00) looks for the first '$' anywhere in the name
	*	and, if at least 4 characters follow it, reads the state bytes after it (e.g. "weaponpaintgoldtiger_$20@004_x.bmp").
	*/
	static TextureNameState DecodeTextureNameAnywhere(const char* pszName);

	/**
	*	@return The common.json material override for a texture, or an unset override.
	*/
	MaterialOverride GetMaterialOverride(int texIndex) const;

	/**
	*	@return The environment map of a texture; cubeTexture is 0 if it has none or its files were not found.
	*/
	TextureEnvMap GetEnvMap(int texIndex) const;

	bool HasEnvMaps() const { return !m_EnvMaps.empty(); }

private:
	std::string ResolveResourcePath(const std::string& modelFilePath, const std::string& relativePath) const;

	void LoadMaterialOverrides(const std::string& modelFilePath, const studiohdr_t* pTextureHdr);
	void LoadEnvMaps(const std::string& modelFilePath, const studiohdr_t* pTextureHdr);

private:
	bool m_bLoaded = false;
	std::vector<MaterialOverride> m_MaterialOverrides;
	std::vector<TextureEnvMap> m_EnvMaps;
	std::vector<GLuint> m_EnvCubeTextures;	//!< Owned; one per distinct token.
	std::vector<BindSprEntry> m_BindSprs;
	std::vector<BindTexEntry> m_BindTexs;
	std::vector<FadeTexEntry> m_FadeTexs;
	std::vector<ColorTexEntry> m_ColorTexs;
	std::vector<UVScrollEntry> m_UVScrolls;
};
} // namespace studiomdl

#endif // GAME_STUDIOMODEL_CSTUDIOMODELCONFIG_H
