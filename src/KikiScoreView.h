// license:GPLv3+
#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

namespace Kiki {

// Nixie and ScoreView require an exact aspect ratio. Keep the guest and
// table-authored crops at native resolution and pad only the main RGB source.
class ScoreViewBuffer {
public:
	struct Dimensions { uint32_t width, height; };

	static constexpr Dimensions Size(uint32_t width, uint32_t height)
	{
		return width == 1360 && height == 768 ? Dimensions{1376, 774} : Dimensions{width, height};
	}

	// Called under the runtime frame lock. Multiple consumers of the same
	// frame share one copy, and the next update leaves the prior pixels alive.
	const uint8_t* Pixels(unsigned id, uint32_t width, uint32_t height, const std::vector<uint8_t>& rgb)
	{
		const auto size = Size(width, height);
		if (size.width == width)
			return rgb.data();
		if (m_id == id && !m_frames[m_index].empty())
			return m_frames[m_index].data();

		m_index ^= 1;
		auto& pixels = m_frames[m_index];
		pixels.resize(size.width * size.height * 3);
		const size_t stride = size.width * 3;
		const size_t rowBytes = width * 3;
		const size_t offset = (size.height - height) / 2 * stride + (stride - rowBytes) / 2;
		if (rgb.size() == rowBytes * height) {
			for (size_t y = 0; y < height; ++y)
				std::memcpy(pixels.data() + offset + y * stride, rgb.data() + y * rowBytes, rowBytes);
		} else {
			std::memset(pixels.data(), 0, pixels.size());
		}
		m_id = id;
		return pixels.data();
	}

private:
	std::vector<uint8_t> m_frames[2];
	unsigned m_index = 0;
	unsigned m_id = 0;
};

} // namespace Kiki
