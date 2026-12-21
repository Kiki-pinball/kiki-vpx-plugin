// license:GPLv3+
#include "KikiDisplayRegions.h"
#include "KikiJson.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Kiki {
namespace {
bool Integer(const JsonValue* value, uint32_t minimum, uint32_t maximum, uint32_t& out)
{
	if (!value || value->kind != JsonValue::Kind::Number ||
		!std::isfinite(value->number) || std::floor(value->number) != value->number ||
		value->number < minimum || value->number > maximum) return false;
	out = static_cast<uint32_t>(value->number);
	return true;
}
}

bool DisplayRegions::Configure(const std::string& json, std::string* error)
{
	DisplayRegions next;
	next.sequence_ = sequence_ + 1;
	if (json.empty()) { *this = std::move(next); return true; }
	auto fail = [&](const char* message) { if (error) *error = message; return false; };
	if (json.size() > 65536) return fail("display region definition exceeds 64 KiB");
	JsonValue document;
	if (!ParseJson(json, &document, error)) return false;
	uint32_t version;
	if (!Integer(document.Find("version"), 1, 1, version) ||
		!Integer(document.Find("source"), 1, 3, next.source_) || next.source_ == 2)
		return fail("display regions require version 1 and RGB source 1 or 3");
	const auto* size = document.Find("size");
	if (!size || size->kind != JsonValue::Kind::Array || size->items.size() != 2 ||
		!Integer(&size->items[0], 1, 8192, next.width_) ||
		!Integer(&size->items[1], 1, 8192, next.height_))
		return fail("display regions require the native source size [width,height]");
	const auto* regions = document.Find("regions");
	if (!regions || regions->kind != JsonValue::Kind::Array ||
		regions->items.empty() || regions->items.size() > 64)
		return fail("display regions require 1..64 regions");
	size_t totalPixels = 0;
	for (const auto& entry : regions->items) {
		DisplayRegion region{};
		const auto* rect = entry.Find("rect");
		const auto* quad = entry.Find("quad");
		if (!Integer(entry.Find("id"), 100, 163, region.id))
			return fail("region needs id 100..163");
		if (rect && quad) return fail("choose rect or quad, not both");
		if (quad) {
			const auto* outputSize = entry.Find("size");
			if (quad->kind != JsonValue::Kind::Array || quad->items.size() != 8 ||
				!outputSize || outputSize->kind != JsonValue::Kind::Array || outputSize->items.size() != 2 ||
				!Integer(&outputSize->items[0], 2, 8192, region.width) ||
				!Integer(&outputSize->items[1], 2, 8192, region.height))
				return fail("quad requires eight source coordinates and output size [width,height], at least 2x2");
			for (size_t coordinate = 0; coordinate < 8; ++coordinate) {
				const auto& value = quad->items[coordinate];
				const double limit = (coordinate % 2 ? next.height_ : next.width_) - 1;
				if (value.kind != JsonValue::Kind::Number || !std::isfinite(value.number) || value.number < 0 || value.number > limit)
					return fail("quad source coordinates must lie within the native image");
				region.quad[coordinate] = value.number;
			}
			// Either winding is valid (including mirrors), but folds and collapsed
			// edges cannot define a finite perspective transform.
			double winding = 0;
			for (size_t corner = 0; corner < 4; ++corner) {
				const size_t nextCorner = (corner + 1) % 4, lastCorner = (corner + 2) % 4;
				const auto& q = region.quad;
				const double cross = (q[nextCorner*2] - q[corner*2]) * (q[lastCorner*2+1] - q[nextCorner*2+1]) -
					(q[nextCorner*2+1] - q[corner*2+1]) * (q[lastCorner*2] - q[nextCorner*2]);
				if (std::abs(cross) < 1e-6 || (winding && cross * winding <= 0))
					return fail("quad corners must form a strictly convex perimeter");
				winding = cross;
			}
			region.mapped = true;
		} else if (!rect || rect->kind != JsonValue::Kind::Array || rect->items.size() != 4 ||
			!Integer(&rect->items[0], 0, next.width_ - 1, region.x) ||
			!Integer(&rect->items[1], 0, next.height_ - 1, region.y) ||
			!Integer(&rect->items[2], 1, next.width_ - region.x, region.width) ||
			!Integer(&rect->items[3], 1, next.height_ - region.y, region.height))
			return fail("region needs id 100..163 and an in-bounds pixel rect [x,y,width,height]");
		if (std::any_of(next.definitions_.begin(), next.definitions_.end(),
			[&](const auto& other) { return other.id == region.id; }))
			return fail("display region IDs must be unique");
		totalPixels += size_t(region.width) * region.height;
		if (totalPixels > 4 * 1024 * 1024) return fail("display regions exceed the 4-megapixel budget");
		next.definitions_.push_back(region);
	}
	for (const auto& region : next.definitions_) {
		auto& samples = next.samples_.emplace_back();
		if (!region.mapped) continue;
		const auto& q = region.quad;
		const double dx1 = q[2]-q[4], dx2 = q[6]-q[4], dx3 = q[0]-q[2]+q[4]-q[6];
		const double dy1 = q[3]-q[5], dy2 = q[7]-q[5], dy3 = q[1]-q[3]+q[5]-q[7];
		const double determinant = dx1*dy2 - dx2*dy1;
		const double g = (dx3*dy2 - dx2*dy3) / determinant;
		const double h = (dx1*dy3 - dx3*dy1) / determinant;
		const double a = q[2]-q[0]+g*q[2], b = q[6]-q[0]+h*q[6];
		const double d = q[3]-q[1]+g*q[3], e = q[7]-q[1]+h*q[7];
		samples.reserve(size_t(region.width) * region.height);
		for (uint32_t row = 0; row < region.height; ++row) {
			const double v = double(row) / (region.height-1);
			for (uint32_t column = 0; column < region.width; ++column) {
				const double u = double(column) / (region.width-1), denominator = g*u+h*v+1;
				if (!std::isfinite(denominator) || std::abs(denominator) < 1e-9)
					return fail("quad has a singular perspective transform");
				const double x = std::clamp((a*u+b*v+q[0])/denominator, 0., double(next.width_-1));
				const double y = std::clamp((d*u+e*v+q[1])/denominator, 0., double(next.height_-1));
				const auto ix = uint32_t(x), iy = uint32_t(y);
				samples.push_back({(iy*next.width_+ix)*3, uint16_t(std::lround((x-ix)*256)), uint16_t(std::lround((y-iy)*256))});
			}
		}
	}
	for (auto& slot : next.frames_)
		for (const auto& region : next.definitions_)
			slot.emplace_back(size_t(region.width) * region.height * 3, 0);
	*this = std::move(next);
	return true;
}

