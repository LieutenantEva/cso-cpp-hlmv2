#include <algorithm>
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <type_traits>

#include "shared/Platform.h"
#include "shared/Logging.h"

#include "utility/IOUtils.h"
#include "utility/StringUtils.h"

#include "cvar/CCVar.h"

#include "graphics/GraphicsUtils.h"
#include "graphics/Palette.h"

#include "CStudioModel.h"
#include "StudioEnvMap.h"
#include "StudioIce.h"
#include "StudioV2026.h"

#include "graphics/BMPFile.h"

#include "BC7.h"
#include "BC7Encoder.h"
#include "DDS.h"

namespace studiomdl
{
namespace
{
//Note: multiple libraries can include this file and define this cvar. The first library to register theirs wins.
//All others will point to that one. - Solokiller
static cvar::CCVar r_filtertextures("r_filtertextures", cvar::CCVarArgsBuilder().FloatValue(1).HelpInfo("Whether to filter textures or not"));

static cvar::CCVar r_powerof2textures("r_powerof2textures",
	cvar::CCVarArgsBuilder()
	.Flags(cvar::Flag::ARCHIVE)
	.FloatValue(1)
	.MinValue(0)
	.MaxValue(1)
	.HelpInfo("Whether to resize textures to power of 2 dimensions"));

void UploadRGBATexture(const int iWidth, const int iHeight, const byte* pData, GLuint textureId, const bool bFilterTextures)
{
	glBindTexture(GL_TEXTURE_2D, textureId);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, iWidth, iHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, pData);
	glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, bFilterTextures ? GL_LINEAR : GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, bFilterTextures ? GL_LINEAR : GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
}

//Dol differs only in texture storage
//Instead of pixels followed by RGB palette, it has a 32 byte texture name (name of file without extension), followed by an RGBA palette and pixels
void ConvertDolToMdl(byte* pBuffer, const mstudiotexture_t& texture)
{
	const int RGBA_PALETTE_CHANNELS = 4;

	auto palette = std::make_unique<byte[]>(PALETTE_SIZE);

	//Starts off with 32 byte texture name
	auto pSourcePalette = pBuffer + texture.index + 32;

	//Discard alpha value
	//TODO: convert alpha value somehow? is it even used?
	for (int i = 0; i < PALETTE_ENTRIES; ++i)
	{
		for (int j = 0; j < PALETTE_CHANNELS; ++j)
		{
			palette[i * PALETTE_CHANNELS + j] = pSourcePalette[i * RGBA_PALETTE_CHANNELS + j];
		}
	}

	const auto size = texture.width * texture.height;

	auto pixels = std::make_unique<byte[]>(size);

	auto pSourcePixels = pSourcePalette + PALETTE_ENTRIES * RGBA_PALETTE_CHANNELS;

	for (int i = 0; i < size; ++i)
	{
		auto pixel = pSourcePixels[i];

		auto masked = pixel & 0x1F;

		//Adjust the index to map to the correct palette entry
		if (masked >= 8)
		{
			if (masked >= 16)
			{
				if (masked < 24)
				{
					pixel -= 8;
				}
			}
			else
			{
				pixel += 8;
			}
		}

		pixels[i] = pixel;
	}

	//Now write the correct data to the model buffer
	auto pDestPixels = pBuffer + texture.index;

	for (int i = 0; i < size; ++i)
	{
		pDestPixels[i] = pixels[i];
	}

	auto pDestPalette = pBuffer + texture.index + texture.width * texture.height;

	memcpy(pDestPalette, palette.get(), PALETTE_SIZE);

	//Some data will be left dangling after the palette and before the next texture/end of file. Nothing will reference it though
	//in the SL version this will not be a problem since the file isn't loaded in one chunk
}

void UploadTexture(const mstudiotexture_t* ptexture, const byte* data, byte* pal, GLuint name, const bool bFilterTextures, const bool bPowerOf2)
{
	// unsigned *in, int inwidth, int inheight, unsigned *out,  int outwidth, int outheight;
	int		i, j;
	int		row1[MAX_TEXTURE_DIMS], row2[MAX_TEXTURE_DIMS], col1[MAX_TEXTURE_DIMS], col2[MAX_TEXTURE_DIMS];
	const byte* pix1, * pix2, * pix3, * pix4;

	// convert texture to power of 2
	int outwidth;
	int outheight;

	if (bPowerOf2)
	{
		if (!graphics::CalculateImageDimensions(ptexture->width, ptexture->height, outwidth, outheight))
			return;
	}
	else
	{
		outwidth = ptexture->width;
		outheight = ptexture->height;
	}

	const size_t uiSize = outwidth * outheight * 4;

	//Needs at least one pixel (satisfies code analysis)
	if (uiSize < 4)
		return;

	auto tex = std::make_unique<byte[]>(uiSize);

	/*
	int k = 0;
	for (i = 0; i < ptexture->height; i++)
	{
	for (j = 0; j < ptexture->width; j++)
	{

	in[k++] = pal[data[i * ptexture->width + j] * 3 + 0];
	in[k++] = pal[data[i * ptexture->width + j] * 3 + 1];
	in[k++] = pal[data[i * ptexture->width + j] * 3 + 2];
	in[k++] = 0xff;;
	}
	}

	gluScaleImage (GL_RGBA, ptexture->width, ptexture->height, GL_UNSIGNED_BYTE, in, outwidth, outheight, GL_UNSIGNED_BYTE, out);
	free (in);
	*/

	for (i = 0; i < outwidth; i++)
	{
		col1[i] = (int) ((i + 0.25) * (ptexture->width / (float) outwidth));
		col2[i] = (int) ((i + 0.75) * (ptexture->width / (float) outwidth));
	}

	for (i = 0; i < outheight; i++)
	{
		row1[i] = (int) ((i + 0.25) * (ptexture->height / (float) outheight)) * ptexture->width;
		row2[i] = (int) ((i + 0.75) * (ptexture->height / (float) outheight)) * ptexture->width;
	}

	const byte* const pAlpha = &pal[PALETTE_ALPHA_INDEX];

	//This modifies the model's data. Sets the mask color to black. This is also done by Jed's model viewer. (export texture has black)
	if (ptexture->flags & STUDIO_NF_MASKED)
	{
		pal[255 * 3 + 0] = pal[255 * 3 + 1] = pal[255 * 3 + 2] = 0;
	}

	auto out = tex.get();

	// scale down and convert to 32bit RGB
	for (i = 0; i < outheight; i++)
	{
		for (j = 0; j < outwidth; j++, out += 4)
		{
			pix1 = &pal[data[row1[i] + col1[j]] * 3];
			pix2 = &pal[data[row1[i] + col2[j]] * 3];
			pix3 = &pal[data[row2[i] + col1[j]] * 3];
			pix4 = &pal[data[row2[i] + col2[j]] * 3];

			out[0] = (pix1[0] + pix2[0] + pix3[0] + pix4[0]) >> 2;
			out[1] = (pix1[1] + pix2[1] + pix3[1] + pix4[1]) >> 2;
			out[2] = (pix1[2] + pix2[2] + pix3[2] + pix4[2]) >> 2;

			if (ptexture->flags & STUDIO_NF_MASKED && pix1 == pAlpha && pix2 == pAlpha && pix3 == pAlpha && pix4 == pAlpha)
			{
				//Set alpha to 0 to enable transparent pixel.
				out[3] = 0x00;
			}
			else
			{
				out[3] = 0xFF;
			}
		}
	}

	UploadRGBATexture(outwidth, outheight, tex.get(), name, bFilterTextures);
}

//Bilinear resize, only used to make non power of 2 version 2026 textures power of 2 when r_powerof2textures is set.
std::vector<byte> ResampleRGBA(const std::vector<byte>& in, const int inWidth, const int inHeight, const int outWidth, const int outHeight)
{
	std::vector<byte> out(static_cast<size_t>(outWidth) * outHeight * 4);

	for (int y = 0; y < outHeight; ++y)
	{
		const float fy = (y + 0.5f) * inHeight / outHeight - 0.5f;
		const int y0 = std::max(0, static_cast<int>(std::floor(fy)));
		const int y1 = std::min(inHeight - 1, y0 + 1);
		const float ty = std::max(0.f, fy - y0);

		for (int x = 0; x < outWidth; ++x)
		{
			const float fx = (x + 0.5f) * inWidth / outWidth - 0.5f;
			const int x0 = std::max(0, static_cast<int>(std::floor(fx)));
			const int x1 = std::min(inWidth - 1, x0 + 1);
			const float tx = std::max(0.f, fx - x0);

			for (int c = 0; c < 4; ++c)
			{
				const float top = in[(static_cast<size_t>(y0) * inWidth + x0) * 4 + c] * (1 - tx) + in[(static_cast<size_t>(y0) * inWidth + x1) * 4 + c] * tx;
				const float bottom = in[(static_cast<size_t>(y1) * inWidth + x0) * 4 + c] * (1 - tx) + in[(static_cast<size_t>(y1) * inWidth + x1) * 4 + c] * tx;

				out[(static_cast<size_t>(y) * outWidth + x) * 4 + c] = static_cast<byte>(top * (1 - ty) + bottom * ty + 0.5f);
			}
		}
	}

	return out;
}

/**
*	Uploads a version 2026 texture. The alpha channel only means something for masked textures (it is what the alpha test uses),
*	everywhere else it is forced opaque so it can't interfere with blending, unless bKeepAlpha is set ("$" textures
*	replaced by a TGA: the game uploads the TGA with its alpha, which "$xa" / "$xba" names blend with).
*/
void UploadRGBAImage(std::vector<byte> rgba, int width, int height, const int flags, const GLuint name, const bool bFilterTextures, const bool bPowerOf2,
	const bool bKeepAlpha = false)
{
	if (!(flags & STUDIO_NF_MASKED) && !bKeepAlpha)
	{
		for (size_t i = 3; i < rgba.size(); i += 4)
		{
			rgba[i] = 0xFF;
		}
	}

	int outWidth, outHeight;

	if (bPowerOf2 && graphics::CalculateImageDimensions(width, height, outWidth, outHeight) && (outWidth != width || outHeight != height))
	{
		rgba = ResampleRGBA(rgba, width, height, outWidth, outHeight);
		width = outWidth;
		height = outHeight;
	}

	UploadRGBATexture(width, height, rgba.data(), name, bFilterTextures);
}

/**
*	Uploads an image loaded from a file in place of a texture. As with the model's own textures, the cut out pixels of a
*	masked one are made black, so that filtering does not bring their color (often a bright key color) into the edges.
*/
void UploadReplacementImage(std::vector<byte> rgba, const int width, const int height, const int flags, const GLuint name, const bool bKeepAlpha)
{
	if (flags & STUDIO_NF_MASKED)
	{
		for (size_t i = 0; i + 3 < rgba.size(); i += 4)
		{
			if (rgba[i + 3] == 0)
			{
				rgba[i] = rgba[i + 1] = rgba[i + 2] = 0;
			}
		}
	}

	UploadRGBAImage(std::move(rgba), width, height, flags, name, r_filtertextures.GetBool(), r_powerof2textures.GetBool(), bKeepAlpha);
}

void UploadV2026Texture(const v2026::Texture& texture, const int flags, const GLuint name, const bool bFilterTextures, const bool bPowerOf2)
{
	UploadRGBAImage(texture.rgba, texture.width, texture.height, flags, name, bFilterTextures, bPowerOf2);
}

/**
*	"#WWWHHH" in a texture name, as Mod_LoadStudioTextures (hw.dll 0x18096B610) reads it: the first '#' anywhere in the
*	name, then three digits of width and three of height (100 * d1 + 10 * d2 + d3). Such a texture is loaded from
*	"models/texture/<name>" (load_mdl_common_texture 0x18096C9A0) instead of the data in the model.
*/
bool ParseExternalTextureSize(const char* pszName, int& iWidth, int& iHeight)
{
	const char* pszHash = std::strchr(pszName, '#');

	if (!pszHash)
		return false;

	int digits[6];

	for (int i = 0; i < 6; ++i)
	{
		const char c = pszHash[1 + i];

		if (c < '0' || c > '9')
			return false;

		digits[i] = c - '0';
	}

	iWidth = 100 * digits[0] + 10 * digits[1] + digits[2];
	iHeight = 100 * digits[3] + 10 * digits[4] + digits[5];

	return iWidth > 0 && iHeight > 0;
}

/**
*	Loads a DDS file (BC7 or uncompressed RGB(A), see dds::Parse): its top mip as RGBA8.
*/
bool LoadDDSImage(const std::string& fileName, int& iWidth, int& iHeight, std::vector<uint8_t>& rgba)
{
	std::ifstream file(std::filesystem::u8path(fileName), std::ios::binary);

	if (!file)
		return false;

	const std::vector<uint8_t> contents{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};

	dds::Image image;
	std::string error;

	if (!dds::Parse(contents.data(), contents.size(), image, error))
		return false;

	if (image.isBC7)
	{
		if (bc7::DecodeImage(image.data.data(), dds::BC7LevelSize(image.width, image.height, 0), image.width, image.height, rgba) < 0)
			return false;
	}
	else
	{
		rgba = std::move(image.data);
	}

	iWidth = image.width;
	iHeight = image.height;
	return true;
}

/**
*	Loads a BMP, TGA or DDS image. Names without a known extension (a few retail files have none) are tried as all of them.
*/
bool LoadExternalImage(const std::string& fileName, int& iWidth, int& iHeight, std::vector<uint8_t>& rgba)
{
	std::string extension = std::filesystem::u8path(fileName).extension().u8string();
	std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

	const bool bKnownExtension = extension == ".bmp" || extension == ".tga" || extension == ".dds";

	if ((extension == ".dds" || !bKnownExtension) && LoadDDSImage(fileName, iWidth, iHeight, rgba))
		return true;

	if (extension == ".dds")
		return false;

	if (extension != ".tga" && graphics::bmpfile::LoadBMPFileRGBA(fileName.c_str(), iWidth, iHeight, rgba, nullptr, true))
		return true;

	if (extension != ".bmp")
	{
		TgaImage image;

		if (LoadTga(fileName, image))
		{
			iWidth = image.width;
			iHeight = image.height;
			rgba = std::move(image.rgba);
			return true;
		}
	}

	return false;
}

/**
*	Finds the file of a "#" texture: models/texture/<name> searched like the game's other files (see ResolveGameFile),
*	also texture/<name> next to the model for loose sample folders. load_mdl_common_texture rewrites the extension of
*	"$" names to .tga and, for a missing .dds, tries the other extensions; the same is done here.
*	The viewer looks in the model's own folder first (not something the game does): <name>, then <name> without its
*	"#WWWHHH" (e.g. CSO_Girl_Hand_long.bmp for #512512CSO_Girl_Hand_long.dds), so a hand texture can simply be put next
*	to the model.
*/
std::string FindExternalTextureFile(const std::string& modelFilePath, const std::string& textureName)
{
	if (textureName.empty())
		return {};

	std::vector<std::string> names{textureName};

	const auto dot = textureName.find_last_of('.');
	const std::string stem = dot != std::string::npos ? textureName.substr(0, dot) : textureName;
	std::string extension = dot != std::string::npos ? textureName.substr(dot) : std::string{};
	std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

	if (textureName[0] == '$' && extension != ".dds" && textureName.size() > 3)
		names[0] = textureName.substr(0, textureName.size() - 3) + "tga";
	else if (extension == ".dds")
	{
		names.push_back(stem + ".bmp");
		names.push_back(stem + ".tga");
	}

	const auto modelDir = std::filesystem::u8path(modelFilePath).parent_path();

	if (!modelFilePath.empty())
	{
		std::error_code error;

		for (const auto& name : names)
		{
			std::vector<std::string> localNames{name};

			//The name after "#WWWHHH" (ParseExternalTextureSize accepted those 6 digits).
			if (const auto hash = name.find('#'); hash != std::string::npos && name.size() > hash + 7)
				localNames.push_back(name.substr(0, hash) + name.substr(hash + 7));

			for (const auto& localName : localNames)
			{
				if (const auto local = modelDir / std::filesystem::u8path(localName); std::filesystem::is_regular_file(local, error))
					return local.u8string();
			}
		}
	}

	for (const auto& name : names)
	{
		for (const char* pszDir : {"models/texture/", "texture/"})
		{
			std::string path = ResolveGameFile(modelFilePath, pszDir + name);

			if (!path.empty())
				return path;
		}
	}

	return {};
}

/**
*	Finds the replacement image of a "$" texture. Mod_LoadStudioTextures (hw.dll 0x18096B610) builds
*	"<folder of the model>/<texture name>" with the last three characters replaced by "tga", and
*	load_mdl_texture_file (0x18096CEC0) tries that name with ".dds" first, then the TGA. If one exists it replaces the
*	image stored in the model. The archives hold 160 such files, all TGA (e.g. models/$0a_ef_sfboomerang6_smoke.tga,
*	a fully transparent 16x16 that hides that mesh), so only TGA is looked for: next to the model, then as
*	models/<name> in the game search order.
*/
std::string FindDollarTextureFile(const std::string& modelFilePath, const std::string& textureName)
{
	if (textureName.size() < 4 || textureName[0] != '$')
		return {};

	const std::string tgaName = textureName.substr(0, textureName.size() - 3) + "tga";

	std::error_code error;

	if (const auto local = std::filesystem::u8path(modelFilePath).parent_path() / std::filesystem::u8path(tgaName);
		std::filesystem::is_regular_file(local, error))
	{
		return local.u8string();
	}

	return ResolveGameFile(modelFilePath, "models/" + tgaName);
}

void UploadV2026Textures(const v2026::StudioModelData& data, const studiohdr_t& hdr, std::vector<GLuint>& textures, const bool bFilterTextures, const bool bPowerOf2)
{
	for (size_t i = 0; i < data.textures.size(); ++i)
	{
		GLuint name;

		glBindTexture(GL_TEXTURE_2D, 0);
		glGenTextures(1, &name);

		UploadV2026Texture(data.textures[i], hdr.GetTexture(static_cast<int>(i))->flags, name, bFilterTextures, bPowerOf2);

		textures.emplace_back(name);
	}
}

size_t UploadTextures(studiohdr_t& textureHdr, std::vector<GLuint>& textures, const bool bFilterTextures, const bool bPowerOf2, const bool bIsDol)
{
	size_t uiNumTextures = 0;

	if (textureHdr.textureindex > 0 && textureHdr.numtextures <= CStudioModel::MAX_TEXTURES)
	{
		mstudiotexture_t* ptexture = textureHdr.GetTextures();

		byte* pIn = reinterpret_cast<byte*>(&textureHdr);

		const int n = textureHdr.numtextures;

		std::vector<mstudiotexture_t> texturesss(ptexture, ptexture + n);

		int nums = texturesss.size();

		for (int i = 0; i < n; ++i)
		{
			GLuint name;

			glBindTexture(GL_TEXTURE_2D, 0);
			glGenTextures(1, &name);

			if (bIsDol)
			{
				ConvertDolToMdl(pIn, ptexture[i]);
			}

			UploadTexture(&ptexture[i], pIn + ptexture[i].index, pIn + ptexture[i].width * ptexture[i].height + ptexture[i].index, name, bFilterTextures, bPowerOf2);

			textures.emplace_back(name);
		}

		uiNumTextures = n;
	}

	return uiNumTextures;
}
}

