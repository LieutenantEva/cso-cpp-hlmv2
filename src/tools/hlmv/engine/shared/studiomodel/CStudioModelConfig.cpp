#include "CStudioModelConfig.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "shared/Logging.h"
#include "shared/sprite/CSprite.h"

#include "filesystem/CGameArchives.h"
#include "shared/studiomodel/studio.h"
#include "shared/studiomodel/StudioEnvMap.h"
#include "utility/Json.h"

namespace studiomdl
{
namespace
{
bool EqualsIgnoreCase(const std::string& a, const std::string& b)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); ++i)
	{
		if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
			return false;
	}
	return true;
}

int FindTextureIndexByName(const studiohdr_t* pTextureHdr, const std::string& texName)
{
	if (!pTextureHdr || texName.empty())
		return -1;

	const mstudiotexture_t* pTextures = pTextureHdr->GetTextures();
	if (!pTextures)
		return -1;

	const std::string targetStem = std::filesystem::path(texName).filename().string();

	for (int i = 0; i < pTextureHdr->numtextures; ++i)
	{
		if (EqualsIgnoreCase(pTextures[i].name, texName) || EqualsIgnoreCase(pTextures[i].name, targetStem))
		{
			return i;
		}
	}
	return -1;
}

/**
*	Like the engine's sprite frame getter (hw.dll sub_18090B6D0): an index out of range selects frame 0,
*	and a group frame yields no texture, so the skin keeps its own texture.
*/
GLuint GetSpriteFrameTextureId(const sprite::msprite_t* pSprite, int frameIndex)
{
	if (!pSprite || pSprite->numframes <= 0)
		return 0;

	if (frameIndex < 0 || frameIndex >= pSprite->numframes)
		frameIndex = 0;

	const sprite::mspriteframedesc_t& framedesc = pSprite->frames[frameIndex];
	if (framedesc.type != sprite::spriteframetype_t::SINGLE)
		return 0;

	return framedesc.frameptr ? framedesc.frameptr->gl_texturenum : 0;
}

