// license:GPLv3+
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace Kiki {

struct DisplayRegion {
	uint32_t id, x, y, width, height;
	bool mapped = false;
	std::array<double, 8> quad{};
};

/* Table-authored presentation of one RGB display. Publish is called with the
 * host's incoming frame, before exposing it to consumers; all regions therefore
 * carry the same frame number. The caller serializes configuration/publication
 * and reads. Returned pixels have the same three-frame lifetime as the insert. */
class DisplayRegions {
public:
	bool Configure(const std::string& json, std::string* error);
	void Reset();
	bool Publish(uint32_t source, uint32_t width, uint32_t height,
		std::span<const uint8_t> rgb);
	const uint8_t* Frame(uint32_t id) const;
	const std::vector<DisplayRegion>& Definitions() const { return definitions_; }
	uint32_t Source() const { return source_; }
	uint32_t Width() const { return width_; }
	uint32_t Height() const { return height_; }
	unsigned int Sequence() const { return sequence_; }
	bool Ready() const { return ready_; }

private:
	struct Sample { uint32_t offset; uint16_t fx, fy; };
	uint32_t source_ = 0, width_ = 0, height_ = 0;
	std::vector<DisplayRegion> definitions_;
	std::vector<std::vector<Sample>> samples_;
	std::array<std::vector<std::vector<uint8_t>>, 3> frames_;
	size_t readSlot_ = 0;
	unsigned int sequence_ = 0;
	bool ready_ = false;
};

} // namespace Kiki