bool LoadTextureImageFile(const std::string& fileName, int& iWidth, int& iHeight, std::vector<uint8_t>& rgba)
{
	return LoadExternalImage(fileName, iWidth, iHeight, rgba);
}

GLuint CreateTextureFromRGBA(const std::vector<uint8_t>& rgba, const int iWidth, const int iHeight, const int flags, const bool bKeepAlpha)
{
	if (iWidth <= 0 || iHeight <= 0 || rgba.size() < static_cast<size_t>(iWidth) * iHeight * 4)
		return 0;

	GLuint name = 0;

	glBindTexture(GL_TEXTURE_2D, 0);
	glGenTextures(1, &name);

	UploadReplacementImage(rgba, iWidth, iHeight, flags, name, bKeepAlpha);

	return name;
}

bool PasteOntoSkin(const GLuint skin, const int iSkinWidth, const int iSkinHeight, const int iAtlasWidth, const int iAtlasHeight,
	int& iWidth, int& iHeight, std::vector<uint8_t>& rgba)
{
	if (iWidth <= 0 || iHeight <= 0 || iWidth > iAtlasWidth || iHeight > iAtlasHeight || iSkinWidth <= 0 || iSkinHeight <= 0)
		return false;

	GLint iTexWidth = 0, iTexHeight = 0;

	glBindTexture(GL_TEXTURE_2D, skin);
	glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &iTexWidth);
	glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &iTexHeight);

	if (iTexWidth <= 0 || iTexHeight <= 0)
		return false;

	std::vector<byte> texels(static_cast<size_t>(iTexWidth) * iTexHeight * 4);

	glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels.data());

	const int iCopyWidth = std::min(iSkinWidth, iAtlasWidth);
	const int iCopyHeight = std::min(iSkinHeight, iAtlasHeight);

	if (iTexWidth != iSkinWidth || iTexHeight != iSkinHeight)
		texels = ResampleRGBA(texels, iTexWidth, iTexHeight, iSkinWidth, iSkinHeight);

	std::vector<uint8_t> atlas(static_cast<size_t>(iAtlasWidth) * iAtlasHeight * 4);

	for (int y = 0; y < iCopyHeight; ++y)
	{
		memcpy(&atlas[static_cast<size_t>(y) * iAtlasWidth * 4], &texels[static_cast<size_t>(y) * iSkinWidth * 4], static_cast<size_t>(iCopyWidth) * 4);
	}

	//Bottom left (hw.dll sub_180B7CDC0).
	for (int y = 0; y < iHeight; ++y)
	{
		memcpy(&atlas[static_cast<size_t>(iAtlasHeight - iHeight + y) * iAtlasWidth * 4], &rgba[static_cast<size_t>(y) * iWidth * 4], static_cast<size_t>(iWidth) * 4);
	}

	rgba = std::move(atlas);
	iWidth = iAtlasWidth;
	iHeight = iAtlasHeight;

	return true;
}

