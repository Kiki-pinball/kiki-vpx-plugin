// license:GPLv3+
#pragma once

#include <plugins/ControllerPlugin.h>

namespace Kiki {

// VPX assigns one controller per plugin endpoint. A second registration of
// the same module shares the live getters, without another runtime or timer.
class B2SBridge {
public:
	B2SBridge(const MsgPluginAPI* api, uint32_t endpoint)
		: api(api), endpoint(endpoint),
		  controller(api, endpoint, CTLPI_CONTROLLERS_GET_MSG, CTLPI_CONTROLLERS_ON_CHG_MSG),
		  states(api, endpoint, CTLPI_STATE_GET_SRC_MSG, CTLPI_STATE_ON_SRC_CHG_MSG) {}

	void Announce(const std::vector<StateDef>& switches, std::vector<StateDef>& lamps,
		unsigned int lampCount, std::vector<StateDef>& gi, std::vector<StateDef>& coils)
	{
		if (!controller.GetItems().empty() || !api->GetPluginEndpoint("B2SPro"))
			return;

		// PinMAMEPlugin.h (PMPI_GROUP_*). B2S Pro matches the group and
		// mappingId, so retain the manual device numbers used by Kiki tables.
		constexpr uint32_t solenoidGroup = 1, giGroup = 2, lampGroup = 3, switchGroup = 5;
		const auto source = [this](uint32_t group, const char* name, std::vector<StateDef>& defs) {
			return StateSrcId { .id = { { endpoint, group } }, .name = name,
				.nStates = static_cast<unsigned int>(defs.size()), .stateDefs = defs.data() };
		};
		// The compatibility endpoint is an output device, never a switch input.
		readSwitches = switches;
		for (auto& def : readSwitches) def.SetState = nullptr;
		// B2S Pro tests the namespace. Leave the ROM key empty so VPX DOF
		// skips this endpoint and continues to bind the named Kiki controller.
		controller.SetItem({ endpoint, "pinmame::" });
		states.AddItems({
			source(switchGroup, "Switches", readSwitches),
			{ .id = { { endpoint, lampGroup } }, .name = "Lamps", .nStates = lampCount,
				.stateDefs = lamps.data() },
			source(giGroup, "GI", gi),
			source(solenoidGroup, "Solenoids", coils) });
	}

	void Retract()
	{
		states.ClearItems();
		controller.ClearItems();
	}

private:
	const MsgPluginAPI* api;
	uint32_t endpoint;
	std::vector<StateDef> readSwitches;
	PinballPlugin::Controller::CtrlItemProvider<ControllerDef> controller;
	PinballPlugin::Controller::CtrlItemProvider<StateSrcId> states;
};

} // namespace Kiki