void DisplayRegions::Reset()
{
	ready_ = false;
	++sequence_;
}

bool DisplayRegions::Publish(uint32_t source, uint32_t width, uint32_t height,
	std::span<const uint8_t> rgb)
{
	if (source != source_ || definitions_.empty()) return false;
	if (width != width_ || height != height_ || rgb.size() != size_t(width) * height * 3) {
		Reset();
		return false;
	}
	const size_t writeSlot = (readSlot_ + 1) % frames_.size();
	for (size_t index = 0; index < definitions_.size(); ++index) {
		const auto& region = definitions_[index];
		auto& dest = frames_[writeSlot][index];
		if (region.mapped) {
			const auto& samples = samples_[index];
			for (size_t pixel = 0; pixel < samples.size(); ++pixel) {
				const auto& sample = samples[pixel];
				const auto* top = rgb.data() + sample.offset;
				const auto* bottom = top + (sample.fy ? width * 3 : 0);
				const unsigned right = sample.fx ? 3 : 0;
				for (unsigned channel = 0; channel < 3; ++channel) {
					const unsigned upper = (256-sample.fx)*top[channel] + sample.fx*top[right+channel];
					const unsigned lower = (256-sample.fx)*bottom[channel] + sample.fx*bottom[right+channel];
					dest[pixel*3+channel] = uint8_t(((256-sample.fy)*upper + sample.fy*lower + 32768) >> 16);
				}
			}
			continue;
		}
		for (uint32_t row = 0; row < region.height; ++row)
			std::memcpy(dest.data() + size_t(row) * region.width * 3,
				rgb.data() + (size_t(region.y + row) * width + region.x) * 3,
				size_t(region.width) * 3);
	}
	readSlot_ = writeSlot;
	ready_ = true;
	++sequence_;
	return true;
}

const uint8_t* DisplayRegions::Frame(uint32_t id) const
{
	if (!ready_) return nullptr;
	for (size_t index = 0; index < definitions_.size(); ++index)
		if (definitions_[index].id == id) return frames_[readSlot_][index].data();
	return nullptr;
}
} // namespace Kiki
