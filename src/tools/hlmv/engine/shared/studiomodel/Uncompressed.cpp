#include <algorithm>
#include <cstring>

#include "Uncompressed.h"

namespace studiomdl
{
	namespace uncompressed
	{
		size_t ChainSize(const int width, const int height, const int levels)
		{
			if (width <= 0 || height <= 0 || levels <= 0)
			{
				return 0;
			}

			size_t total = 0;

			for (int i = 0; i < levels; ++i)
			{
				const int w = std::max(1, width >> i);
				const int h = std::max(1, height >> i);
				total += LevelSize(w, h);
			}

			return total;
		}

		int DecodeImage(const uint8_t* data, const size_t size, const int width, const int height, std::vector<uint8_t>& outRGBA)
		{
			const size_t expectedSize = LevelSize(width, height);

			if (!data || width <= 0 || height <= 0 || expectedSize == 0 || size < expectedSize)
			{
				return -1;
			}

			outRGBA.assign(data, data + expectedSize);
			return 0;
		}

		std::vector<uint8_t> EncodeLevel(const uint8_t* rgba, const int width, const int height)
		{
			const size_t bytes = LevelSize(width, height);

			if (!rgba || bytes == 0)
			{
				return {};
			}

			return std::vector<uint8_t>(rgba, rgba + bytes);
		}

		std::vector<uint8_t> Downsample(const uint8_t* rgba, const int width, const int height, int& outWidth, int& outHeight)
		{
			if (!rgba || width <= 0 || height <= 0)
			{
				outWidth = 0;
				outHeight = 0;
				return {};
			}

			outWidth = std::max(1, width / 2);
			outHeight = std::max(1, height / 2);

			std::vector<uint8_t> out(static_cast<size_t>(outWidth) * outHeight * 4);

			for (int y = 0; y < outHeight; ++y)
			{
				const int y0 = std::min(height - 1, y * 2);
				const int y1 = std::min(height - 1, y * 2 + 1);

				for (int x = 0; x < outWidth; ++x)
				{
					const int x0 = std::min(width - 1, x * 2);
					const int x1 = std::min(width - 1, x * 2 + 1);

					for (int c = 0; c < 4; ++c)
					{
						const int sum =
							rgba[(static_cast<size_t>(y0) * width + x0) * 4 + c] +
							rgba[(static_cast<size_t>(y0) * width + x1) * 4 + c] +
							rgba[(static_cast<size_t>(y1) * width + x0) * 4 + c] +
							rgba[(static_cast<size_t>(y1) * width + x1) * 4 + c];

						out[(static_cast<size_t>(y) * outWidth + x) * 4 + c] = static_cast<uint8_t>((sum + 2) / 4);
					}
				}
			}

			return out;
		}

		std::vector<uint8_t> EncodeMipChain(const uint8_t* rgba, const int width, const int height, const int mipLevels)
		{
			if (!rgba || width <= 0 || height <= 0 || mipLevels <= 0)
			{
				return {};
			}

			std::vector<uint8_t> result;
			result.reserve(ChainSize(width, height, mipLevels));

			std::vector<uint8_t> current(rgba, rgba + LevelSize(width, height));
			int w = width;
			int h = height;

			for (int level = 0; level < mipLevels; ++level)
			{
				const auto encoded = EncodeLevel(current.data(), w, h);
				result.insert(result.end(), encoded.begin(), encoded.end());

				if (level + 1 < mipLevels)
				{
					int nextWidth = 0;
					int nextHeight = 0;
					current = Downsample(current.data(), w, h, nextWidth, nextHeight);
					w = nextWidth;
					h = nextHeight;
				}
			}

			return result;
		}
	}
}