CStudioModel::CStudioModel(std::string&& fileName, studio_ptr<studiohdr_t>&& pStudioHdr, studio_ptr<studiohdr_t>&& pTextureHdr,
	std::vector<studio_ptr<studioseqhdr_t>>&& sequenceHeaders, std::vector<GLuint>&& textures,
	std::unique_ptr<v2026::StudioModelData>&& v2026Data)
	: m_FileName(std::move(fileName))
	, m_pStudioHdr(std::move(pStudioHdr))
	, m_pTextureHdr(std::move(pTextureHdr))
	, m_SequenceHeaders(std::move(sequenceHeaders))
	, m_Textures(std::move(textures))
	, m_pV2026Data(std::move(v2026Data))
{
	assert(m_pStudioHdr);

	const studiohdr_t* pTexHdr = GetTextureHeader();
	m_Config.LoadFromModelPath(m_FileName, pTexHdr);

	if (pTexHdr && pTexHdr->numtextures > 0)
	{
		m_TextureUVConfigs.resize(static_cast<size_t>(pTexHdr->numtextures));
		const mstudiotexture_t* pTextures = pTexHdr->GetTextures();
		for (int i = 0; i < pTexHdr->numtextures; ++i)
		{
			float uSpeed = 0.0f;
			float vSpeed = 0.0f;
			bool bAdditive = false;
			if (m_Config.GetUVScroll(i, pTextures ? pTextures[i].name : nullptr, 0, uSpeed, vSpeed, bAdditive))
			{
				m_TextureUVConfigs[static_cast<size_t>(i)].flUScrollSpeed = uSpeed;
				m_TextureUVConfigs[static_cast<size_t>(i)].flVScrollSpeed = vSpeed;
			}
		}
	}

	LoadExternalTextures();
}

void CStudioModel::LoadExternalTextures()
{
	//Version 2026 textures are true colour data of their own, except "#WWWHHH" ones (hand textures): those are 4x1
	//placeholders like in the older versions, and the image comes from models/texture. Their texture coordinates are
	//normalized, so only the image is replaced.
	const bool bV2026 = IsV2026();

	const studiohdr_t* const pTexHdr = GetTextureHeader();

	if (!pTexHdr || pTexHdr->numtextures <= 0)
		return;

	m_ExternalTextures.resize(static_cast<size_t>(pTexHdr->numtextures));

	const mstudiotexture_t* const pTextures = pTexHdr->GetTextures();

	for (int i = 0; i < pTexHdr->numtextures; ++i)
	{
		auto& external = m_ExternalTextures[static_cast<size_t>(i)];

		char name[sizeof(pTextures[i].name) + 1]{};
		std::strncpy(name, pTextures[i].name, sizeof(pTextures[i].name));

		if (!ParseExternalTextureSize(name, external.uvWidth, external.uvHeight))
		{
			external = {};

			if (bV2026)
				continue;

			//"$" names without "#": a TGA next to the model replaces the image, and its size becomes the texture's
			//size (load_mdl_texture_file stores it in the texture's width/height, which scale the coordinates).
			const std::string dollarFile = FindDollarTextureFile(m_FileName, name);

			if (dollarFile.empty())
				continue;

			if (!LoadExternalImage(dollarFile, external.width, external.height, external.rgba))
			{
				Warning("Texture \"%s\": could not load \"%s\"\n", name, dollarFile.c_str());
				external = {};
				continue;
			}

			external.uvWidth = external.width;
			external.uvHeight = external.height;
			external.bKeepAlpha = true;

			Message("Texture \"%s\": replaced by \"%s\" (%dx%d)\n", name, dollarFile.c_str(), external.width, external.height);

			UploadExternalTexture(i, pTextures[i].flags);
			continue;
		}

		const std::string fileName = FindExternalTextureFile(m_FileName, name);

		if (fileName.empty())
		{
			//The engine binds no texture in this case.
			Warning("Texture \"%s\": not found next to the model or in models/texture, showing the placeholder stored in the model\n", name);
			continue;
		}

		if (!LoadExternalImage(fileName, external.width, external.height, external.rgba))
		{
			Warning("Texture \"%s\": could not load \"%s\"\n", name, fileName.c_str());
			external.width = external.height = 0;
			external.rgba.clear();
			continue;
		}

		Message("Texture \"%s\": loaded \"%s\" (%dx%d)\n", name, fileName.c_str(), external.width, external.height);

		UploadExternalTexture(i, pTextures[i].flags);
	}
}

void CStudioModel::UploadExternalTexture(const int iIndex, const int flags)
{
	const auto& external = m_ExternalTextures[static_cast<size_t>(iIndex)];

	UploadReplacementImage(external.rgba, external.width, external.height, flags, m_Textures[static_cast<size_t>(iIndex)],
		external.bKeepAlpha);
}

void CStudioModel::GetTextureUVSize(const int iIndex, int& iWidth, int& iHeight) const
{
	iWidth = 1;
	iHeight = 1;

	const studiohdr_t* const pTexHdr = GetTextureHeader();

	if (!pTexHdr || iIndex < 0 || iIndex >= pTexHdr->numtextures)
		return;

	if (static_cast<size_t>(iIndex) < m_ExternalTextures.size() && m_ExternalTextures[static_cast<size_t>(iIndex)].uvWidth > 0)
	{
		iWidth = m_ExternalTextures[static_cast<size_t>(iIndex)].uvWidth;
		iHeight = m_ExternalTextures[static_cast<size_t>(iIndex)].uvHeight;
		return;
	}

	const mstudiotexture_t* const pTexture = pTexHdr->GetTexture(iIndex);

	iWidth = std::max(1, pTexture->width);
	iHeight = std::max(1, pTexture->height);
}

bool CStudioModel::IsExternalTextureLoaded(const int iIndex) const
{
	return iIndex >= 0 && static_cast<size_t>(iIndex) < m_ExternalTextures.size()
		&& !m_ExternalTextures[static_cast<size_t>(iIndex)].rgba.empty();
}

CStudioModel::~CStudioModel()
{
	glDeleteTextures(GetTextureHeader()->numtextures, m_Textures.data());
	m_Textures.clear();
}

