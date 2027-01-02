// license:GPLv3+
#include "KikiB2SBridge.h"

#include <cassert>
#include <map>
#include <string>

using namespace PinballPlugin::Controller;

namespace {
struct Handler { msgpi_msg_callback callback; void* context; };
std::multimap<unsigned int, Handler> handlers;
bool pro = false;

unsigned int MSGPIAPI Message(const char* ns, const char* name)
{
	assert(std::string_view(ns) == CTLPI_NAMESPACE); // No second B2S feedback stream.
	static std::map<std::string, unsigned int> ids;
	return ids.emplace(name, ids.size() + 1).first->second;
}
void MSGPIAPI Subscribe(unsigned int, unsigned int id, msgpi_msg_callback cb, void* ctx)
{
	handlers.emplace(id, Handler{cb, ctx});
}
void MSGPIAPI Unsubscribe(unsigned int id, msgpi_msg_callback cb, void* ctx)
{
	auto [it, end] = handlers.equal_range(id);
	while (it != end && (it->second.callback != cb || it->second.context != ctx)) ++it;
	assert(it != end);
	handlers.erase(it);
}
void MSGPIAPI Broadcast(unsigned int, unsigned int id, void* data)
{
	auto [it, end] = handlers.equal_range(id);
	for (; it != end; ++it) it->second.callback(id, it->second.context, data);
}
}

int main()
{
	MsgPluginAPI api{};
	api.GetPluginEndpoint = [](const char* id) { return pro && std::string_view(id) == "B2SPro" ? 7u : 0u; };
	api.GetMsgID = Message;
	api.ReleaseMsgID = [](unsigned int) {};
	api.SubscribeMsg = Subscribe;
	api.UnsubscribeMsg = Unsubscribe;
	api.BroadcastMsg = Broadcast;
	auto controllers = [&] { return GetCtrlItems<ControllerDef>(&api, 7, Message(CTLPI_NAMESPACE, CTLPI_CONTROLLERS_GET_MSG)); };
	auto sources = [&] { return GetCtrlItems<StateSrcId>(&api, 7, Message(CTLPI_NAMESPACE, CTLPI_STATE_GET_SRC_MSG)); };

	uint8_t closed = 1;
	float level = 0.25f;
	std::vector<StateDef> switches{{.mappingId = 48, .dataFormat = CTLPI_STATE_FORMAT_UINT8, .callContext = &closed,
		.GetState = [](void* p, void* v) { *static_cast<uint8_t*>(v) = *static_cast<uint8_t*>(p); },
		.SetState = [](void*, const void*) { assert(false); }}};
	std::vector<StateDef> lamps(2, StateDef{.mappingId = 21, .dataFormat = CTLPI_STATE_FORMAT_FLOAT, .callContext = &level,
		.GetState = [](void* p, void* v) { *static_cast<float*>(v) = *static_cast<float*>(p); }});
	std::vector<StateDef> gi = lamps, coils = lamps;
	{
		CtrlItemProvider<ControllerDef> kiki(&api, 1, CTLPI_CONTROLLERS_GET_MSG, CTLPI_CONTROLLERS_ON_CHG_MSG);
		kiki.SetItem({1, "kiki::fixture"});
		{
			Kiki::B2SBridge bridge(&api, 2);
			auto announce = [&] { bridge.Announce(switches, lamps, 1, gi, coils); };
			announce();
			assert(controllers().size() == 1 && sources().empty());
			pro = true;
			announce();
			announce();
			auto ids = controllers();
			assert(ids.size() == 2 && ids[0].endpointId == 1 && ids[1].endpointId == 2);
			assert(std::string_view(ids[0].gameId) == "kiki::fixture");
			assert(std::string_view(ids[1].gameId).starts_with("pinmame::") && CtrlGetGameKey(ids[1].gameId).empty());
			auto items = sources();
			assert(items.size() == 4 && switches[0].SetState);
			assert(items[0].id.resId == 5 && items[0].stateDefs[0].mappingId == 48);
			assert(items[1].id.resId == 3 && items[1].nStates == 1 && items[1].stateDefs == lamps.data());
			assert(items[2].id.resId == 2 && items[2].stateDefs == gi.data());
			assert(items[3].id.resId == 1 && items[3].stateDefs == coils.data());
			for (const auto& item : items) {
				auto& def = item.stateDefs[0];
				assert(item.id.endpointId == 2 && !def.SetState);
				if (item.id.resId == 5) {
					uint8_t value = 0;
					def.GetState(def.callContext, &value);
					assert(value == closed);
				} else {
					float value = 0;
					level += 0.125f;
					def.GetState(def.callContext, &value);
					assert(value == level && def.mappingId == 21);
				}
			}
			bridge.Retract();
			assert(controllers().size() == 1 && sources().empty());
			announce();
			assert(sources().size() == 4);
		}
		assert(controllers().size() == 1 && sources().empty());
	}
	assert(handlers.empty());
}
