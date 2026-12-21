// license:GPLv3+
#include "KikiCommon.h"
#include "KikiRuntime.h"

#include <cstdio>
#include <cstdlib>
#include <limits>

namespace Kiki {
LPI_IMPLEMENT_CPP;

struct KikiRuntimeMotorTestAccess {
	static void Receive(KikiRuntime& runtime, uint32_t id, int32_t position)
	{
		std::lock_guard<std::mutex> lock(runtime.m_stateMutex);
		runtime.AcceptMotorEvent(id, uint32_t(position));
	}
};
}

namespace {
void Check(bool condition, const char* message)
{
	if (!condition) {
		std::fprintf(stderr, "FAIL: %s\n", message);
		std::exit(1);
	}
}
}

int main()
{
	Kiki::KikiRuntime runtime;
	const auto receive = [&](uint32_t id, int32_t position) {
		Kiki::KikiRuntimeMotorTestAccess::Receive(runtime, id, position);
	};
	// Existing low-numbered devices and sparse mechanism IDs share a mirror,
	// but must never alias or clamp a signed position into a lamp/coil level.
	const std::vector<Kiki::OutputChange> expected {
		{ 0, 0 }, { 1, 42 }, { 7, 255 }, { 15, -12 },
		{ 401, 210 }, { 402, 69 }, { 403, -32768 }, { 511, 512 }
	};
	for (const auto& event : expected)
		receive(event.number, event.value);
	const auto changes = runtime.DrainChangedMotors();
	Check(changes.size() == expected.size(), "publish low and sparse motor IDs, including initial zero");
	for (size_t i = 0; i < expected.size(); i++) {
		Check(changes[i].number == expected[i].number && changes[i].value == expected[i].value,
			"preserve event ordering and signed values");
		Check(runtime.Motor(expected[i].number) == expected[i].value,
			"Servo snapshot survives draining ChangedServos");
		receive(expected[i].number, expected[i].value);
	}
	Check(runtime.DrainChangedMotors().empty(), "unchanged positions do not emit duplicates");
	receive(401, -17);
	receive(401, 0);
	receive(402, std::numeric_limits<int32_t>::min());
	receive(403, std::numeric_limits<int32_t>::max());
	const auto moved = runtime.DrainChangedMotors();
	Check(moved.size() == 4 && moved[0].number == 401 && moved[0].value == -17 &&
		moved[1].number == 401 && moved[1].value == 0,
		"retain reversed and repeated motor movement before a drain");
	Check(runtime.Motor(402) == std::numeric_limits<int32_t>::min() &&
		runtime.Motor(403) == std::numeric_limits<int32_t>::max(), "preserve full signed position range");
	Check(runtime.Motor(1) == 42 && runtime.Motor(7) == 255 && runtime.Motor(15) == -12,
		"dragon updates do not change existing motors");
	receive(Kiki::MAX_MOTORS, 123);
	receive(std::numeric_limits<uint32_t>::max(), 123);
	Check(runtime.DrainChangedMotors().empty(), "reject out-of-range output IDs");
	Check(runtime.Motor(-1) == 0 && runtime.Motor(Kiki::MAX_MOTORS) == 0,
		"invalid snapshot IDs remain zero");
	receive(7, 0);
	receive(401, 50);
	runtime.Stop();
	Check(runtime.DrainChangedMotors().empty(), "stop clears pending low and sparse updates");
	for (const auto& event : expected) {
		Check(runtime.Motor(event.number) == 0, "stop resets every motor snapshot");
		receive(event.number, 0);
	}
	Check(runtime.DrainChangedMotors().size() == expected.size(), "stop resets first-observation state");
	std::puts("Existing and sparse motor IDs, signed positions, draining, bounds and reset passed");
	return 0;
}