TextureUVConfig CStudioModel::GetTextureUVConfig(const int iIndex) const
{
	if (iIndex < 0 || static_cast<size_t>(iIndex) >= m_TextureUVConfigs.size())
	{
		return {};
	}
	return m_TextureUVConfigs[static_cast<size_t>(iIndex)];
}

void CStudioModel::SetTextureUVScroll(const int iIndex, const float flUSpeed, const float flVSpeed)
{
	if (iIndex < 0 || static_cast<size_t>(iIndex) >= m_TextureUVConfigs.size())
	{
		return;
	}
	m_TextureUVConfigs[static_cast<size_t>(iIndex)].flUScrollSpeed = flUSpeed;
	m_TextureUVConfigs[static_cast<size_t>(iIndex)].flVScrollSpeed = flVSpeed;
}

mstudioanim_t* CStudioModel::GetAnim(mstudioseqdesc_t* pseqdesc) const
{
	mstudioseqgroup_t* pseqgroup = m_pStudioHdr->GetSequenceGroup(pseqdesc->seqgroup);

	if (pseqdesc->seqgroup == 0)
	{
		return (mstudioanim_t*) ((byte*) m_pStudioHdr.get() + pseqgroup->unused2 + pseqdesc->animindex);
	}

	return (mstudioanim_t*) ((byte*) m_SequenceHeaders[pseqdesc->seqgroup - 1].get() + pseqdesc->animindex);
}

mstudiomodel_t* CStudioModel::GetModelByBodyPart(const int iBody, const int iBodyPart) const
{
	mstudiobodyparts_t* pbodypart = m_pStudioHdr->GetBodypart(iBodyPart);

	int index = iBody / pbodypart->base;
	index = index % pbodypart->nummodels;

	return (mstudiomodel_t*) ((byte*) m_pStudioHdr.get() + pbodypart->modelindex) + index;
}

const v2026::Model* CStudioModel::GetV2026Model(const mstudiomodel_t* pModel) const
{
	if (!m_pV2026Data)
	{
		return nullptr;
	}

	return m_pV2026Data->FindModel(m_pStudioHdr->GetData(), pModel);
}

bool CStudioModel::GetV2026SubMeshUVs(const mstudiomesh_t* pMesh, std::vector<glm::vec2>& uvs) const
{
	uvs.clear();

	if (!m_pV2026Data)
	{
		return false;
	}

	const auto ref = m_pV2026Data->FindSubMesh(pMesh);

	if (!ref)
	{
		return false;
	}

	const auto& mesh = m_pV2026Data->GetMesh(*ref);
	const auto& sub = m_pV2026Data->GetSubMesh(*ref);

	uvs.reserve(sub.indexCount);

	for (uint32_t i = 0; i < sub.indexCount; ++i)
	{
		uvs.push_back(mesh.vertices[mesh.indices[sub.firstIndex + i]].uv);
	}

	return true;
}

namespace
{
//Lowercase extension of a file name including the dot, or an empty string.
std::string GetLowerExtension(const char* pszFileName)
{
	const std::string fileName{pszFileName ? pszFileName : ""};

	const auto dot = fileName.find_last_of('.');
	const auto separator = fileName.find_last_of("/\\");

	if (dot == std::string::npos || (separator != std::string::npos && dot < separator))
	{
		return {};
	}

	std::string extension = fileName.substr(dot);

	for (auto& c : extension)
	{
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}

	return extension;
}
}

bool CStudioModel::ExportV2026Texture(const int iIndex, const char* pszFileName) const
{
	if (GetLowerExtension(pszFileName) == ".bmp")
	{
		return ExportV2026TextureBMP(iIndex, pszFileName);
	}

	return ExportV2026TextureDDS(iIndex, pszFileName);
}

std::string CStudioModel::ImportV2026Texture(const int iIndex, const char* pszFileName)
{
	const auto extension = GetLowerExtension(pszFileName);

	if (extension == ".dds")
	{
		return ImportV2026TextureDDS(iIndex, pszFileName);
	}

	if (extension == ".bmp")
	{
		int width, height;
		std::vector<uint8_t> rgba;
		std::string error;

		if (!graphics::bmpfile::LoadBMPFileRGBA(pszFileName, width, height, rgba, &error))
		{
			return error;
		}

		return ImportV2026TextureRGBA(iIndex, width, height, rgba.data());
	}

	return "Unsupported file type. Use a .dds or .bmp file";
}

bool CStudioModel::ExportV2026TextureDDS(const int iIndex, const char* pszFileName) const
{
	if (!m_pV2026Data || iIndex < 0 || static_cast<size_t>(iIndex) >= m_pV2026Data->textures.size() || !pszFileName)
	{
		return false;
	}

	const auto& texture = m_pV2026Data->textures[iIndex];

	const auto file = dds::WriteBC7(texture.width, texture.height, texture.mipLevels, texture.compressed.data());

	FILE* pFile = utf8_fopen(pszFileName, "wb");

	if (!pFile)
	{
		return false;
	}

	const bool bSuccess = fwrite(file.data(), 1, file.size(), pFile) == file.size();

	fclose(pFile);

	return bSuccess;
}

std::string CStudioModel::ImportV2026TextureDDS(const int iIndex, const char* pszFileName)
{
	if (!m_pV2026Data || iIndex < 0 || static_cast<size_t>(iIndex) >= m_pV2026Data->textures.size() || !pszFileName)
	{
		return "Invalid texture";
	}

	FILE* pFile = utf8_fopen(pszFileName, "rb");

	if (!pFile)
	{
		return "Could not open the file";
	}

	std::vector<byte> contents;

	{
		byte buffer[65536];
		size_t read;

		constexpr size_t MAX_FILE_SIZE = 512 * 1024 * 1024;

		while ((read = fread(buffer, 1, sizeof(buffer), pFile)) > 0)
		{
			contents.insert(contents.end(), buffer, buffer + read);

			if (contents.size() > MAX_FILE_SIZE)
			{
				fclose(pFile);
				return "The file is too large";
			}
		}
	}

	fclose(pFile);

	dds::Image image;
	std::string error;

	if (!dds::Parse(contents.data(), contents.size(), image, error))
	{
		return error;
	}

	if (!image.isBC7)
	{
		return ImportV2026TextureRGBA(iIndex, image.width, image.height, image.data.data());
	}

	try
	{
		m_pV2026Data->ReplaceTexture(iIndex, image.width, image.height, image.mipLevels, std::move(image.data));
	}
	catch (const v2026::StudioModelV2026Error& e)
	{
		return e.what();
	}

	OnV2026TextureReplaced(iIndex);

	return {};
}

std::string CStudioModel::ImportV2026TextureRGBA(const int iIndex, const int iWidth, const int iHeight, const uint8_t* pRGBA)
{
	if (!m_pV2026Data || iIndex < 0 || static_cast<size_t>(iIndex) >= m_pV2026Data->textures.size() || !pRGBA)
	{
		return "Invalid texture";
	}

	if (iWidth <= 0 || iHeight <= 0 || iWidth > 16384 || iHeight > 16384)
	{
		return "Unsupported image dimensions";
	}

	//Keep the number of mip levels the model uses for this texture
	const int levels = std::min(std::max(m_pV2026Data->textures[iIndex].mipLevels, 1), dds::FullMipCount(iWidth, iHeight));

	try
	{
		m_pV2026Data->ReplaceTexture(iIndex, iWidth, iHeight, levels, bc7::EncodeMipChain(pRGBA, iWidth, iHeight, levels));
	}
	catch (const v2026::StudioModelV2026Error& e)
	{
		return e.what();
	}

	OnV2026TextureReplaced(iIndex);

	return {};
}

void CStudioModel::OnV2026TextureReplaced(const int iIndex)
{
	const auto& texture = m_pV2026Data->textures[iIndex];

	//The records the rest of the program sees
	mstudiotexture_t* const pRecord = m_pStudioHdr->GetTexture(iIndex);

	pRecord->width = texture.width;
	pRecord->height = texture.height;

	//An imported image replaces the one loaded from models/texture for a "#" texture.
	if (static_cast<size_t>(iIndex) < m_ExternalTextures.size())
	{
		m_ExternalTextures[static_cast<size_t>(iIndex)] = {};
	}

	ReuploadTexture(pRecord);
}

bool CStudioModel::ExportV2026TextureBMP(const int iIndex, const char* pszFileName) const
{
	if (!m_pV2026Data || iIndex < 0 || static_cast<size_t>(iIndex) >= m_pV2026Data->textures.size())
	{
		return false;
	}

	const auto& texture = m_pV2026Data->textures[iIndex];

	return graphics::bmpfile::SaveBMPFileRGBA(pszFileName, texture.width, texture.height, texture.rgba.data());
}

int CStudioModel::GetBodyValueForGroup(int compositeValue, int group) const
{
	if (group >= m_pStudioHdr->numbodyparts)
	{
		return -1;
	}

	const mstudiobodyparts_t* const bodyPart = m_pStudioHdr->GetBodypart(group);

	return (compositeValue / bodyPart->base) % bodyPart->nummodels;
}

bool CStudioModel::CalculateBodygroup(const int iGroup, const int iValue, int& iInOutBodygroup) const
{
	if (iGroup > m_pStudioHdr->numbodyparts)
		return false;

	const mstudiobodyparts_t* const pbodypart = m_pStudioHdr->GetBodypart(iGroup);

	int iCurrent = (iInOutBodygroup / pbodypart->base) % pbodypart->nummodels;

	if (iValue >= pbodypart->nummodels)
		return true;

	iInOutBodygroup = (iInOutBodygroup - (iCurrent * pbodypart->base) + (iValue * pbodypart->base));

	return true;
}