std::string ToLower(std::string value)
{
	std::transform(value.begin(), value.end(), value.begin(),
		[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return value;
}

MaterialCullMode ParseMaterialCullMode(const std::string& value)
{
	if (value == "Front")
		return MaterialCullMode::Front;
	if (value == "Back")
		return MaterialCullMode::Back;
	if (value == "Off")
		return MaterialCullMode::Off;
	return MaterialCullMode::Unset;
}

MaterialBlendMode ParseMaterialBlendMode(const std::string& value)
{
	if (value == "Opaque")
		return MaterialBlendMode::Opaque;
	if (value == "Masked")
		return MaterialBlendMode::Masked;
	if (value == "Translucent")
		return MaterialBlendMode::Translucent;
	if (value == "Additive")
		return MaterialBlendMode::Additive;
	if (value == "Modulate")
		return MaterialBlendMode::Modulate;
	return MaterialBlendMode::Unset;
}

/**
*	Splits a path at '/' and '\' into lowercase components.
*/
std::vector<std::string> SplitPathLower(const std::string& path)
{
	std::vector<std::string> components;
	std::string current;

	for (const char c : path)
	{
		if (c == '/' || c == '\\')
		{
			if (!current.empty())
				components.push_back(ToLower(current));
			current.clear();
		}
		else
			current += c;
	}

	if (!current.empty())
		components.push_back(ToLower(current));

	return components;
}

/**
*	The overrides of one model in common.json. "OriginalTexture" is "<model path>.mdl/<texture name>".
*/
struct CommonMaterialModel
{
	std::vector<std::string> pathComponents;	//!< Lowercase, e.g. { "models", "zs_deadmall", "dd_caferef.mdl" }.
	std::unordered_map<std::string, MaterialOverride> textures;	//!< Keyed by lowercase texture name.
};

/**
*	A parsed common.json, grouped by lowercase model file name. Entries that don't name a .mdl (gfx/tattoo/...)
*	are not for studio models and are skipped.
*/
struct CommonMaterials
{
	std::unordered_map<std::string, std::vector<CommonMaterialModel>> modelsByFileName;
	size_t count = 0;
};

/**
*	Parsed common.json files, keyed by path. Every model shares one file, so it is read once.
*/
const CommonMaterials& GetCommonMaterials(const std::string& jsonPath)
{
	static std::unordered_map<std::string, CommonMaterials> cache;

	if (auto it = cache.find(jsonPath); it != cache.end())
		return it->second;

	auto& materials = cache[jsonPath];

	std::ifstream file(jsonPath, std::ios::in | std::ios::binary);
	if (!file.is_open())
		return materials;

	std::ostringstream ss;
	ss << file.rdbuf();
	std::string content = ss.str();

	if (content.size() >= 3 && content.compare(0, 3, "\xEF\xBB\xBF") == 0)
		content.erase(0, 3);

	util::JsonValue root;
	std::string parseError;
	if (!util::JsonValue::Parse(content, root, &parseError))
	{
		Warning("Failed to parse material JSON '%s': %s\n", jsonPath.c_str(), parseError.c_str());
		return materials;
	}

	if (!root.IsObject() || !root.HasKey("Materials") || !root.Get("Materials").IsArray())
		return materials;

	for (const auto& item : root.Get("Materials").AsArray())
	{
		if (!item.IsObject())
			continue;

		const std::string original = item.GetString("OriginalTexture");
		if (original.empty())
			continue;

		MaterialOverride entry;
		entry.cull = ParseMaterialCullMode(item.GetString("CullMode"));
		entry.blend = ParseMaterialBlendMode(item.GetString("BlendMode"));

		if (entry.cull == MaterialCullMode::Unset && entry.blend == MaterialBlendMode::Unset)
			continue;

		//Split "<model path>.mdl/<texture name>"; the texture name itself never contains ".mdl/".
		const std::string lower = ToLower(original);
		const size_t mdlEnd = lower.rfind(".mdl/");
		if (mdlEnd == std::string::npos)
			continue;

		std::vector<std::string> modelPath = SplitPathLower(lower.substr(0, mdlEnd + 4));
		const std::string textureName = lower.substr(mdlEnd + 5);
		if (modelPath.empty() || textureName.empty())
			continue;

		auto& candidates = materials.modelsByFileName[modelPath.back()];

		auto model = std::find_if(candidates.begin(), candidates.end(),
			[&](const CommonMaterialModel& candidate) { return candidate.pathComponents == modelPath; });

		if (model == candidates.end())
		{
			candidates.push_back({ std::move(modelPath), {} });
			model = candidates.end() - 1;
		}

		model->textures[textureName] = entry;
		++materials.count;
	}

	Message("Loaded %zu model material overrides from '%s'\n", materials.count, jsonPath.c_str());

	return materials;
}

/**
*	Finds the common.json entry of a loaded model, comparing paths one component at a time from the end:
*	- default: the loaded path ends with the entry's whole model path ("models/zs_deadmall/dd_caferef.mdl"),
*	  i.e. the model is in the game's folder layout;
*	- fallback: the loaded model's own location, matched by its file name (and as many parent folders as agree),
*	  so a model copied anywhere still gets its entry. The entry matching the most components wins.
*	@param bOutFallback Set to whether the fallback was used.
*/
const CommonMaterialModel* FindCommonMaterialModel(const CommonMaterials& materials, const std::string& modelFilePath, bool& bOutFallback)
{
	bOutFallback = false;

	const std::vector<std::string> loadedPath = SplitPathLower(modelFilePath);
	if (loadedPath.empty())
		return nullptr;

	const auto it = materials.modelsByFileName.find(loadedPath.back());
	if (it == materials.modelsByFileName.end())
		return nullptr;

	const auto countMatched = [&](const CommonMaterialModel& candidate)
	{
		size_t matched = 0;

		while (matched < candidate.pathComponents.size() && matched < loadedPath.size()
			&& candidate.pathComponents[candidate.pathComponents.size() - 1 - matched] == loadedPath[loadedPath.size() - 1 - matched])
		{
			++matched;
		}

		return matched;
	};

	//Default: the full path from the json key.
	for (const auto& candidate : it->second)
	{
		if (countMatched(candidate) == candidate.pathComponents.size())
			return &candidate;
	}

	//Fallback: the loaded model's location; the file name always matches here.
	const CommonMaterialModel* pBest = nullptr;
	size_t bestMatched = 0;

	for (const auto& candidate : it->second)
	{
		if (const size_t matched = countMatched(candidate); matched > bestMatched)
		{
			bestMatched = matched;
			pBest = &candidate;
		}
	}

	bOutFallback = pBest != nullptr;

	return pBest;
}
} // namespace

CStudioModelConfig::~CStudioModelConfig()
{
	Clear();
}

void CStudioModelConfig::Clear()
{
	for (auto& entry : m_BindSprs)
	{
		if (entry.pSprite)
		{
			sprite::FreeSprite(entry.pSprite);
			entry.pSprite = nullptr;
		}
	}
	m_BindSprs.clear();
	m_BindTexs.clear();
	m_FadeTexs.clear();
	m_ColorTexs.clear();
	m_UVScrolls.clear();
	m_MaterialOverrides.clear();

	if (!m_EnvCubeTextures.empty())
	{
		glDeleteTextures(static_cast<GLsizei>(m_EnvCubeTextures.size()), m_EnvCubeTextures.data());
		m_EnvCubeTextures.clear();
	}
	m_EnvMaps.clear();

	m_bLoaded = false;
}

TextureEnvMap CStudioModelConfig::GetEnvMap(int texIndex) const
{
	if (texIndex < 0 || static_cast<size_t>(texIndex) >= m_EnvMaps.size())
		return {};

	return m_EnvMaps[texIndex];
}

void CStudioModelConfig::LoadEnvMaps(const std::string& modelFilePath, const studiohdr_t* pTextureHdr)
{
	if (!pTextureHdr || pTextureHdr->numtextures <= 0)
		return;

	const mstudiotexture_t* pTextures = pTextureHdr->GetTextures();

	//Token id -> loaded map, so textures sharing a token share the cube map. A failed load is cached too.
	std::unordered_map<int, TextureEnvMap> byToken;

	std::vector<TextureEnvMap> envMaps(static_cast<size_t>(pTextureHdr->numtextures));
	bool bAny = false;

	for (int i = 0; i < pTextureHdr->numtextures; ++i)
	{
		const int tokenId = GetEnvMapTokenId(pTextures[i].name);

		if (tokenId < 0)
			continue;

		auto it = byToken.find(tokenId);

		if (it == byToken.end())
		{
			TextureEnvMap envMap;
			EnvMapMaterial material;

			if (LoadEnvMapMaterial(modelFilePath, tokenId, material))
			{
				envMap.cubeTexture = LoadEnvCubeMap(modelFilePath, material.cubeName);
				envMap.addBright = material.addBright;

				if (envMap.cubeTexture != 0)
				{
					m_EnvCubeTextures.push_back(envMap.cubeTexture);
					Message("Environment map @%03d: cube \"%s\", addBright %.2f\n", tokenId, material.cubeName.c_str(), material.addBright);
				}
			}
			else
			{
				Warning("Environment map token @%03d of texture \"%s\" is unknown\n", tokenId, pTextures[i].name);
			}

			it = byToken.emplace(tokenId, envMap).first;
		}

		envMaps[i] = it->second;
		bAny = bAny || it->second.cubeTexture != 0;
	}

	if (bAny)
		m_EnvMaps = std::move(envMaps);
}

MaterialOverride CStudioModelConfig::GetMaterialOverride(int texIndex) const
{
	if (texIndex < 0 || static_cast<size_t>(texIndex) >= m_MaterialOverrides.size())
		return {};

	return m_MaterialOverrides[texIndex];
}

void CStudioModelConfig::LoadMaterialOverrides(const std::string& modelFilePath, const studiohdr_t* pTextureHdr)
{
	m_MaterialOverrides.clear();

	if (!pTextureHdr || pTextureHdr->numtextures <= 0)
		return;

	//The game's lstrike/common/materials/common.json: from the archives of a CSO install game configuration, else the copy in
	//"materials" in the viewer's current directory.
	std::error_code error;
	std::filesystem::path jsonPath;

	if (auto& archives = filesystem::CGameArchives::Instance(); archives.IsMounted())
	{
		if (const auto file = archives.ResolveGameFile("materials/common.json"); !file.empty())
			jsonPath = std::filesystem::u8path(file);
	}

	if (jsonPath.empty())
	{
		jsonPath = std::filesystem::current_path(error) / "materials" / "common.json";

		if (error || !std::filesystem::is_regular_file(jsonPath, error))
			return;
	}

	const CommonMaterials& materials = GetCommonMaterials(jsonPath.lexically_normal().string());

	//"<model path>/<texture>" entries: the json path by default, the loaded model's own location as fallback.
	bool bFallback = false;
	const CommonMaterialModel* pModelMaterials = FindCommonMaterialModel(materials, modelFilePath, bFallback);

	if (!pModelMaterials)
		return;

	if (bFallback)
	{
		std::string jsonModelPath;
		for (const auto& component : pModelMaterials->pathComponents)
			jsonModelPath += (jsonModelPath.empty() ? "" : "/") + component;

		Message("Material overrides: model is not in the game layout, matched \"%s\" by its file name\n", jsonModelPath.c_str());
	}

	const mstudiotexture_t* pTextures = pTextureHdr->GetTextures();

	bool bAny = false;
	std::vector<MaterialOverride> overrides(static_cast<size_t>(pTextureHdr->numtextures));

	for (int i = 0; i < pTextureHdr->numtextures; ++i)
	{
		const std::string name(pTextures[i].name, strnlen(pTextures[i].name, sizeof(pTextures[i].name)));

		if (auto it = pModelMaterials->textures.find(ToLower(name)); it != pModelMaterials->textures.end())
		{
			overrides[i] = it->second;
			bAny = true;
			Message("Material override for '%s': cull %d, blend %d\n", name.c_str(), static_cast<int>(it->second.cull), static_cast<int>(it->second.blend));
		}
	}

	if (bAny)
		m_MaterialOverrides = std::move(overrides);
}

bool CStudioModelConfig::IsAdditiveTextureName(const char* pszTexName)
{
	const TextureNameState state = DecodeTextureName(pszTexName);
	return state.blend == TextureNameBlend::Additive || state.blend == TextureNameBlend::AdditiveAlpha;
}

TextureNameState CStudioModelConfig::DecodeTextureName(const char* pszTexName)
{
	TextureNameState state;

	if (!pszTexName || pszTexName[0] != '$' || pszTexName[1] == '\0' || pszTexName[2] == '\0')
		return state;

	state.bPrefixed = true;

	// The engine tests the raw byte bits, so '0'..'3' give the four cull/depth combinations.
	const auto b1 = static_cast<unsigned char>(pszTexName[1]);
	state.bCull = (b1 & 1) != 0;
	state.bDepthWrite = (b1 & 2) != 0;

	switch (std::tolower(static_cast<unsigned char>(pszTexName[2])))
	{
	case 'a':
		state.blend = TextureNameBlend::Alpha;
		break;

	case 'b':
		state.blend = std::tolower(static_cast<unsigned char>(pszTexName[3])) == 'a'
			? TextureNameBlend::AdditiveAlpha
			: TextureNameBlend::Additive;
		break;

	default:
		state.blend = TextureNameBlend::None;
		break;
	}

	return state;
}

TextureNameState CStudioModelConfig::DecodeTextureNameAnywhere(const char* pszName)
{
	if (!pszName)
		return {};

	const char* const pszDollar = std::strchr(pszName, '$');

	if (!pszDollar || std::strlen(pszDollar) <= 4)
		return {};

	return DecodeTextureName(pszDollar);
}

std::string CStudioModelConfig::ResolveResourcePath(const std::string& modelFilePath, const std::string& relativePath) const
{
	if (relativePath.empty())
		return {};

	std::filesystem::path rel(relativePath);
	if (rel.is_absolute() && std::filesystem::exists(rel))
		return rel.string();

	//The model's folder and its parents (e.g. the game root above models/), also under the mod folders
	//(lstrike/common/, ...), then the viewer's own folder.
	return ResolveGameFile(modelFilePath, relativePath);
}

/**
*	The model's JSON (bindSpr, bindTex, fadeTex, colorTex). The game keeps it as models/<model name>.json
*	(lstrike/common/models/v_radiant.json in tbl_00000.pak). Next to the model first, then models/<name>.json
*	searched like the game's other files, which includes models/ next to the viewer.
*/
static std::filesystem::path FindModelJson(const std::string& modelFilePath)
{
	std::filesystem::path jsonPath = std::filesystem::u8path(modelFilePath);
	jsonPath.replace_extension(".json");

	std::error_code error;

	if (std::filesystem::is_regular_file(jsonPath, error))
		return jsonPath;

	const std::string fileName = jsonPath.filename().u8string();

	if (const auto gamePath = ResolveGameFile(modelFilePath, "models/" + fileName); !gamePath.empty())
		return std::filesystem::u8path(gamePath);

	return {};
}

bool CStudioModelConfig::LoadFromModelPath(const std::string& modelFilePath, const studiohdr_t* pTextureHdr)
{
	Clear();

	if (modelFilePath.empty())
		return false;

	//Independent of the per-model JSON below.
	LoadMaterialOverrides(modelFilePath, pTextureHdr);
	LoadEnvMaps(modelFilePath, pTextureHdr);

	const std::filesystem::path jsonPath = FindModelJson(modelFilePath);

	if (jsonPath.empty())
		return false;

	std::ifstream file(jsonPath, std::ios::in | std::ios::binary);
	if (!file.is_open())
		return false;

	std::ostringstream ss;
	ss << file.rdbuf();
	const std::string content = ss.str();

	util::JsonValue root;
	std::string parseError;
	if (!util::JsonValue::Parse(content, root, &parseError))
	{
		Warning("Failed to parse model JSON '%s': %s\n", jsonPath.string().c_str(), parseError.c_str());
		return false;
	}

	if (!root.IsObject())
		return false;

	// Parse bindSpr
	if (root.HasKey("bindSpr") && root.Get("bindSpr").IsArray())
	{
		for (const auto& item : root.Get("bindSpr").AsArray())
		{
			if (!item.IsObject())
				continue;

			BindSprEntry entry;
			entry.texIndex = item.GetInt("texIndex", -1);
			entry.sprFPS = item.GetFloat("sprFPS", 30.0f);
			entry.sprName = item.GetString("sprName");

			if (item.HasKey("sequence") && item.Get("sequence").IsArray())
			{
				for (const auto& seqItem : item.Get("sequence").AsArray())
				{
					if (!seqItem.IsObject())
						continue;

					BindSprSequenceConfig seq;
					seq.index = seqItem.GetInt("index", -1);
					seq.isLoop = seqItem.GetBool("isLoop", false);
					seq.isSyncFrame = seqItem.GetBool("isSyncFrame", false);
					seq.offsetFrame = seqItem.GetInt("offsetFrame", 0);
					seq.startFrame = seqItem.GetInt("startFrame", 0);
					seq.endFrame = seqItem.GetInt("endFrame", 0);
					seq.frameRate = seqItem.GetFloat("frameRate", 1.0f);
					entry.sequences.emplace_back(seq);
				}
			}

			if (!entry.sprName.empty())
			{
				const std::string resolvedSpr = ResolveResourcePath(modelFilePath, entry.sprName);
				if (!resolvedSpr.empty())
				{
					if (!sprite::LoadSprite(resolvedSpr.c_str(), entry.pSprite))
					{
						Warning("CStudioModelConfig: Failed to load sprite '%s'\n", resolvedSpr.c_str());
						entry.pSprite = nullptr;
					}
				}
				else
				{
					Warning("CStudioModelConfig: Could not locate sprite '%s' for '%s'\n", entry.sprName.c_str(), modelFilePath.c_str());
				}
			}

			m_BindSprs.emplace_back(std::move(entry));
		}
	}

	// Parse bindTex
	if (root.HasKey("bindTex") && root.Get("bindTex").IsArray())
	{
		for (const auto& item : root.Get("bindTex").AsArray())
		{
			if (!item.IsObject())
				continue;

			BindTexEntry entry;
			entry.texIndex = item.GetInt("texIndex", -1);
			entry.texName = item.GetString("texName");
			entry.resolvedTexIndex = FindTextureIndexByName(pTextureHdr, entry.texName);
			m_BindTexs.emplace_back(std::move(entry));
		}
	}

	// Parse fadeTex
	if (root.HasKey("fadeTex") && root.Get("fadeTex").IsArray())
	{
		for (const auto& item : root.Get("fadeTex").AsArray())
		{
			if (!item.IsObject())
				continue;

			FadeTexEntry entry;
			entry.texIndex = item.GetInt("texIndex", -1);
			if (item.HasKey("sequence") && item.Get("sequence").IsArray())
			{
				for (const auto& seqItem : item.Get("sequence").AsArray())
				{
					if (!seqItem.IsObject())
						continue;

					FadeTexSequenceConfig seq;
					seq.index = seqItem.GetInt("index", -1);
					seq.fadeIn = seqItem.GetFloat("fadeIn", 0.0f);
					seq.fadeOut = seqItem.GetFloat("fadeOut", 0.0f);
					seq.holdTime = seqItem.GetFloat("holdTime", 0.0f);
					seq.alphaMin = seqItem.GetFloat("alphaMin", 0.0f);
					seq.alphaMax = seqItem.GetFloat("alphaMax", 1.0f);
					seq.isFadeInOnce = seqItem.GetBool("isFadeInOnce", false);
					seq.r = seqItem.GetFloat("r", 1.0f);
					seq.g = seqItem.GetFloat("g", 1.0f);
					seq.b = seqItem.GetFloat("b", 1.0f);
					seq.brightness = seqItem.GetFloat("brightness", 1.0f);
					seq.tintMode = seqItem.GetBool("tintMode", false);
					entry.sequences.emplace_back(seq);
				}
			}
			m_FadeTexs.emplace_back(std::move(entry));
		}
	}

	// Parse colorTex
	if (root.HasKey("colorTex") && root.Get("colorTex").IsArray())
	{
		for (const auto& item : root.Get("colorTex").AsArray())
		{
			if (!item.IsObject())
				continue;

			ColorTexEntry entry;
			entry.texIndex = item.GetInt("texIndex", -1);
			if (item.HasKey("sequence") && item.Get("sequence").IsArray())
			{
				for (const auto& seqItem : item.Get("sequence").AsArray())
				{
					if (!seqItem.IsObject())
						continue;

					ColorTexSequenceConfig seq;
					seq.index = seqItem.GetInt("index", -1);
					seq.r = seqItem.GetFloat("r", 1.0f);
					seq.g = seqItem.GetFloat("g", 1.0f);
					seq.b = seqItem.GetFloat("b", 1.0f);
					seq.brightness = seqItem.GetFloat("brightness", 1.0f);
					seq.tintMode = seqItem.GetBool("tintMode", false);
					entry.sequences.emplace_back(seq);
				}
			}
			m_ColorTexs.emplace_back(std::move(entry));
		}
	}

	// Parse uvScroll
	if (root.HasKey("uvScroll") && root.Get("uvScroll").IsArray())
	{
		for (const auto& item : root.Get("uvScroll").AsArray())
		{
			if (!item.IsObject())
				continue;

			UVScrollEntry entry;
			entry.texIndex = item.GetInt("texIndex", -1);
			entry.texName = item.GetString("texName");
			entry.uSpeed = item.GetFloat("uSpeed", item.GetFloat("scrollU", 0.0f));
			entry.vSpeed = item.GetFloat("vSpeed", item.GetFloat("scrollV", 0.0f));
			entry.additive = item.GetBool("additive", false);

			if (entry.texIndex < 0 && !entry.texName.empty())
			{
				entry.texIndex = FindTextureIndexByName(pTextureHdr, entry.texName);
			}

			if (item.HasKey("sequence") && item.Get("sequence").IsArray())
			{
				for (const auto& seqItem : item.Get("sequence").AsArray())
				{
					if (!seqItem.IsObject())
						continue;

					UVScrollSequenceConfig seq;
					seq.index = seqItem.GetInt("index", -1);
					seq.uSpeed = seqItem.GetFloat("uSpeed", seqItem.GetFloat("scrollU", entry.uSpeed));
					seq.vSpeed = seqItem.GetFloat("vSpeed", seqItem.GetFloat("scrollV", entry.vSpeed));
					entry.sequences.emplace_back(seq);
				}
			}

			m_UVScrolls.emplace_back(std::move(entry));
		}
	}

	m_bLoaded = true;
	return true;
}

/*
*	Follows the engine's CTexSpriteMgr (hw.dll x64): the per-frame tick sub_18042A8A0 (slot 32), called from
*	StudioSetupSkin 0x1809A3D70 with the skin's texture index:
*	- only a "sequence" record whose index is the current sequence binds the sprite; without one the skin keeps
*	  its own texture (no record means no binding, also when "sequence" is missing);
*	- startFrame <= 0 means 0, endFrame <= 0 means the sprite's last frame index (numframes - 1, stored by
*	  sub_18042E780 when the sprite is loaded);
*	- isSyncFrame: frame = max(0, modelFrame - offsetFrame) + startFrame (frameRate unused). isLoop: a frame
*	  >= endFrame becomes (int)frame % endFrame + startFrame; otherwise it is clamped to endFrame, so a sprite
*	  shorter than the sequence holds its last frame (e.g. v_divinespearex attack sprites: 10 frames, 26 frame
*	  sequence);
*	- time driven: frame += dt * sprFPS * frameRate, at least startFrame, and a frame >= endFrame becomes
*	  (int)frame % endFrame + startFrame, so it cycles [startFrame, endFrame) (isLoop and offsetFrame unused).
*	  The engine accumulates dt per slot; the viewer computes the steady cycle from the current time;
*	- the frame index is truncated and handed to the sprite frame getter (out of range -> frame 0).
*	The sprite frame only replaces the texture image: blending and material still come from the skin texture
*	(the studio draw paths look the material up with the original texture id, dword_182B0131C).
*/
GLuint CStudioModelConfig::GetBoundSpriteTextureId(int texIndex, int iSequence, float flModelFrame, float flCurrentTime) const
{
	for (const auto& entry : m_BindSprs)
	{
		if (entry.texIndex != texIndex || !entry.pSprite || entry.pSprite->numframes <= 0)
			continue;

		const BindSprSequenceConfig* pMatchedSeq = nullptr;

		for (const auto& seq : entry.sequences)
		{
			if (seq.index == iSequence)
			{
				pMatchedSeq = &seq;
				break;
			}
		}

		if (!pMatchedSeq)
			continue;

		//Without endFrame the engine uses the sprite's last frame index: sub_18042E780 stores numframes - 1 when it
		//loads the sprite (0x18042E85A dec ecx). A non-looped synced sprite therefore holds its last frame.
		const int startF = std::max(0, pMatchedSeq->startFrame);
		const int endF = pMatchedSeq->endFrame > 0 ? pMatchedSeq->endFrame : entry.pSprite->numframes - 1;

		//A one frame sprite gives an end of 0 (the engine would divide by it); just show the start frame.
		if (endF <= 0)
			return GetSpriteFrameTextureId(entry.pSprite, startF);

		float frame = 0.0f;
		if (pMatchedSeq->isSyncFrame)
		{
			frame = std::max(0.0f, flModelFrame - static_cast<float>(pMatchedSeq->offsetFrame)) + static_cast<float>(startF);

			if (pMatchedSeq->isLoop)
			{
				if (frame >= static_cast<float>(endF))
					frame = static_cast<float>(static_cast<int>(frame) % endF + startF);
			}
			else
			{
				frame = std::min(frame, static_cast<float>(endF));
			}
		}
		else
		{
			if (endF > startF)
			{
				const float progress = std::max(0.0f, flCurrentTime * entry.sprFPS * pMatchedSeq->frameRate);
				frame = static_cast<float>(startF) + std::fmod(progress, static_cast<float>(endF - startF));
			}
			else
			{
				//Range is empty: the engine raises the frame to startFrame and wraps it once.
				frame = static_cast<float>(startF % endF + startF);
			}
		}

		return GetSpriteFrameTextureId(entry.pSprite, static_cast<int>(frame));
	}

	return 0;
}

int CStudioModelConfig::ResolveTextureIndex(int texIndex) const
{
	for (const auto& entry : m_BindTexs)
	{
		if (entry.texIndex == texIndex && entry.resolvedTexIndex >= 0)
		{
			return entry.resolvedTexIndex;
		}
	}
	return texIndex;
}

void CStudioModelConfig::GetColorModulation(int texIndex, int iSequence, float flCurrentTime, float& r, float& g, float& b, float& a) const
{
	for (const auto& entry : m_ColorTexs)
	{
		if (entry.texIndex != texIndex)
			continue;

		for (const auto& seq : entry.sequences)
		{
			if (seq.index == iSequence)
			{
				r *= seq.r * seq.brightness;
				g *= seq.g * seq.brightness;
				b *= seq.b * seq.brightness;
				break;
			}
		}
	}

	for (const auto& entry : m_FadeTexs)
	{
		if (entry.texIndex != texIndex)
			continue;

		for (const auto& seq : entry.sequences)
		{
			if (seq.index != iSequence)
				continue;

			const float cycle = seq.fadeIn + seq.holdTime + seq.fadeOut;
			float factor = 1.0f;
			if (cycle > 0.0f)
			{
				const float t = seq.isFadeInOnce ? std::min(flCurrentTime, cycle) : std::fmod(flCurrentTime, cycle);
				if (t < seq.fadeIn && seq.fadeIn > 0.0f)
				{
					factor = t / seq.fadeIn;
				}
				else if (t < seq.fadeIn + seq.holdTime)
				{
					factor = 1.0f;
				}
				else if (seq.fadeOut > 0.0f)
				{
					factor = 1.0f - (t - seq.fadeIn - seq.holdTime) / seq.fadeOut;
				}
				factor = std::clamp(factor, 0.0f, 1.0f);
			}

			const float alphaVal = seq.alphaMin + (seq.alphaMax - seq.alphaMin) * factor;
			r *= seq.r * seq.brightness;
			g *= seq.g * seq.brightness;
			b *= seq.b * seq.brightness;
			a *= alphaVal;
			break;
		}
	}
}

bool CStudioModelConfig::GetUVScroll(int texIndex, const char* pszTexName, int iSequence, float& outUSpeed, float& outVSpeed, bool& bOutAdditive) const
{
	for (const auto& entry : m_UVScrolls)
	{
		const bool matchIndex = (entry.texIndex >= 0 && entry.texIndex == texIndex);
		const bool matchName = (entry.texIndex < 0 && pszTexName && !entry.texName.empty() && EqualsIgnoreCase(pszTexName, entry.texName));
		if (!matchIndex && !matchName)
			continue;

		bOutAdditive = entry.additive;
		if (entry.sequences.empty())
		{
			outUSpeed = entry.uSpeed;
			outVSpeed = entry.vSpeed;
			return true;
		}

		for (const auto& seq : entry.sequences)
		{
			if (seq.index == iSequence)
			{
				outUSpeed = seq.uSpeed;
				outVSpeed = seq.vSpeed;
				return true;
			}
		}

		outUSpeed = entry.uSpeed;
		outVSpeed = entry.vSpeed;
		return true;
	}
	return false;
}
} // namespace studiomdl
