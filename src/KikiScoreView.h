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

	// A producer can pack directly into the visible area. Only the producer
	// touches this buffer and its zero-initialized border, outside the lock.
	struct Surface { uint8_t* pixels; size_t stride; };
	Surface Prepare(uint32_t width, uint32_t height)
	{
		const auto size = Size(width, height);
		if (size.width == width) {
			m_write.clear();
			return {};
		}
		const size_t stride = size.width * 3;
		const size_t offset = (size.height - height) / 2 * stride + (size.width - width) / 2 * 3;
		m_write.resize(stride * size.height);
		return {m_write.data() + offset, stride};
	}

	void Prepare(uint32_t width, uint32_t height, const std::vector<uint8_t>& rgb)
	{
		const auto dst = Prepare(width, height);
		if (!dst.pixels) return;
		const size_t rowBytes = width * 3;
		if (rgb.size() != rowBytes * height) {
			std::memset(m_write.data(), 0, m_write.size());
			return;
		}
		for (size_t y = 0; y < height; ++y)
			std::memcpy(dst.pixels + y * dst.stride, rgb.data() + y * rowBytes, rowBytes);
	}

	// Publish and Pixels share the frame lock. Do not recycle the displayed
	// buffer until the consumer actually asks for a newer frame.
	void Publish()
	{
		m_padded = m_fresh = !m_write.empty();
		if (m_padded) m_write.swap(m_latest);
	}

	const uint8_t* Pixels(const std::vector<uint8_t>& rgb)
	{
		if (!m_padded) return rgb.data();
		if (m_fresh) {
			m_latest.swap(m_shown);
			m_fresh = false;
		}
		return m_shown.data();
	}

private:
	std::vector<uint8_t> m_write, m_latest, m_shown;
	bool m_padded = false, m_fresh = false;
};

} // namespace Kiki