GLuint CStudioModel::GetTextureId(const int iIndex) const
{
	const studiohdr_t* const pHdr = GetTextureHeader();

	if (!pHdr)
		return GL_INVALID_TEXTURE_ID;

	if (iIndex < 0 || iIndex >= pHdr->numtextures)
		return GL_INVALID_TEXTURE_ID;

	return m_Textures[iIndex];
}

void CStudioModel::ReplaceTexture(mstudiotexture_t* ptexture, byte* data, byte* pal, GLuint textureId)
{
	if (IsV2026())
	{
		//Version 2026 textures are true color BC7, there is no 8 bit data to replace them with
		Error("CStudioModel::ReplaceTexture: Cannot replace textures of version 2026 models\n");
		return;
	}

	UploadTexture(ptexture, data, pal, textureId, r_filtertextures.GetBool(), r_powerof2textures.GetBool());
}

void CStudioModel::ReuploadTexture(mstudiotexture_t* ptexture)
{
	assert(ptexture);

	auto header = GetTextureHeader();

	const int iIndex = ptexture - header->GetTextures();

	if (iIndex < 0 || iIndex >= header->numtextures)
	{
		Error("CStudioModel::ReuploadTexture: Invalid texture!");
		return;
	}

	GLuint textureId = m_Textures[iIndex];

	//"#" textures show the image from models/texture, not the placeholder in the model.
	if (IsExternalTextureLoaded(iIndex))
	{
		UploadExternalTexture(iIndex, ptexture->flags);
		return;
	}

	if (IsV2026())
	{
		UploadV2026Texture(m_pV2026Data->textures[iIndex], ptexture->flags, textureId, r_filtertextures.GetBool(), r_powerof2textures.GetBool());
		return;
	}

	UploadTexture(ptexture,
		header->GetData() + ptexture->index,
		header->GetData() + ptexture->index + ptexture->width * ptexture->height, textureId, r_filtertextures.GetBool(), r_powerof2textures.GetBool());
}

