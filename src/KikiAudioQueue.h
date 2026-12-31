// license:GPLv3+
#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace Kiki {

struct AudioChunk {
	std::vector<uint8_t> samples;
	unsigned int sampleRate;
	unsigned int channels;
	uint64_t generation;
	bool floatSamples = false;
	bool realtime = false;
};

// A stalled VPX thread must not accumulate one callback per PCM block.
// The producer merges adjacent blocks. The main thread takes ownership
// before calling the message bus, which may re-enter the plugin.
class AudioQueue {
public:
	using Clock = std::chrono::steady_clock;
	static constexpr auto MaxAge = std::chrono::milliseconds(100);

	bool Push(std::unique_ptr<AudioChunk> chunk, Clock::time_point now = Clock::now())
	{
		std::lock_guard lock(m_mutex);
		const bool schedule = !m_pending;
		const size_t stride = chunk->channels * (chunk->floatSamples ? sizeof(float) : sizeof(int16_t));
		const size_t limit = (chunk->sampleRate / 10) * stride;
		if (m_pending && now - m_first < MaxAge && m_pending->generation == chunk->generation &&
			m_pending->sampleRate == chunk->sampleRate && m_pending->channels == chunk->channels &&
			m_pending->floatSamples == chunk->floatSamples &&
			m_pending->samples.size() + chunk->samples.size() <= limit) {
			auto& data = m_pending->samples;
			data.insert(data.end(), chunk->samples.begin(), chunk->samples.end());
		} else {
			// A discontinuity, a long pause, or more than 100 ms of backlog.
			if (chunk->samples.size() > limit)
				chunk->samples.erase(chunk->samples.begin(), chunk->samples.end() - limit);
			m_pending = std::move(chunk);
			m_first = now;
		}
		return schedule;
	}

	std::unique_ptr<AudioChunk> Take(Clock::time_point now = Clock::now())
	{
		std::lock_guard lock(m_mutex);
		if (now - m_first >= MaxAge) m_pending.reset();
		return std::move(m_pending);
	}

private:
	std::mutex m_mutex;
	Clock::time_point m_first{};
	std::unique_ptr<AudioChunk> m_pending;
};

} // namespace Kiki
