// Behaviours and selectors written in Wren, run in a real VM with the generated "gameplay" module.
#include <cstring>
#include <string>
#include <unordered_map>

#include "Engine/Gameplay/GameplayComponents.h"
#include "Engine/Gameplay/GameplayRequests.h"
#include "Engine/Gameplay/GameplayScripts.h"
#include "Engine/Gameplay/RequestRouter.h"
#include "Engine/Scripting/WrenBindingRegistry.h"
#include "Engine/Scripting/WrenCodeGenerator.h"
#include "doctest.h"

using namespace Struktur;
using namespace Struktur::Gameplay;
using namespace Struktur::Net;

static constexpr AbilityId WAVE = static_cast<AbilityId>(60);

// The engine's bindings, reduced to the one module these scripts import.
struct ScriptModules
{
	Wren::BindingRegistry registry;
	std::unordered_map<std::string, std::string> sources;
	std::string errors;

	ScriptModules()
	{
		Wren::RegisterGameplayBindings(registry);
		sources = Wren::CodeGenerator::BuildModuleSources(registry);
	}
};

static WrenLoadModuleResult LoadModule(WrenVM* vm, const char* name)
{
	const ScriptModules& modules = *static_cast<ScriptModules*>(wrenGetUserData(vm));
	WrenLoadModuleResult result  = {};
	const auto found             = modules.sources.find(name);
	if (found != modules.sources.end())
	{
		result.source = found->second.c_str();
	}
	return result;
}

static WrenForeignMethodFn BindMethod(WrenVM* vm, const char* module, const char* className, bool isStatic,
                                      const char* signature)
{
	const ScriptModules& modules = *static_cast<ScriptModules*>(wrenGetUserData(vm));
	return modules.registry.FindMethod(module, className, isStatic, signature);
}

static void KeepError(WrenVM* vm, WrenErrorType, const char*, int, const char* message)
{
	ScriptModules& modules = *static_cast<ScriptModules*>(wrenGetUserData(vm));
	modules.errors += message;
	modules.errors += "\n";
}

static ScriptValue ReadControlled(const entt::registry& registry, entt::entity entity)
{
	const Controller* controller = registry.try_get<Controller>(entity);
	return controller == nullptr ? ScriptValue{} : ScriptValue{controller->by == ControlledBy::AI};
}

static ScriptValue ReadPhase(const entt::registry& registry, entt::entity entity)
{
	const GameModeState* state = registry.try_get<GameModeState>(entity);
	return state == nullptr ? ScriptValue{} : ScriptValue{static_cast<double>(state->phase)};
}

struct ScriptWorld
{
	ScriptModules modules;
	WrenVM* vm = nullptr;
	entt::registry registry;
	NetEntityMap actors;
	RequestRouter router;
	BehaviourRegistry behaviours;
	SelectorRegistry selectors;
	ScriptValues values;
	GameplayScripts scripts{values};
	entt::entity entity = entt::null;
	NetId id            = static_cast<NetId>(3);

	ScriptWorld()
	{
		WrenConfiguration config;
		wrenInitConfiguration(&config);
		config.loadModuleFn        = LoadModule;
		config.bindForeignMethodFn = BindMethod;
		config.errorFn             = KeepError;
		vm                         = wrenNewVM(&config);
		wrenSetUserData(vm, &modules);

		RegisterGameplayHandlers(router);
		GetAbilityRegistry().Register(WAVE, AbilitySpec{1.0, true, false, 0.0});
		values.Register(ScriptSource::STATE, "ai", &ReadControlled);
		values.Register(ScriptSource::BLACKBOARD, "phase", &ReadPhase);
		entity = registry.create();
		registry.emplace<NetIdentity>(entity, id, ClientId::SERVER);
		registry.emplace<Controller>(entity, Controller{ControlledBy::AI});
		registry.emplace<ActiveBehaviour>(entity);
		registry.emplace<AbilityState>(entity);
		actors.Bind(id, entity);
	}

	~ScriptWorld()
	{
		scripts.Release();
		wrenFreeVM(vm);
	}

	ActorContext Context(ServerMicros now = 5'000'000)
	{
		return ActorContext{id, entity, &registry, now};
	}

	BehaviourId Select(const char* module, const char* source, uint16_t selector = 1)
	{
		REQUIRE(scripts.LoadSelector(vm, static_cast<SelectorId>(selector), module, "Selector", source, selectors));
		return selectors.Select(static_cast<SelectorId>(selector), Context());
	}
};