namespace
{
template<typename T>
studio_ptr<T> LoadStudioHeader(const char* const pszFilename, const bool bAllowSeqGroup)
{
	// load the model
	FILE* pFile = utf8_fopen(pszFilename, "rb");

	if (!pFile)
	{
		throw StudioModelNotFound(std::string{"File \""} + pszFilename + "\" not found");
	}

	fseek(pFile, 0, SEEK_END);
	const size_t size = ftell(pFile);
	fseek(pFile, 0, SEEK_SET);

	auto buffer = std::make_unique<byte[]>(size);

	auto pStudioHdr = reinterpret_cast<T*>(buffer.get());

	const size_t uiRead = fread(pStudioHdr, size, 1, pFile);
	fclose(pFile);

	if (uiRead != 1)
	{
		throw StudioModelInvalidFormat(std::string{"Error reading file\""} + pszFilename + "\"");
	}

	if (strncmp(reinterpret_cast<const char*>(&pStudioHdr->id), STUDIOMDL_HDR_ID, 4) &&
		strncmp(reinterpret_cast<const char*>(&pStudioHdr->id), STUDIOMDL_SEQ_ID, 4))
	{
		throw StudioModelInvalidFormat(std::string{"The file \""} + pszFilename + "\" is neither a studio header nor a sequence header");
	}

	if (!bAllowSeqGroup && !strncmp(reinterpret_cast<const char*>(&pStudioHdr->id), STUDIOMDL_SEQ_ID, 4))
	{
		throw StudioModelInvalidFormat(std::string{"File \""} + pszFilename + "\": Expected a main studio model file, got a sequence file");
	}

	if (pStudioHdr->version != STUDIO_VERSION && pStudioHdr->version != STUDIO_VERSION_V2026 && !IsEncryptedStudioVersion(pStudioHdr->version))
	{
		throw StudioModelVersionDiffers(std::string{"File \""} + pszFilename + "\": version differs: expected \"" +
			std::to_string(STUDIO_VERSION) + "\", \"" + std::to_string(STUDIO_VERSION_ICE_KEY0) + "\", \"" +
			std::to_string(STUDIO_VERSION_ICE_KEY1) + "\" or \"" + std::to_string(STUDIO_VERSION_V2026) + "\", got \"" +
			std::to_string(pStudioHdr->version) + "\"",
			pStudioHdr->version);
	}

	//Validate header length. This should always be valid since it's set by the compiler
	if (pStudioHdr->length < 0 || (static_cast<size_t>(pStudioHdr->length) != size))
	{
		throw StudioModelException(std::string{"File \""} + pszFilename + "\": length does not match file size: expected \""
			+ std::to_string(size) + "\", got \"" + std::to_string(pStudioHdr->length) + "\"");
	}

	//Versions 20 and 21 are version 10 models with encrypted textures and vertices. Decrypt them here so the rest of the program
	//only ever sees version 10 data (hw.dll does the same). Sequence group files have nothing encrypted.
	if (IsEncryptedStudioVersion(pStudioHdr->version))
	{
		const int iOriginalVersion = pStudioHdr->version;

		if constexpr (std::is_same_v<T, studiohdr_t>)
		{
			if (!strncmp(reinterpret_cast<const char*>(&pStudioHdr->id), STUDIOMDL_HDR_ID, 4))
			{
				const int iSkipped = DecryptStudioHeader(*pStudioHdr, size);

				if (iSkipped > 0)
				{
					Warning("%s: %d encrypted region(s) lie outside the file and were not decrypted\n", pszFilename, iSkipped);
				}
			}
		}

		pStudioHdr->version = STUDIO_VERSION;

		Message("%s: decrypted version %d model (loaded as version %d)\n", pszFilename, iOriginalVersion, STUDIO_VERSION);
	}

	buffer.release();

	return studio_ptr<T>(pStudioHdr);
}

bool ReadWholeFile(const std::filesystem::path& fileName, std::vector<byte>& data)
{
	std::ifstream file(fileName, std::ios::binary | std::ios::ate);

	if (!file)
	{
		return false;
	}

	const auto size = static_cast<std::streamoff>(file.tellg());

	if (size < 0)
	{
		return false;
	}

	data.resize(static_cast<size_t>(size));
	file.seekg(0);

	return size == 0 || static_cast<bool>(file.read(reinterpret_cast<char*>(data.data()), size));
}

/**
*	Lays out one CSO "<model>N.seq" file the way hw.dll's Mod_MergeSeqGroups (0x180933D70) does.
*	File layout: int numseq; int seqindex; then the events and pivots of each sequence in order, then the animations,
*	then numseq mstudioseqdesc_t at seqindex (the end of the file). The indices stored in the records are those of the
*	model the file was split from, so the engine recomputes them: events then pivots of each sequence follow the 8 byte
*	header, the first animation follows them, and each next animation starts where the stored animindex difference says.
*	@param data File contents.
*	@param uiBase Offset the file will have in the merged buffer.
*	@param sequences Receives the relocated sequence records.
*	@return Empty string on success, otherwise why the file was rejected.
*/
std::string RelocateSeqFile(const std::vector<byte>& data, const size_t uiBase, const int numbones, std::vector<mstudioseqdesc_t>& sequences)
{
	if (data.size() < 8)
	{
		return "file is too small";
	}

	int numseq, seqindex;
	memcpy(&numseq, data.data(), sizeof(int));
	memcpy(&seqindex, data.data() + sizeof(int), sizeof(int));

	if (numseq <= 0 || seqindex < 8 || static_cast<size_t>(seqindex) + static_cast<size_t>(numseq) * sizeof(mstudioseqdesc_t) != data.size())
	{
		return "header (" + std::to_string(numseq) + " sequences at " + std::to_string(seqindex) + ") does not match the file size";
	}

	sequences.resize(static_cast<size_t>(numseq));
	memcpy(sequences.data(), data.data() + seqindex, sequences.size() * sizeof(mstudioseqdesc_t));

	const int64_t end = seqindex;
	int64_t pos = 8;

	for (auto& seq : sequences)
	{
		if (seq.numevents < 0 || seq.numpivots < 0)
		{
			return "invalid event or pivot count";
		}

		seq.eventindex = static_cast<int>(uiBase + pos);
		pos += static_cast<int64_t>(seq.numevents) * sizeof(mstudioevent_t);
		seq.pivotindex = static_cast<int>(uiBase + pos);
		pos += static_cast<int64_t>(seq.numpivots) * sizeof(mstudiopivot_t);

		if (pos > end)
		{
			return "events and pivots run past the sequence records";
		}
	}

	for (size_t i = 0; i < sequences.size(); ++i)
	{
		const int64_t animStart = pos;

		if (i + 1 < sequences.size())
		{
			pos += static_cast<int64_t>(sequences[i + 1].animindex) - sequences[i].animindex;
		}
		else
		{
			pos = end;
		}

		auto& seq = sequences[i];

		if (pos < animStart || pos > end || seq.numblends < 0 ||
			animStart + static_cast<int64_t>(seq.numblends) * numbones * StudioAnimStride(seq) * static_cast<int64_t>(sizeof(mstudioanim_t)) > pos)
		{
			return "animation " + std::to_string(i) + " lies outside the file";
		}

		//Everything ends up in the main file, so group 0 reads the animation relative to the header.
		seq.animindex = static_cast<int>(uiBase + animStart);
		seq.seqgroup = 0;
	}

	return {};
}

/**
*	A .seq file may hold animations made for fewer bones than the model has: v_emotion13.seq stores 75 bone headers per
*	sequence while v_emotion1.mdl has 77. Read with the model's count, the headers of the extra bones are the start of
*	the value data and point past the end of the buffer (a crash when such a sequence plays).
*	This checks every channel's run-length data for the model's bone count. When it does not fit, it finds the largest
*	bone count whose data fits inside each sequence's own block and rewrites the file with the model's count: the
*	headers of the extra bones get no data (offset 0, the bone keeps its default pose) and the other offsets are moved
*	by the inserted bytes. The game files were not checked for how hw.dll handles such a file.
*	@param data File contents; rewritten when the bone count is fixed.
*	@param numbones Bones of the model.
*	@param fileBones Receives the bone count the file was made for (numbones when it fits).
*	@return Empty string on success, otherwise why the file was rejected.
*/
std::string FitSeqFileBones(std::vector<byte>& data, const int numbones, int& fileBones)
{
	fileBones = numbones;

	if (data.size() < 8 || numbones <= 0)
	{
		return {};	//RelocateSeqFile reports it.
	}

	int numseq, seqindex;
	memcpy(&numseq, data.data(), sizeof(int));
	memcpy(&seqindex, data.data() + sizeof(int), sizeof(int));

	if (numseq <= 0 || seqindex < 8 || static_cast<size_t>(seqindex) + static_cast<size_t>(numseq) * sizeof(mstudioseqdesc_t) != data.size())
	{
		return {};	//RelocateSeqFile reports it.
	}

	std::vector<mstudioseqdesc_t> sequences(static_cast<size_t>(numseq));
	memcpy(sequences.data(), data.data() + seqindex, sequences.size() * sizeof(mstudioseqdesc_t));

	//Animation block of each sequence, laid out as in RelocateSeqFile.
	struct Block
	{
		int64_t start, end;
	};

	std::vector<Block> blocks(sequences.size());
	int64_t pos = 8;

	for (const auto& seq : sequences)
	{
		if (seq.numevents < 0 || seq.numpivots < 0 || seq.numblends < 0)
		{
			return {};	//RelocateSeqFile reports it.
		}

		pos += static_cast<int64_t>(seq.numevents) * sizeof(mstudioevent_t) + static_cast<int64_t>(seq.numpivots) * sizeof(mstudiopivot_t);
	}

	for (size_t i = 0; i < sequences.size(); ++i)
	{
		blocks[i].start = pos;
		pos = i + 1 < sequences.size() ? pos + (static_cast<int64_t>(sequences[i + 1].animindex) - sequences[i].animindex) : seqindex;
		blocks[i].end = pos;

		if (blocks[i].end < blocks[i].start || blocks[i].end > seqindex)
		{
			return {};	//RelocateSeqFile reports it.
		}
	}

	const auto ReadOffset = [&](const int64_t header, const bool bWide, const int channel) -> int64_t
	{
		if (bWide)
		{
			uint32_t offset;
			memcpy(&offset, data.data() + header + channel * sizeof(uint32_t), sizeof(offset));
			return offset;
		}

		uint16_t offset;
		memcpy(&offset, data.data() + header + channel * sizeof(uint16_t), sizeof(offset));
		return offset;
	};

	//True when every channel of every sequence, read with this bone count, stays inside its block.
	const auto Fits = [&](const int bones) -> bool
	{
		for (size_t i = 0; i < sequences.size(); ++i)
		{
			const auto& seq = sequences[i];
			const auto& block = blocks[i];
			const int stride = StudioAnimStride(seq);
			const bool bWide = stride != 1;
			const int64_t headerSize = static_cast<int64_t>(stride) * sizeof(mstudioanim_t);

			const int64_t valuesStart = block.start + static_cast<int64_t>(seq.numblends) * bones * headerSize;

			if (valuesStart > block.end)
			{
				return false;
			}

			for (int blend = 0; blend < seq.numblends; ++blend)
			{
				for (int bone = 0; bone < bones; ++bone)
				{
					const int64_t header = block.start + (static_cast<int64_t>(blend) * bones + bone) * headerSize;

					for (int channel = 0; channel < 6; ++channel)
					{
						const int64_t offset = ReadOffset(header, bWide, channel);

						if (offset == 0)
						{
							continue;
						}

						//Walk the runs (mstudioanimvalue_t: valid, total, then valid values) up to the last frame.
						int64_t p = header + offset;
						int frame = 0;

						while (true)
						{
							//The values follow all headers of the sequence.
							if (p < valuesStart || p + 2 > block.end)
							{
								return false;
							}

							const int valid = data[static_cast<size_t>(p)];
							const int total = data[static_cast<size_t>(p) + 1];

							if (total == 0 || p + 2 * (valid + 1) > block.end)
							{
								return false;
							}

							if (frame + total >= seq.numframes)
							{
								break;
							}

							frame += total;
							p += 2 * (valid + 1);
						}
					}
				}
			}
		}

		return true;
	};

	if (Fits(numbones))
	{
		return {};
	}

	int bones = numbones - 1;

	while (bones > 0 && !Fits(bones))
	{
		--bones;
	}

	if (bones <= 0)
	{
		return "the animation data does not fit the model's " + std::to_string(numbones) + " bones (nor fewer)";
	}

	fileBones = bones;

	//Rebuild: the bytes before the first block, then each block with numbones headers per blend, then the records.
	std::vector<byte> rebuilt(data.begin(), data.begin() + static_cast<ptrdiff_t>(blocks.front().start));
	std::vector<int> newAnimIndex(sequences.size());

	for (size_t i = 0; i < sequences.size(); ++i)
	{
		const auto& seq = sequences[i];
		const auto& block = blocks[i];
		const int stride = StudioAnimStride(seq);
		const bool bWide = stride != 1;
		const int64_t headerSize = static_cast<int64_t>(stride) * sizeof(mstudioanim_t);
		const int64_t oldHeaders = static_cast<int64_t>(seq.numblends) * bones * headerSize;
		const int64_t newHeaders = static_cast<int64_t>(seq.numblends) * numbones * headerSize;
		const int64_t newStart = static_cast<int64_t>(rebuilt.size());

		newAnimIndex[i] = static_cast<int>(sequences[i].animindex + (newStart - block.start));

		rebuilt.resize(static_cast<size_t>(newStart + newHeaders), 0);

		for (int blend = 0; blend < seq.numblends; ++blend)
		{
			for (int bone = 0; bone < bones; ++bone)
			{
				const int64_t oldHeader = block.start + (static_cast<int64_t>(blend) * bones + bone) * headerSize;
				const int64_t newHeader = newStart + (static_cast<int64_t>(blend) * numbones + bone) * headerSize;

				for (int channel = 0; channel < 6; ++channel)
				{
					const int64_t offset = ReadOffset(oldHeader, bWide, channel);
					int64_t newOffset = 0;

					if (offset != 0)
					{
						//The values follow all headers; they move with the end of the header area.
						const int64_t target = oldHeader + offset - (block.start + oldHeaders);
						newOffset = newStart + newHeaders + target - newHeader;
					}

					if (bWide)
					{
						const auto value = static_cast<uint32_t>(newOffset);
						memcpy(rebuilt.data() + newHeader + channel * sizeof(uint32_t), &value, sizeof(value));
					}
					else
					{
						if (newOffset > std::numeric_limits<uint16_t>::max())
						{
							return "the animation data is for " + std::to_string(bones) + " bones and does not fit 16 bit offsets with "
								+ std::to_string(numbones);
						}

						const auto value = static_cast<uint16_t>(newOffset);
						memcpy(rebuilt.data() + newHeader + channel * sizeof(uint16_t), &value, sizeof(value));
					}
				}
			}
		}

		rebuilt.insert(rebuilt.end(), data.begin() + static_cast<ptrdiff_t>(block.start + oldHeaders), data.begin() + static_cast<ptrdiff_t>(block.end));
	}

	//RelocateSeqFile sizes each block by the animindex difference of the next record; keep them in step.
	for (size_t i = 0; i < sequences.size(); ++i)
	{
		sequences[i].animindex = newAnimIndex[i];
	}

	const int newSeqIndex = static_cast<int>(rebuilt.size());
	rebuilt.resize(rebuilt.size() + sequences.size() * sizeof(mstudioseqdesc_t));
	memcpy(rebuilt.data() + newSeqIndex, sequences.data(), sequences.size() * sizeof(mstudioseqdesc_t));
	memcpy(rebuilt.data() + sizeof(int), &newSeqIndex, sizeof(int));

	data = std::move(rebuilt);

	return {};
}

/**
*	CSO keeps the animations of player models in extra files next to the model: "<model>1.seq", "<model>2.seq", ...
*	hw.dll's Mod_LoadModel (0x180936AD0) opens them in order until one is missing and merges them into the header.
*	The merged buffer here is: the whole model file, then the data of each .seq file, then every sequence record.
*/
void MergeSeqFiles(studio_ptr<studiohdr_t>& header, const std::filesystem::path& baseFileName)
{
	struct SeqFile
	{
		std::vector<byte> data;
		size_t uiOffset = 0;	//!< Offset in the merged buffer.
		std::vector<mstudioseqdesc_t> sequences;
	};

	std::vector<SeqFile> files;

	const auto Align4 = [](const size_t value) { return (value + 3) & ~static_cast<size_t>(3); };

	const size_t uiOriginalLength = static_cast<size_t>(header->length);
	size_t uiLength = uiOriginalLength;
	size_t uiNewSequences = 0;

	for (int i = 1; i <= 256; ++i)
	{
		auto fileName = baseFileName;
		fileName += std::to_string(i) + ".seq";

		SeqFile file;

		if (!ReadWholeFile(fileName, file.data))
		{
			break;
		}

		//Each file starts 4 byte aligned so its events and pivots are too (version 2026 validation requires it).
		file.uiOffset = Align4(uiLength);

		int fileBones = header->numbones;
		auto error = FitSeqFileBones(file.data, header->numbones, fileBones);

		if (error.empty() && fileBones != header->numbones)
		{
			Warning("%s: the animations are for %d bones, the model has %d; the other bones keep their default pose\n",
				fileName.u8string().c_str(), fileBones, header->numbones);
		}

		if (error.empty())
		{
			error = RelocateSeqFile(file.data, file.uiOffset, header->numbones, file.sequences);
		}

		if (!error.empty())
		{
			Warning("%s: %s; this and later .seq files are not loaded\n", fileName.u8string().c_str(), error.c_str());
			break;
		}

		//Only the data before the records is kept; the records are written together at the end.
		int seqindex;
		memcpy(&seqindex, file.data.data() + sizeof(int), sizeof(int));
		file.data.resize(static_cast<size_t>(seqindex));

		uiLength = file.uiOffset + file.data.size();
		uiNewSequences += file.sequences.size();
		files.emplace_back(std::move(file));
	}

	if (files.empty())
	{
		return;
	}

	const size_t uiOldSequences = static_cast<size_t>(header->numseq);
	const size_t uiSeqIndex = Align4(uiLength);
	const size_t uiTotal = uiSeqIndex + (uiOldSequences + uiNewSequences) * sizeof(mstudioseqdesc_t);

	if (uiTotal > static_cast<size_t>(std::numeric_limits<int>::max()))
	{
		Warning("%s: the .seq files make the model too large; they are not loaded\n", baseFileName.u8string().c_str());
		return;
	}

	auto buffer = std::make_unique<byte[]>(uiTotal);
	memset(buffer.get(), 0, uiTotal);
	memcpy(buffer.get(), header->GetData(), uiOriginalLength);

	for (const auto& file : files)
	{
		memcpy(buffer.get() + file.uiOffset, file.data.data(), file.data.size());
	}

	auto pSequences = reinterpret_cast<mstudioseqdesc_t*>(buffer.get() + uiSeqIndex);

	memcpy(pSequences, header->GetData() + header->seqindex, uiOldSequences * sizeof(mstudioseqdesc_t));
	pSequences += uiOldSequences;

	for (const auto& file : files)
	{
		memcpy(pSequences, file.sequences.data(), file.sequences.size() * sizeof(mstudioseqdesc_t));
		pSequences += file.sequences.size();
	}

	auto pNewHeader = reinterpret_cast<studiohdr_t*>(buffer.release());

	pNewHeader->numseq = static_cast<int>(uiOldSequences + uiNewSequences);
	pNewHeader->seqindex = static_cast<int>(uiSeqIndex);
	pNewHeader->length = static_cast<int>(uiTotal);

	header.reset(pNewHeader);

	Message("%s: merged %zu sequence(s) from %zu .seq file(s) (%zu -> %d sequences)\n",
		baseFileName.u8string().c_str(), uiNewSequences, files.size(), uiOldSequences, pNewHeader->numseq);
}
}

