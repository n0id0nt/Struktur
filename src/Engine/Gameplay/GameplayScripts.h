#pragma once

// Behaviours and selectors written in Wren, registered by id beside the C++ ones (docs/networking/adr/0013).
//
//   class MyBehaviour { static update(actor) { ... } }   actor: the actor's net id
//   class MySelector  { static select(actor) { ... } }   returns a behaviour id, or null to keep the current one
//
// Their module is refused if it holds data (ScriptCheck.h). While one runs, the "gameplay" module's methods
// (WrenBindings/WrenGameplay.cpp) read the actor through the call described here; a behaviour makes requests into its
// outbox, a selector makes none. A script that fails is not run again until it is loaded again. Game thread only.

#include <memory>
#include <string>
#include <vector>
#include <wren.hpp>

#include "Engine/Gameplay/Behaviour.h"
#include "Engine/Gameplay/GameplayTypes.h"
#include "Engine/Gameplay/ScriptValues.h"
#include "Engine/Gameplay/Selector.h"

namespace Struktur::Gameplay
{
// The script call under way.
struct ScriptCall
{
	const ActorContext* context = nullptr;
	Outbox* outbox              = nullptr;  // null for a selector
	const ScriptValues* values  = nullptr;
};

// Null outside a behaviour's or a selector's call.
const ScriptCall* GetScriptCall();

// Owns the handles to the loaded scripts. The registries it registers into keep pointers to it, so it lives as long as
// they do, and Release is called before the Wren VM goes away. Loading an id again after that (a restart) reuses its
// registration.
class GameplayScripts
{
public:
	explicit GameplayScripts(const ScriptValues& values);
	~GameplayScripts();
	GameplayScripts(const GameplayScripts&)            = delete;
	GameplayScripts& operator=(const GameplayScripts&) = delete;

	// `source` is the text of `module`; the class is looked up in it. False, with an error logged, if the script holds
	// data, doesn't compile, has no such class, or the id belongs to something else.
	bool LoadBehaviour(WrenVM* vm, BehaviourId id, const std::string& module, const std::string& className,
	                   const std::string& source, BehaviourRegistry& behaviours);
	bool LoadSelector(WrenVM* vm, SelectorId id, const std::string& module, const std::string& className,
	                  const std::string& source, SelectorRegistry& selectors);
	void Release();

private:
	struct Script
	{
		const ScriptValues* values = nullptr;
		bool isSelector            = false;
		uint16_t id                = 0;
		std::string className;
		WrenVM* vm              = nullptr;
		WrenHandle* classHandle = nullptr;  // null when released or failed
		WrenHandle* method      = nullptr;
	};

	Script* Find(bool isSelector, uint16_t id) const;
	static bool Open(Script& script, WrenVM* vm, const std::string& module, const std::string& className,
	                 const std::string& source, const char* signature);
	static void Close(Script& script);
	// Calls the script's method with the actor; false if it failed (and is closed).
	static bool Call(Script& script, const ActorContext& context, Outbox* outbox);
	static void RunBehaviour(void* user, const ActorContext& context, Outbox& outbox);
	static BehaviourId RunSelector(void* user, const ActorContext& context);

	const ScriptValues& m_values;
	std::vector<std::unique_ptr<Script>> m_scripts;
};
}  // namespace Struktur::Gameplay
