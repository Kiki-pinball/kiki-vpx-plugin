#ifndef KIKI_VPX_DISPLAY_SOURCE_H
#define KIKI_VPX_DISPLAY_SOURCE_H

#include <kiki/kiki_runtime.h>
#include <plugins/ControllerPlugin.h>

#include <cstdint>

namespace Kiki {

struct DisplaySourceFormat {
	unsigned int frameFormat;
	unsigned int identifyFormat;
	uint32_t hardware;
};

inline bool DisplayIsDotMatrix(uint32_t pixelFormat)
{
	return pixelFormat == KIKI_DISPLAY_DMD_LEVEL4;
}

/* An unrecognized panel keeps the dot-matrix formats and drops only the hint. */
inline DisplaySourceFormat DisplaySourceFormatFor(
	uint32_t pixelFormat, uint32_t technology)
{
	if (DisplayIsDotMatrix(pixelFormat))
		return { CTLPI_DISPLAY_FORMAT_LUM32F,
			CTLPI_DISPLAY_ID_FORMAT_BITPLANE4,
			uint32_t(technology == KIKI_DISPLAY_TECHNOLOGY_DOT_MATRIX_LED
				? CTLPI_DISPLAY_HARDWARE_RED_LED
				: CTLPI_DISPLAY_HARDWARE_UNKNOWN) };
	return { CTLPI_DISPLAY_FORMAT_SRGB888, 0u,
		uint32_t(technology == KIKI_DISPLAY_TECHNOLOGY_LCD
			? CTLPI_DISPLAY_HARDWARE_LCD_DISPLAY
			: CTLPI_DISPLAY_HARDWARE_UNKNOWN) };
}

/* The panel lights the four planes for 1, 2, 4 and 5 of a 12-slot period, so a
 * shade is worth its lit planes' slots over 12, not the shade over 15. See
 * PinMAME's `sam_dmd` in sam.c. */
inline float DmdShadeLuminance(uint8_t shade)
{
	const uint8_t value = shade & 0x0fu;
	const int slots = (value & 1u) + ((value >> 1) & 1u) * 2 +
		((value >> 2) & 1u) * 4 + ((value >> 3) & 1u) * 5;
	return static_cast<float>(slots) / 12.0f;
}

/* VPinMAME's script readback units, matching what the PinMAME plugin returns. */
inline uint8_t DmdShadePercent(uint8_t shade)
{
	return static_cast<uint8_t>(DmdShadeLuminance(shade) * 100.0f);
}

inline int DmdShadeGrayPixel(uint8_t shade)
{
	const int level = static_cast<int>(DmdShadeLuminance(shade) * 255.0f);
	return (level << 16) | (level << 8) | level;
}

} // namespace Kiki

#endif