std::unique_ptr<CStudioModel> LoadStudioModel(const char* const pszFilename)
{
	const std::filesystem::path fileName{std::filesystem::u8path(pszFilename)};

	std::filesystem::path baseFileName{fileName};

	baseFileName.replace_extension();

	const auto bIsDol = fileName.extension() == ".dol";

	//Load the model
	auto mainHeader = LoadStudioHeader<studiohdr_t>(pszFilename, false);

	if (mainHeader->name[0] == '\0')
	{
		//Only the main hader sets the name, so this must be something else (probably texture header, but could be anything)
		auto message = std::string{"The file \""} + pszFilename + "\" is not a studio model main header file";

		if (!baseFileName.empty() && std::toupper(baseFileName.u8string().back()) == 'T')
		{
			message += " (it is probably a texture file)";
		}

		throw StudioModelIsNotMainHeader(message);
	}

	//CSO player models keep most of their sequences in "<model>N.seq" files. hw.dll merges them before the version
	//specific loading, so version 2026 files use the same records (merged before the version 2026 parse below).
	if ((mainHeader->version == STUDIO_VERSION || mainHeader->version == STUDIO_VERSION_V2026) && !bIsDol)
	{
		MergeSeqFiles(mainHeader, baseFileName);
	}

	//Version 2026 models keep their original data. The v2026 specific parts are parsed here, and version 10 style records
	//describing them are appended to the buffer so the rest of the program can list and count them. See StudioV2026.h.
	std::unique_ptr<v2026::StudioModelData> v2026Data;

	if (mainHeader->version == STUDIO_VERSION_V2026)
	{
		try
		{
			v2026Data = v2026::Parse(mainHeader->GetData(), mainHeader->length);

			size_t shadowSize = 0;

			auto shadowBuffer = v2026::BuildShadowBuffer(mainHeader->GetData(), mainHeader->length, *v2026Data, shadowSize);

			mainHeader.reset(reinterpret_cast<studiohdr_t*>(shadowBuffer.release()));
		}
		catch (const v2026::StudioModelV2026Error& e)
		{
			throw StudioModelInvalidFormat(std::string{"File \""} + pszFilename + "\": " + e.what());
		}

		for (const auto& warning : v2026Data->warnings)
		{
			Warning("%s: %s\n", pszFilename, warning.c_str());
		}
	}

	studio_ptr<studiohdr_t> textureHeader;

	// preload textures
	if (mainHeader->numtextures == 0 && !v2026Data)
	{
		const auto extension = bIsDol ? "T.dol" : "T.mdl";

		auto texturename = baseFileName;

		texturename += extension;

		textureHeader = LoadStudioHeader<studiohdr_t>(texturename.u8string().c_str(), true);
	}

	std::vector<studio_ptr<studioseqhdr_t>> sequenceHeaders;

	// preload animations
	if (mainHeader->numseqgroups > 1)
	{
		sequenceHeaders.reserve(mainHeader->numseqgroups - 1);

		std::stringstream seqgroupname;

		for (int i = 1; i < mainHeader->numseqgroups; ++i)
		{
			seqgroupname.str({});

			const auto suffix = bIsDol ? ".dol" : ".mdl";

			seqgroupname << baseFileName.u8string() <<
				std::setfill('0') << std::setw(2) << i <<
				std::setw(0) << suffix;

			sequenceHeaders.emplace_back(LoadStudioHeader<studioseqhdr_t>(seqgroupname.str().c_str(), true));
		}
	}

	std::vector<GLuint> textures;

	if (v2026Data)
	{
		UploadV2026Textures(*v2026Data, *mainHeader, textures, r_filtertextures.GetBool(), r_powerof2textures.GetBool());
	}
	else
	{
		UploadTextures(textureHeader ? *textureHeader : *mainHeader, textures, r_filtertextures.GetBool(), r_powerof2textures.GetBool(), bIsDol);
	}

	return std::make_unique<CStudioModel>(pszFilename, std::move(mainHeader), std::move(textureHeader),
		std::move(sequenceHeaders), std::move(textures), std::move(v2026Data));
}

