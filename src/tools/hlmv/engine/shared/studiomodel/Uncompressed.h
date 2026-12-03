#ifndef GAME_STUDIOMODEL_UNCOMPRESSED_H
#define GAME_STUDIOMODEL_UNCOMPRESSED_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace studiomdl
{
	namespace uncompressed
	{
		/**
		*	@brief Number of bytes needed for a width x height RGBA8 level (4 bytes per pixel).
		*/
		inline size_t LevelSize(const int width, const int height)
		{
			if (width <= 0 || height <= 0)
			{
				return 0;
			}

			return static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
		}

		/**
		*	@brief Number of bytes needed for the first @p levels levels of an RGBA8 mip chain.
		*/
		size_t ChainSize(int width, int height, int levels);

		/**
		*	@brief Copies/validates the top level of an uncompressed RGBA8 image into outRGBA (width * height * 4 bytes).
		*	@return 0 on success, or -1 if the arguments or buffer size are invalid.
		*/
		int DecodeImage(const uint8_t* data, size_t size, int width, int height, std::vector<uint8_t>& outRGBA);

		/**
		*	@brief Returns a copy of one RGBA8 mip level (width * height * 4 bytes).
		*/
		std::vector<uint8_t> EncodeLevel(const uint8_t* rgba, int width, int height);

		/**
		*	@brief Box filters an RGBA8 image to half size (rounded down, minimum 1).
		*/
		std::vector<uint8_t> Downsample(const uint8_t* rgba, int width, int height, int& outWidth, int& outHeight);

		/**
		*	@brief Builds an RGBA8 mip chain of @p mipLevels levels, each box filtered from the previous one. Top level first.
		*/
		std::vector<uint8_t> EncodeMipChain(const uint8_t* rgba, int width, int height, int mipLevels);
	}
}

#endif //GAME_STUDIOMODEL_UNCOMPRESSED_H