#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <memory>
#include <string>
#include <vector>

#include "Engine/Model/ModelData.h"

// Skeletal posing on ozz-animation. Joints are numbered as in the model's skin (ModelData::joints); the order ozz
// keeps them in stays inside.
namespace Struktur::Model
{
// A model's joint hierarchy and rest pose, built once and shared by its poses.
class Skeleton
{
public:
	Skeleton();
	~Skeleton();
	Skeleton(Skeleton&& other) noexcept;
	Skeleton& operator=(Skeleton&& other) noexcept;

	// False (and `error`) for no joints, repeated names or a hierarchy that loops.
	bool Build(const std::vector<ModelJoint>& joints, std::string& error);
	int JointCount() const;
	// The joint of that name, or -1.
	int Find(const std::string& name) const;

	struct Data;  // defined in Skeleton.cpp
	const Data* GetData() const
	{
		return m_data.get();
	}

private:
	std::unique_ptr<Data> m_data;
};

// One character's pose: local transforms the game changes, and the model-space transforms worked out from them. The
// skeleton must outlive it.
class SkeletonPose
{
public:
	SkeletonPose();
	~SkeletonPose();
	SkeletonPose(SkeletonPose&& other) noexcept;
	SkeletonPose& operator=(SkeletonPose&& other) noexcept;

	// Starts at the rest pose.
	void Initialise(const Skeleton& skeleton);
	// Back to the rest pose.
	void Reset();

	glm::quat GetLocalRotation(int joint) const;
	void SetLocalRotation(int joint, const glm::quat& rotation);
	glm::vec3 GetLocalTranslation(int joint) const;
	void SetLocalTranslation(int joint, const glm::vec3& translation);

	// Works out every model-space transform from the locals. Call after changing locals and before reading.
	// Works out the model-space joints from the locals: all of them, or only `fromJoint` and the joints below it (one turned joint only
	// moves its own branch).
	void UpdateModel(int fromJoint = -1);
	glm::mat4 GetModel(int joint) const;
	glm::vec3 GetModelPosition(int joint) const;
	glm::quat GetModelRotation(int joint) const;
	glm::quat GetRestModelRotation(int joint) const;
	glm::vec3 GetRestModelPosition(int joint) const;
	// Turns a joint to this model-space rotation (its children follow), and updates the model transforms.
	void SetModelRotation(int joint, const glm::quat& rotation);

	// Two-bone IK: turns `start` and `middle` so `end` reaches `target` (model space), the middle joint bending towards
	// `pole` (a model-space direction). `openAxis` is the middle joint's hinge in the rest pose's model space, signed
	// so that a positive turn about it straightens the limb. `soften` below 1 eases off just before full stretch.
	// Updates the model transforms; returns whether the target was in reach.
	bool SolveTwoBone(int start, int middle, int end, const glm::vec3& target, const glm::vec3& pole,
	                  const glm::vec3& openAxis, float weight = 1.0f, float soften = 0.97f);

	// For each joint, the transform from the bind pose to the current one (model transform x inverse bind), as the
	// skinning shader takes them.
	void SkinningMatrices(std::vector<glm::mat4>& out) const;
	// The same, as the top three rows of each matrix (12 floats a joint), for a shader's bone uniforms.
	void SkinningRows(std::vector<float>& out) const;

private:
	struct State;
	std::unique_ptr<State> m_state;
};
}  // namespace Struktur::Model