void SaveStudioModel(const char* const pszFilename, CStudioModel& model, bool correctSequenceGroupFileNames)
{
	if (!pszFilename)
	{
		throw StudioModelException("Null filename provided");
	}

	if (!(*pszFilename))
	{
		throw StudioModelException("Empty filename provided");
	}

	studiohdr_t* const pStudioHdr = model.GetStudioHeader();

	if (correctSequenceGroupFileNames)
	{
		std::filesystem::path baseFileName{pszFilename};

		//Find the "models" directory to determine what the relative path is
		auto relativeTo = baseFileName;

		auto foundRelative = false;

		//This will loop forever unless we test to see if relativeTo is the root path
		while (!relativeTo.empty() && relativeTo != relativeTo.root_path())
		{
			relativeTo = relativeTo.parent_path();

			if (relativeTo.stem() == "models")
			{
				relativeTo = relativeTo.parent_path();
				foundRelative = true;
				break;
			}
		}

		if (!foundRelative)
		{
			throw StudioModelException("Could not find base directory \"models\" in model filename; needed to correct sequence group filenames");
		}

		std::error_code e;

		baseFileName = std::filesystem::relative(baseFileName, relativeTo, e);

		if (e)
		{
			throw StudioModelException("Could not determine base filename for model to correct sequence group filenames");
		}

		baseFileName.replace_extension();

		const auto baseFileNameString = baseFileName.u8string();

		std::stringstream seqgroupname;

		//Group 0 is the main file and is never used to load files, and also doesn't have a filename set in the seqgroup structure
		for (int i = 1; i < pStudioHdr->numseqgroups; i++)
		{
			seqgroupname.str({});

			seqgroupname << baseFileNameString <<
				std::setfill('0') << std::setw(2) << i <<
				std::setw(0) << ".mdl";

			const auto groupNameString = seqgroupname.str();

			auto seqGroup = pStudioHdr->GetSequenceGroup(i);

			if (groupNameString.length() >= sizeof(seqGroup->name))
			{
				throw StudioModelException("Sequence group filename is too long");
			}

			strncpy(seqGroup->name, groupNameString.c_str(), groupNameString.length());

			seqGroup->name[sizeof(seqGroup->name) - 1] = '\0';
		}
	}

	//Version 2026 models are rebuilt from the original file. Do it before anything is written so a failure leaves no partial file.
	std::vector<byte> v2026File;

	if (model.IsV2026())
	{
		try
		{
			v2026File = v2026::BuildSaveBuffer(pStudioHdr->GetData(), pStudioHdr->length, *model.GetV2026Data());
		}
		catch (const v2026::StudioModelV2026Error& e)
		{
			throw StudioModelException(std::string{"Could not save version 2026 model: "} + e.what());
		}
	}

	FILE* pFile = utf8_fopen(pszFilename, "wb");

	if (!pFile)
	{
		throw StudioModelException("Could not open main file for writing");
	}

	const byte* const pMainData = model.IsV2026() ? v2026File.data() : reinterpret_cast<const byte*>(pStudioHdr);
	const size_t mainSize = model.IsV2026() ? v2026File.size() : static_cast<size_t>(pStudioHdr->length);

	bool bSuccess = fwrite(pMainData, sizeof(byte), mainSize, pFile) == mainSize;

	fclose(pFile);

	if (!bSuccess)
	{
		throw StudioModelException("Error while writing to main file");
	}

	const std::filesystem::path fileName{std::filesystem::u8path(pszFilename)};

	auto baseFileName{fileName};

	baseFileName.replace_extension();

	// write texture model
	if (model.HasSeparateTextureHeader())
	{
		const studiohdr_t* const pTextureHdr = model.GetTextureHeader();

		auto texturename = baseFileName;

		texturename += "T.mdl";

		pFile = utf8_fopen(texturename.u8string().c_str(), "wb");

		if (!pFile)
		{
			throw StudioModelException("Could not open texture file for writing");
		}

		bSuccess = fwrite(pTextureHdr, sizeof(byte), pTextureHdr->length, pFile) == pTextureHdr->length;
		fclose(pFile);

		if (!bSuccess)
		{
			throw StudioModelException("Error while writing to texture file");
		}
	}

	// write seq groups
	if (pStudioHdr->numseqgroups > 1)
	{
		std::stringstream seqgroupname;

		for (int i = 1; i < pStudioHdr->numseqgroups; i++)
		{
			seqgroupname.str({});

			seqgroupname << baseFileName.u8string() <<
				std::setfill('0') << std::setw(2) << i <<
				std::setw(0) << ".mdl";

			pFile = utf8_fopen(seqgroupname.str().c_str(), "wb");

			if (!pFile)
			{
				throw StudioModelException("Could not open sequence file for writing");
			}

			const auto pAnimHdr = model.GetSeqGroupHeader(i - 1);

			bSuccess = fwrite(pAnimHdr, sizeof(byte), pAnimHdr->length, pFile) == pAnimHdr->length;
			fclose(pFile);

			if (!bSuccess)
			{
				throw StudioModelException("Error while writing to sequence file");
			}
		}
	}
}

void ScaleMeshes(CStudioModel* pStudioModel, const float flScale)
{
	assert(pStudioModel);

	auto pStudioHdr = pStudioModel->GetStudioHeader();

	int iBodygroup = 0;

	// scale verts
	if (pStudioModel->IsV2026())
	{
		//The version 10 style model records don't point to vertex data. Vertices are scaled in bone space like for version 10.
		pStudioModel->GetV2026Data()->ScaleMeshes(flScale);
	}
	else
	for (int i = 0; i < pStudioHdr->numbodyparts; i++)
	{
		mstudiobodyparts_t* pbodypart = pStudioHdr->GetBodypart(i);
		for (int j = 0; j < pbodypart->nummodels; j++)
		{
			pStudioModel->CalculateBodygroup(i, j, iBodygroup);

			int bodypart = i;

			if (bodypart > pStudioHdr->numbodyparts)
			{
				// Message( "studiomdl::ScaleMeshes: no such bodypart %d\n", bodypart );
				bodypart = 0;
			}

			mstudiomodel_t* pModel = pStudioModel->GetModelByBodyPart(iBodygroup, bodypart);

			glm::vec3* pstudioverts = (glm::vec3*)((byte*) pStudioHdr + pModel->vertindex);

			for (int k = 0; k < pModel->numverts; k++)
			{
				pstudioverts[k] *= flScale;
			}
		}
	}

	// scale complex hitboxes
	mstudiobbox_t* pbboxes = pStudioHdr->GetHitBoxes();

	for (int i = 0; i < pStudioHdr->numhitboxes; i++)
	{
		pbboxes[i].bbmin *= flScale;
		pbboxes[i].bbmax *= flScale;
	}

	// scale bounding boxes
	mstudioseqdesc_t* pseqdesc = pStudioHdr->GetSequences();

	for (int i = 0; i < pStudioHdr->numseq; i++)
	{
		pseqdesc[i].bbmin *= flScale;
		pseqdesc[i].bbmax *= flScale;
	}

	// maybe scale exeposition, pivots, attachments
}

void ScaleBones(CStudioModel* pStudioModel, const float flScale)
{
	assert(pStudioModel);

	const auto pStudioHdr = pStudioModel->GetStudioHeader();

	mstudiobone_t* const pbones = pStudioHdr->GetBones();

	for (int i = 0; i < pStudioHdr->numbones; i++)
	{
		for (int j = 0; j < 3; j++)
		{
			pbones[i].value[j] *= flScale;
			pbones[i].scale[j] *= flScale;
		}
	}
}

const char* ControlToString(const int iControl)
{
	switch (iControl)
	{
	case STUDIO_X:		return "X";
	case STUDIO_Y:		return "Y";
	case STUDIO_Z:		return "Z";
	case STUDIO_XR:		return "XR";
	case STUDIO_YR:		return "YR";
	case STUDIO_ZR:		return "ZR";
	case STUDIO_LX:		return "LX";
	case STUDIO_LY:		return "LY";
	case STUDIO_LZ:		return "LZ";
	case STUDIO_AX:		return "AX";
	case STUDIO_AY:		return "AY";
	case STUDIO_AZ:		return "AZ";
	case STUDIO_AXR:	return "AXR";
	case STUDIO_AYR:	return "AYR";
	case STUDIO_AZR:	return "AZR";

	default:			return nullptr;
	}
}

const char* ControlToStringDescription(const int iControl)
{
	switch (iControl)
	{
	case STUDIO_X:		return "Sequence motiontype flag: Zeroes out movement in the X axis\nBone controller type flag: Sets X offset";
	case STUDIO_Y:		return "Sequence motiontype flag: Zeroes out movement in the Y axis\nBone controller type flag: Sets Y offset";
	case STUDIO_Z:		return "Sequence motiontype flag: Zeroes out movement in the Z axis\nBone controller type flag: Sets Z offset";
	case STUDIO_XR:		return "Bone controller type flag: Sets X rotation\nSequence blendtype: Controls blending range clamping in the X axis";
	case STUDIO_YR:		return "Bone controller type flag: Sets Y rotation\nSequence blendtype: Controls blending range clamping in the Y axis";
	case STUDIO_ZR:		return "Bone controller type flag: Sets Z rotation\nSequence blendtype: Controls blending range clamping in the Z axis";
	case STUDIO_LX:		return "StudioMdl Compiler flag: Sets the sequence's last frame's X axis position to the first frame's position";
	case STUDIO_LY:		return "StudioMdl Compiler flag: Sets the sequence's last frame's Y axis position to the first frame's position";
	case STUDIO_LZ:		return "StudioMdl Compiler flag: Sets the sequence's last frame's Z axis position to the first frame's position";
	case STUDIO_AX:		return "StudioMdl Compiler flag: Extract relative movement distance between the first and current frame in the X axis (Unused)";
	case STUDIO_AY:		return "StudioMdl Compiler flag: Extract relative movement distance between the first and current frame in the Y axis (Unused)";
	case STUDIO_AZ:		return "StudioMdl Compiler flag: Extract relative movement distance between the first and current frame in the Z axis (Unused)";
	case STUDIO_AXR:	return "StudioMdl Compiler flag: Extract relative rotation distance between the first and current frame around the X axis (Unused)";
	case STUDIO_AYR:	return "StudioMdl Compiler flag: Extract relative rotation distance between the first and current frame around the Y axis (Unused)";
	case STUDIO_AZR:	return "StudioMdl Compiler flag: Extract relative rotation distance between the first and current frame around the Z axis (Unused)";

	default:			return nullptr;
	}
}

int StringToControl(const char* const pszString)
{
	assert(pszString);

	if (strcasecmp(pszString, "X") == 0) return STUDIO_X;
	if (strcasecmp(pszString, "Y") == 0) return STUDIO_Y;
	if (strcasecmp(pszString, "Z") == 0) return STUDIO_Z;
	if (strcasecmp(pszString, "XR") == 0) return STUDIO_XR;
	if (strcasecmp(pszString, "YR") == 0) return STUDIO_YR;
	if (strcasecmp(pszString, "ZR") == 0) return STUDIO_ZR;
	if (strcasecmp(pszString, "LX") == 0) return STUDIO_LX;
	if (strcasecmp(pszString, "LY") == 0) return STUDIO_LY;
	if (strcasecmp(pszString, "LZ") == 0) return STUDIO_LZ;
	if (strcasecmp(pszString, "AX") == 0) return STUDIO_AX;
	if (strcasecmp(pszString, "AY") == 0) return STUDIO_AY;
	if (strcasecmp(pszString, "AZ") == 0) return STUDIO_AZ;
	if (strcasecmp(pszString, "AXR") == 0) return STUDIO_AXR;
	if (strcasecmp(pszString, "AYR") == 0) return STUDIO_AYR;
	if (strcasecmp(pszString, "AZR") == 0) return STUDIO_AZR;

	return -1;
}
}