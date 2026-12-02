#include "AnimationSystem.h"

#include "Engine/Core/CoreKnowledge.h"
#include "Engine/ECS/Component/Sprite.h"
#include "Engine/ECS/Component/SpriteAnimation.h"
#include "Engine/ECS/EcsKnowledge.h"
#include "Engine/GameContext.h"
#include "Engine/World/World2DKnowledge.h"

void Struktur::System::AnimationSystem::Prepare(GameContext& context)
{
	entt::registry& registry = context.GetRegistry();
	registry.storage<Component::Sprite>();
	registry.storage<Component::SpriteAnimation>();
	registry.storage<Inactive>();
}

Struktur::System::SystemAccess Struktur::System::AnimationSystem::Access() const
{
	return SystemAccess::Worker()
	    .Read<Component::SpriteAnimation, Inactive, Core::TimeSystem>()
	    .Write<Component::Sprite>();
}

void Struktur::System::AnimationSystem::Update(GameContext& context)
{
	entt::registry& registry     = context.GetRegistry();
	Core::TimeSystem& timeSystem = context.GetTimeSystem();
	double gameTime              = timeSystem.scaledTime;

	auto view = registry.view<Component::Sprite, Component::SpriteAnimation>(entt::exclude<Inactive>);
	for (auto [entity, sprite, spriteAnimation] : view.each())
	{
		// get the current animation frame
		float animationTime                               = gameTime - spriteAnimation.animationStartTime;
		Struktur::Animation::SpriteAnimation curAnimation = spriteAnimation.animations[spriteAnimation.curAnimation];
		if (curAnimation.loop)
		{
			animationTime = fmod(animationTime, curAnimation.animationTime);
		}
		else if (animationTime > curAnimation.animationTime)
		{
			animationTime = curAnimation.animationTime;
		}

		int frame = curAnimation.startFrame + (int)std::floor((curAnimation.endFrame - curAnimation.startFrame) *
		                                                      animationTime / curAnimation.animationTime);
		// endFrame is exclusive. A looping clip never reaches animationTime == animationTime (fmod above), but
		// a finished non-looping clip is clamped to exactly that, which would land one frame past the clip.
		if (curAnimation.endFrame > curAnimation.startFrame && frame >= (int)curAnimation.endFrame)
		{
			frame = (int)curAnimation.endFrame - 1;
		}
		sprite.index = frame;
	}
}

void Struktur::System::AnimationSystem::AddAnimation(GameContext& context, entt::entity entity,
                                                     const std::string& animationName,
                                                     const Animation::SpriteAnimation& animation)
{
	entt::registry& registry = context.GetRegistry();
	auto& animationComponent = registry.get<Component::SpriteAnimation>(entity);

	auto it = animationComponent.animations.find(animationName);
	if (it == animationComponent.animations.end())
	{
		animationComponent.animations[animationName] = animation;
	}
	else
	{
		BREAK_MSG("animation already exists");
	}
}

void Struktur::System::AnimationSystem::PlayAnimation(GameContext& context, entt::entity entity,
                                                      const std::string& animationName)
{
	entt::registry& registry = context.GetRegistry();
	auto& animationComponent = registry.get<Component::SpriteAnimation>(entity);

	Core::TimeSystem& timeSystem = context.GetTimeSystem();
	double gameTime              = timeSystem.scaledTime;

	animationComponent.curAnimation       = animationName;
	animationComponent.animationStartTime = gameTime;
}

void Struktur::System::AnimationSystem::PlayAnimationAt(GameContext& context, entt::entity entity,
                                                        const std::string& animationName, float normalizedTime)
{
	entt::registry& registry = context.GetRegistry();
	auto& animationComponent = registry.get<Component::SpriteAnimation>(entity);

	auto it = animationComponent.animations.find(animationName);
	ASSERT_MSG(it != animationComponent.animations.end(), "animation does not exist");

	Core::TimeSystem& timeSystem = context.GetTimeSystem();
	double gameTime              = timeSystem.scaledTime;

	animationComponent.curAnimation       = animationName;
	animationComponent.animationStartTime = gameTime - normalizedTime * it->second.animationTime;
}

bool Struktur::System::AnimationSystem::IsAnimationPlaying(GameContext& context, entt::entity entity,
                                                           const std::string& animationName)
{
	entt::registry& registry = context.GetRegistry();
	auto& animationComponent = registry.get<Component::SpriteAnimation>(entity);

	if (animationComponent.curAnimation != animationName)
	{
		return false;
	}

	Struktur::Animation::SpriteAnimation curAnimation = animationComponent.animations[animationComponent.curAnimation];
	if (curAnimation.loop)
	{
		return true;
	}

	Core::TimeSystem& timeSystem = context.GetTimeSystem();
	double gameTime              = timeSystem.scaledTime;

	float animationTime = gameTime - animationComponent.animationStartTime;
	return animationTime <= curAnimation.animationTime;
}