TEST_CASE("A Wren selector reads the actor and answers with a behaviour")
{
	ScriptWorld world;
	const char* source = R"(
import "gameplay" for Controller, State, Blackboard, Ability, ServerTime

class Selector {
    static select(actor) {
        if (!Controller.isAi(actor) || !State.get(actor, "ai")) return 1
        if (Blackboard.get(actor, "phase") != null) return 2
        if (Ability.current(actor) != 0 || Ability.isActive(actor) || Ability.elapsed(actor) != null) return 3
        if (State.get(999, "ai") != null) return 4
        return ServerTime.seconds == 5 ? 9 : 5
    }
}
)";
	CHECK(world.Select("Pick", source) == static_cast<BehaviourId>(9));
	CHECK(world.modules.errors == "");
}

TEST_CASE("A Wren selector may answer null to keep the behaviour")
{
	ScriptWorld world;
	CHECK(world.Select("Keep", "class Selector {\n static select(actor) { null }\n}\n") == BehaviourId::NONE);
}

TEST_CASE("A selector that makes a request, or reads an unknown name, fails and is not run again")
{
	ScriptWorld world;
	const char* asks = R"(
import "gameplay" for Request
class Selector {
    static select(actor) {
        Request.activateAbility(actor, 60, 0)
        return 1
    }
}
)";
	CHECK(world.Select("Asks", asks) == BehaviourId::NONE);
	CHECK(world.modules.errors.find("makes no requests") != std::string::npos);

	world.modules.errors.clear();
	const char* typo = R"(
import "gameplay" for State
class Selector {
    static select(actor) { State.get(actor, "ia") }
}
)";
	CHECK(world.Select("Typo", typo, 2) == BehaviourId::NONE);
	CHECK(world.modules.errors.find("No value is registered as 'ia'") != std::string::npos);

	world.modules.errors.clear();
	CHECK(world.selectors.Select(static_cast<SelectorId>(2), world.Context()) == BehaviourId::NONE);
	CHECK(world.modules.errors == "");
}

TEST_CASE("A Wren behaviour makes requests into its outbox")
{
	ScriptWorld world;
	const char* source = R"(
import "gameplay" for Request, Ability
class Waving {
    static update(actor) {
        if (!Ability.isActive(actor)) Request.activateAbility(actor, 60, 4)
    }
}
)";
	const BehaviourId waving = static_cast<BehaviourId>(20);
	REQUIRE(world.scripts.LoadBehaviour(world.vm, waving, "Waving", "Waving", source, world.behaviours));
	Outbox outbox;
	REQUIRE(world.behaviours.Run(waving, world.Context(), outbox));
	REQUIRE(outbox.GetCount() == 1);
	const RequestContext authority{world.registry, world.actors, ClientId::SERVER, 5'000'000, nullptr};
	CHECK(world.router.Drain(authority, outbox) == 0);
	CHECK(world.registry.get<AbilityState>(world.entity).Confirmed().ability == WAVE);
	CHECK(world.registry.get<AbilityState>(world.entity).Confirmed().parameter == 4);

	// Playing now, so it asks for nothing.
	world.behaviours.Run(waving, world.Context(5'500'000), outbox);
	CHECK(outbox.GetCount() == 0);
	CHECK(world.modules.errors == "");
}

TEST_CASE("A script that holds data is refused at load, and so is a missing class")
{
	ScriptWorld world;
	const char* stateful = "class Counting {\n static update(actor) { __count = 1 }\n}\n";
	CHECK_FALSE(world.scripts.LoadBehaviour(world.vm, static_cast<BehaviourId>(21), "Counting", "Counting", stateful,
	                                        world.behaviours));
	CHECK_FALSE(world.behaviours.Contains(static_cast<BehaviourId>(21)));
	CHECK_FALSE(world.scripts.LoadSelector(world.vm, static_cast<SelectorId>(3), "Empty", "Selector", "class Other {}",
	                                       world.selectors));
	CHECK(world.selectors.GetCount() == 0);
}

TEST_CASE("A released script does nothing until it is loaded again, under the same registration")
{
	ScriptWorld world;
	const char* source = "class Selector {\n static select(actor) { 6 }\n}\n";
	CHECK(world.Select("Again", source) == static_cast<BehaviourId>(6));
	world.scripts.Release();
	CHECK(world.selectors.Select(static_cast<SelectorId>(1), world.Context()) == BehaviourId::NONE);
	CHECK(world.Select("Again", source) == static_cast<BehaviourId>(6));
	CHECK(world.selectors.GetCount() == 1);
}
