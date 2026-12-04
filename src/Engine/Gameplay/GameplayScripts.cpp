#include "GameplayScripts.h"

#include <cmath>
#include <utility>

#include "Debug/Assertions.h"
#include "Engine/Gameplay/ScriptCheck.h"

namespace Struktur::Gameplay
{
// Set for the length of one script call. Scripts run on the game thread only.
static const ScriptCall* s_scriptCall = nullptr;

const ScriptCall* GetScriptCall()
{
	return s_scriptCall;
}

GameplayScripts::GameplayScripts(const ScriptValues& values) : m_values(values)
{
}

GameplayScripts::~GameplayScripts()
{
	Release();
}

bool GameplayScripts::LoadBehaviour(WrenVM* vm, BehaviourId id, const std::string& module,
                                    const std::string& className, const std::string& source,
                                    BehaviourRegistry& behaviours)
{
	Script* existing = Find(false, static_cast<uint16_t>(id));
	if (existing != nullptr)
	{
		return Open(*existing, vm, module, className, source, "update(_)");
	}
	if (id == BehaviourId::NONE || behaviours.Contains(id))
	{
		DEBUG_ERROR("Behaviour script %s: id %d is not free", className.c_str(), static_cast<int>(id));
		return false;
	}
	auto script    = std::make_unique<Script>();
	script->values = &m_values;
	script->id     = static_cast<uint16_t>(id);
	if (!Open(*script, vm, module, className, source, "update(_)"))
	{
		return false;
	}
	behaviours.Register(id, &GameplayScripts::RunBehaviour, script.get());
	m_scripts.push_back(std::move(script));
	return true;
}

bool GameplayScripts::LoadSelector(WrenVM* vm, SelectorId id, const std::string& module, const std::string& className,
                                   const std::string& source, SelectorRegistry& selectors)
{
	Script* existing = Find(true, static_cast<uint16_t>(id));
	if (existing != nullptr)
	{
		return Open(*existing, vm, module, className, source, "select(_)");
	}
	if (id == SelectorId::NONE || selectors.Contains(id))
	{
		DEBUG_ERROR("Selector script %s: id %d is not free", className.c_str(), static_cast<int>(id));
		return false;
	}
	auto script        = std::make_unique<Script>();
	script->values     = &m_values;
	script->isSelector = true;
	script->id         = static_cast<uint16_t>(id);
	if (!Open(*script, vm, module, className, source, "select(_)"))
	{
		return false;
	}
	selectors.Register(id, &GameplayScripts::RunSelector, script.get());
	m_scripts.push_back(std::move(script));
	return true;
}

void GameplayScripts::Release()
{
	for (const std::unique_ptr<Script>& script : m_scripts)
	{
		Close(*script);
	}
}

GameplayScripts::Script* GameplayScripts::Find(bool isSelector, uint16_t id) const
{
	for (const std::unique_ptr<Script>& script : m_scripts)
	{
		if (script->isSelector == isSelector && script->id == id)
		{
			return script.get();
		}
	}
	return nullptr;
}

bool GameplayScripts::Open(Script& script, WrenVM* vm, const std::string& module, const std::string& className,
                           const std::string& source, const char* signature)
{
	Close(script);
	script.className = className;
	const std::string data = FindScriptData(source);
	if (!data.empty())
	{
		DEBUG_ERROR("Script %s.wren is refused, because a behaviour or selector holds no data: %s", module.c_str(),
		            data.c_str());
		return false;
	}
	// Two scripts may share a module, and another script may have imported it: it is run once.
	if (!wrenHasModule(vm, module.c_str()) &&
	    wrenInterpret(vm, module.c_str(), source.c_str()) != WREN_RESULT_SUCCESS)
	{
		DEBUG_ERROR("Script %s.wren did not load", module.c_str());
		return false;
	}
	if (!wrenHasModule(vm, module.c_str()) || !wrenHasVariable(vm, module.c_str(), className.c_str()))
	{
		DEBUG_ERROR("Script %s.wren has no class %s", module.c_str(), className.c_str());
		return false;
	}
	wrenEnsureSlots(vm, 1);
	wrenGetVariable(vm, module.c_str(), className.c_str(), 0);
	script.vm          = vm;
	script.classHandle = wrenGetSlotHandle(vm, 0);
	script.method      = wrenMakeCallHandle(vm, signature);
	return true;
}

void GameplayScripts::Close(Script& script)
{
	if (script.classHandle != nullptr)
	{
		wrenReleaseHandle(script.vm, script.classHandle);
		wrenReleaseHandle(script.vm, script.method);
	}
	script.vm          = nullptr;
	script.classHandle = nullptr;
	script.method      = nullptr;
}

bool GameplayScripts::Call(Script& script, const ActorContext& context, Outbox* outbox)
{
	if (script.classHandle == nullptr)
	{
		return false;
	}
	const ScriptCall call{&context, outbox, script.values};
	const ScriptCall* outer = s_scriptCall;
	s_scriptCall            = &call;
	wrenEnsureSlots(script.vm, 2);
	wrenSetSlotHandle(script.vm, 0, script.classHandle);
	wrenSetSlotDouble(script.vm, 1, static_cast<double>(static_cast<uint32_t>(context.actor)));
	const WrenInterpretResult result = wrenCall(script.vm, script.method);
	s_scriptCall                     = outer;
	if (result != WREN_RESULT_SUCCESS)
	{
		DEBUG_ERROR("Script %s failed and will not run again until it is reloaded", script.className.c_str());
		Close(script);
		return false;
	}
	return true;
}

void GameplayScripts::RunBehaviour(void* user, const ActorContext& context, Outbox& outbox)
{
	Call(*static_cast<Script*>(user), context, &outbox);
}

BehaviourId GameplayScripts::RunSelector(void* user, const ActorContext& context)
{
	Script& script = *static_cast<Script*>(user);
	if (!Call(script, context, nullptr))
	{
		return BehaviourId::NONE;
	}
	const WrenType type = wrenGetSlotType(script.vm, 0);
	if (type == WREN_TYPE_NULL)
	{
		return BehaviourId::NONE;
	}
	const double chosen = type == WREN_TYPE_NUM ? wrenGetSlotDouble(script.vm, 0) : -1.0;
	if (chosen < 0.0 || chosen > 65535.0 || chosen != std::floor(chosen))
	{
		DEBUG_ERROR("Selector %s must return a behaviour id or null", script.className.c_str());
		Close(script);
		return BehaviourId::NONE;
	}
	return static_cast<BehaviourId>(static_cast<uint16_t>(chosen));
}
}  // namespace Struktur::Gameplay
