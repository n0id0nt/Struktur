#include "MipChain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace Struktur::Resource
{
static constexpr int CHANNELS = 4;

static int LevelSize(int size, int level)
{
	return std::max(1, size >> level);
}

// Halves `source`: each pixel is the average of the block of source pixels it covers.
static void Downsample(const std::vector<uint8_t>& source, int sourceWidth, int sourceHeight,
                       std::vector<uint8_t>& target, int width, int height)
{
	target.resize(static_cast<size_t>(width) * height * CHANNELS);
	for (int y = 0; y < height; ++y)
	{
		const int top    = y * sourceHeight / height;
		const int bottom = std::max(top + 1, (y + 1) * sourceHeight / height);
		for (int x = 0; x < width; ++x)
		{
			const int left       = x * sourceWidth / width;
			const int right      = std::max(left + 1, (x + 1) * sourceWidth / width);
			uint32_t weighted[3] = {0, 0, 0};
			uint32_t plain[3]    = {0, 0, 0};
			uint32_t alpha       = 0;
			for (int row = top; row < bottom; ++row)
			{
				for (int column = left; column < right; ++column)
				{
					const uint8_t* pixel = &source[(static_cast<size_t>(row) * sourceWidth + column) * CHANNELS];
					for (int channel = 0; channel < 3; ++channel)
					{
						weighted[channel] += pixel[channel] * pixel[3];
						plain[channel] += pixel[channel];
					}
					alpha += pixel[3];
				}
			}
			const uint32_t count = static_cast<uint32_t>((bottom - top) * (right - left));
			uint8_t* pixel       = &target[(static_cast<size_t>(y) * width + x) * CHANNELS];
			for (int channel = 0; channel < 3; ++channel)
			{
				pixel[channel] = static_cast<uint8_t>(alpha > 0 ? (weighted[channel] + alpha / 2) / alpha
				                                                : (plain[channel] + count / 2) / count);
			}
			pixel[3] = static_cast<uint8_t>((alpha + count / 2) / count);
		}
	}
}

static size_t CountPassing(const uint8_t* pixels, size_t pixelCount, int threshold)
{
	size_t passing = 0;
	for (size_t index = 0; index < pixelCount; ++index)
	{
		passing += pixels[index * CHANNELS + 3] >= threshold ? 1 : 0;
	}
	return passing;
}

// Rescales the alpha of `pixelCount` pixels so that the share reaching `threshold` is as near `coverage` as it can be.
static void KeepCoverage(uint8_t* pixels, size_t pixelCount, int threshold, double coverage)
{
	std::array<size_t, 256> histogram{};
	for (size_t index = 0; index < pixelCount; ++index)
	{
		++histogram[pixels[index * CHANNELS + 3]];
	}
	// The alpha that should become the threshold: the one with the wanted number of pixels at or above it.
	const double wanted = coverage * static_cast<double>(pixelCount);
	double best         = wanted;  // letting nothing pass
	int pivot           = 0;
	size_t passing      = 0;
	for (int value = 255; value > 0; --value)
	{
		passing += histogram[value];
		const double miss = std::abs(static_cast<double>(passing) - wanted);
		// A tie with letting nothing pass goes to showing something; any other keeps the alpha unchanged if it can.
		if (passing > 0 && (miss < best || (miss == best && (pivot == 0 || value == threshold))))
		{
			best  = miss;
			pivot = value;
		}
	}
	if (pivot == 0)
	{
		return;
	}
	for (size_t index = 0; index < pixelCount; ++index)
	{
		uint8_t& alpha = pixels[index * CHANNELS + 3];
		alpha          = static_cast<uint8_t>(std::min(255, alpha * threshold / pivot));
	}
}

int MipLevelCount(int width, int height)
{
	int levels = 1;
	for (int size = std::max(width, height); size > 1; size >>= 1)
	{
		++levels;
	}
	return levels;
}

size_t MipChainBytes(int width, int height)
{
	size_t bytes     = 0;
	const int levels = MipLevelCount(width, height);
	for (int level = 0; level < levels; ++level)
	{
		bytes += static_cast<size_t>(LevelSize(width, level)) * LevelSize(height, level) * CHANNELS;
	}
	return bytes;
}

std::vector<uint8_t> BuildMipChain(const uint8_t* pixels, int width, int height, float alphaCutoff)
{
	const size_t baseCount = static_cast<size_t>(width) * height;
	const int threshold    = std::clamp(static_cast<int>(std::ceil(alphaCutoff * 255.0f)), 0, 255);
	const double coverage =
	    threshold > 0 ? static_cast<double>(CountPassing(pixels, baseCount, threshold)) / static_cast<double>(baseCount)
	                  : 0.0;
	std::vector<uint8_t> chain(MipChainBytes(width, height));
	std::memcpy(chain.data(), pixels, baseCount * CHANNELS);
	std::vector<uint8_t> above(pixels, pixels + baseCount * CHANNELS);
	std::vector<uint8_t> below;
	size_t offset    = baseCount * CHANNELS;
	const int levels = MipLevelCount(width, height);
	for (int level = 1; level < levels; ++level)
	{
		const int levelWidth  = LevelSize(width, level);
		const int levelHeight = LevelSize(height, level);
		Downsample(above, LevelSize(width, level - 1), LevelSize(height, level - 1), below, levelWidth, levelHeight);
		std::memcpy(chain.data() + offset, below.data(), below.size());
		if (threshold > 0)
		{
			// Only the copy in the chain: the next level averages the alpha as it was.
			KeepCoverage(chain.data() + offset, static_cast<size_t>(levelWidth) * levelHeight, threshold, coverage);
		}
		offset += below.size();
		above.swap(below);
	}
	return chain;
}
}  // namespace Struktur::Resource
