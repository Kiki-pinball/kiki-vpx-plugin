#pragma once

#include <cstddef>
#include <cstdint>

namespace Kiki {

// Conceal only the discontinuity at a missing period, never repeat old audio.
// The short fade has no lookahead and adds no buffering latency.
class AudioContinuity {
public:
	void Reset() { m_gain = 0; m_last[0] = m_last[1] = 0; }
	void Fill(int16_t* samples, size_t have, size_t want, unsigned channels)
	{
		if (!channels || channels > 2 || have > want) return;
		for (size_t frame = 0; frame < want; ++frame) {
			if (frame < have) {
				if (m_gain < FadeFrames) ++m_gain;
				for (unsigned c = 0; c < channels; ++c) {
					m_last[c] = samples[frame * channels + c];
					samples[frame * channels + c] = int16_t(int32_t(m_last[c]) * m_gain / FadeFrames);
				}
			} else {
				if (m_gain) --m_gain;
				for (unsigned c = 0; c < channels; ++c)
					samples[frame * channels + c] = int16_t(int32_t(m_last[c]) * m_gain / FadeFrames);
			}
		}
	}
private:
	static constexpr unsigned FadeFrames = 32;
	unsigned m_gain = 0;
	int16_t m_last[2] = {};
};

} // namespace Kiki
