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

struct TextureUVConfig
{
	float flUScrollSpeed = 0.0f;
	float flVScrollSpeed = 0.0f;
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

	GLuint GetBoundSpriteTextureId(int texIndex, int iSequence, float flModelFrame, float flCurrentTime, bool& bOutAdditive) const;
	int ResolveTextureIndex(int texIndex) const;
	void GetColorModulation(int texIndex, int iSequence, float flCurrentTime, float& r, float& g, float& b, float& a) const;
	bool GetUVScroll(int texIndex, const char* pszTexName, int iSequence, float& outUSpeed, float& outVSpeed, bool& bOutAdditive) const;

	const std::vector<UVScrollEntry>& GetUVScrollEntries() const { return m_UVScrolls; }

	static bool IsAdditiveTextureName(const char* pszTexName);

private:
	std::string ResolveResourcePath(const std::string& modelFilePath, const std::string& relativePath) const;

private:
	bool m_bLoaded = false;
	std::vector<BindSprEntry> m_BindSprs;
	std::vector<BindTexEntry> m_BindTexs;
	std::vector<FadeTexEntry> m_FadeTexs;
	std::vector<ColorTexEntry> m_ColorTexs;
	std::vector<UVScrollEntry> m_UVScrolls;
};
} // namespace studiomdl

#endif // GAME_STUDIOMODEL_CSTUDIOMODELCONFIG_H
