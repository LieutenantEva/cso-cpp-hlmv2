#include "CStudioModelConfig.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "shared/Logging.h"
#include "shared/sprite/CSprite.h"
#include "shared/studiomodel/studio.h"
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

GLuint GetSpriteFrameTextureId(const sprite::msprite_t* pSprite, int frameIndex)
{
	if (!pSprite || pSprite->numframes <= 0)
		return 0;

	if (frameIndex < 0)
		frameIndex = 0;
	frameIndex %= pSprite->numframes;

	const sprite::mspriteframedesc_t& framedesc = pSprite->frames[frameIndex];
	if (framedesc.type == sprite::spriteframetype_t::SINGLE)
	{
		return framedesc.frameptr ? framedesc.frameptr->gl_texturenum : 0;
	}

	const auto* pGroup = reinterpret_cast<const sprite::mspritegroup_t*>(framedesc.frameptr);
	if (!pGroup || pGroup->numframes <= 0)
		return 0;

	return pGroup->frames[0] ? pGroup->frames[0]->gl_texturenum : 0;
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
	m_bLoaded = false;
}

bool CStudioModelConfig::IsAdditiveTextureName(const char* pszTexName)
{
	if (!pszTexName || !*pszTexName)
		return false;

	// CSO additive/glow texture prefix: "$0b_"
	if (pszTexName[0] == '$' &&
		(pszTexName[1] == '0') &&
		(pszTexName[2] == 'b' || pszTexName[2] == 'B') &&
		pszTexName[3] == '_')
	{
		return true;
	}
	return false;
}

std::string CStudioModelConfig::ResolveResourcePath(const std::string& modelFilePath, const std::string& relativePath) const
{
	if (relativePath.empty())
		return {};

	std::filesystem::path rel(relativePath);
	if (rel.is_absolute() && std::filesystem::exists(rel))
		return rel.string();

	std::filesystem::path dir = std::filesystem::path(modelFilePath).parent_path();

	// Check relative to model directory first, then walk up parent directories (e.g. game root above models/)
	for (int depth = 0; depth < 6 && !dir.empty(); ++depth)
	{
		std::filesystem::path candidate = dir / rel;
		if (std::filesystem::exists(candidate))
			return candidate.string();

		if (dir == dir.root_path())
			break;
		dir = dir.parent_path();
	}

	return {};
}

bool CStudioModelConfig::LoadFromModelPath(const std::string& modelFilePath, const studiohdr_t* pTextureHdr)
{
	Clear();

	if (modelFilePath.empty())
		return false;

	std::filesystem::path jsonPath = std::filesystem::path(modelFilePath);
	jsonPath.replace_extension(".json");

	if (!std::filesystem::exists(jsonPath))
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

GLuint CStudioModelConfig::GetBoundSpriteTextureId(int texIndex, int iSequence, float flModelFrame, float flCurrentTime, bool& bOutAdditive) const
{
	bOutAdditive = false;
	for (const auto& entry : m_BindSprs)
	{
		if (entry.texIndex != texIndex || !entry.pSprite || entry.pSprite->numframes <= 0)
			continue;

		const BindSprSequenceConfig* pMatchedSeq = nullptr;
		if (entry.sequences.empty())
		{
			// No sequence filter specified: animate across all sequences
			const int totalFrames = entry.pSprite->numframes;
			const int frame = static_cast<int>(std::floor(flCurrentTime * entry.sprFPS)) % totalFrames;
			bOutAdditive = (entry.pSprite->texFormat == sprite::TexFormat::SPR_ADDITIVE);
			return GetSpriteFrameTextureId(entry.pSprite, frame);
		}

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

		const int maxSprFrame = entry.pSprite->numframes - 1;
		const int startF = std::clamp(pMatchedSeq->startFrame, 0, maxSprFrame);
		const int endF = (pMatchedSeq->endFrame > startF) ? std::min(pMatchedSeq->endFrame, maxSprFrame) : maxSprFrame;
		const int rangeCount = std::max(1, endF - startF + 1);

		float rawFrame = 0.0f;
		if (pMatchedSeq->isSyncFrame)
		{
			rawFrame = flModelFrame * pMatchedSeq->frameRate + static_cast<float>(pMatchedSeq->offsetFrame);
		}
		else
		{
			rawFrame = flCurrentTime * entry.sprFPS * pMatchedSeq->frameRate + static_cast<float>(pMatchedSeq->offsetFrame);
		}

		int frameIndex = static_cast<int>(std::floor(rawFrame));
		if (pMatchedSeq->isLoop || pMatchedSeq->endFrame == 0)
		{
			frameIndex = startF + ((frameIndex % rangeCount) + rangeCount) % rangeCount;
		}
		else
		{
			const int wrappedOffset = ((frameIndex % rangeCount) + rangeCount) % rangeCount;
			frameIndex = std::clamp(startF + wrappedOffset, startF, endF);
		}

		bOutAdditive = (entry.pSprite->texFormat == sprite::TexFormat::SPR_ADDITIVE);
		return GetSpriteFrameTextureId(entry.pSprite, frameIndex);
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
