#include "Engine/Model/Skeleton.h"

#include <algorithm>
#include <glm/gtc/type_ptr.hpp>
#include <set>

#include "ozz/animation/offline/raw_skeleton.h"
#include "ozz/animation/offline/skeleton_builder.h"
#include "ozz/animation/runtime/ik_two_bone_job.h"
#include "ozz/animation/runtime/local_to_model_job.h"
#include "ozz/animation/runtime/skeleton.h"
#include "ozz/base/maths/simd_math.h"
#include "ozz/base/maths/simd_quaternion.h"
#include "ozz/base/maths/soa_transform.h"
#include "ozz/base/memory/unique_ptr.h"
#include "ozz/base/span.h"

namespace Struktur::Model
{
struct JointTransform
{
	glm::vec3 translation{0.0f};
	glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
	glm::vec3 scale{1.0f};
};

struct Skeleton::Data
{
	ozz::unique_ptr<ozz::animation::Skeleton> runtime;
	std::vector<std::string> names;
	std::vector<JointTransform> rest;
	std::vector<glm::mat4> inverseBind;
	std::vector<int> toRuntime;  // our joint -> ozz joint
	std::vector<int> parents;    // our numbering
	std::vector<glm::mat4> restModel;
};

struct SkeletonPose::State
{
	const Skeleton::Data* skeleton = nullptr;
	std::vector<JointTransform> locals;
	std::vector<ozz::math::SoaTransform> packed;
	std::vector<ozz::math::Float4x4> models;  // ozz numbering
	std::vector<int> ordered;                 // for each ozz slot (four to a group) our joint, or -1: fixed, so worked out once
};

static glm::mat4 ToGlm(const ozz::math::Float4x4& matrix)
{
	glm::mat4 result;
	for (int column = 0; column < 4; ++column)
	{
		ozz::math::StorePtrU(matrix.cols[column], glm::value_ptr(result) + column * 4);
	}
	return result;
}

// The rotation of a transform, leaving out its scale.
static glm::quat RotationOf(const glm::mat4& matrix)
{
	glm::mat3 axes(matrix);
	for (int column = 0; column < 3; ++column)
	{
		const float length = glm::length(axes[column]);
		axes[column]       = length > 0.0f ? axes[column] / length : glm::vec3(column == 0, column == 1, column == 2);
	}
	return glm::normalize(glm::quat_cast(axes));
}

static ozz::math::Transform ToOzz(const JointTransform& joint)
{
	ozz::math::Transform transform;
	transform.translation = ozz::math::Float3(joint.translation.x, joint.translation.y, joint.translation.z);
	transform.rotation = ozz::math::Quaternion(joint.rotation.x, joint.rotation.y, joint.rotation.z, joint.rotation.w);
	transform.scale    = ozz::math::Float3(joint.scale.x, joint.scale.y, joint.scale.z);
	return transform;
}

static void AddRawJoint(const Skeleton::Data& data, int joint, ozz::animation::offline::RawSkeleton::Joint& raw)
{
	raw.name      = data.names[static_cast<size_t>(joint)].c_str();
	raw.transform = ToOzz(data.rest[static_cast<size_t>(joint)]);
	for (size_t child = 0; child < data.parents.size(); ++child)
	{
		if (data.parents[child] == joint)
		{
			raw.children.resize(raw.children.size() + 1);
			AddRawJoint(data, static_cast<int>(child), raw.children.back());
		}
	}
}

// Four joints at a time, as ozz reads them; spare slots at the end are identities.
static void Pack(const Skeleton::Data& data, const std::vector<JointTransform>& locals, const std::vector<int>& ordered,
                 std::vector<ozz::math::SoaTransform>& packed)
{
	packed.resize(static_cast<size_t>(data.runtime->num_soa_joints()));
	const JointTransform identity;
	for (size_t group = 0; group < packed.size(); ++group)
	{
		float values[10][4];
		for (size_t lane = 0; lane < 4; ++lane)
		{
			const int ours              = ordered[group * 4 + lane];
			const JointTransform& joint = ours >= 0 ? locals[static_cast<size_t>(ours)] : identity;
			const float parts[10] = {joint.translation.x, joint.translation.y, joint.translation.z, joint.rotation.x,
			                         joint.rotation.y,    joint.rotation.z,    joint.rotation.w,    joint.scale.x,
			                         joint.scale.y,       joint.scale.z};
			for (int part = 0; part < 10; ++part)
			{
				values[part][lane] = parts[part];
			}
		}
		ozz::math::SoaTransform& soa = packed[group];
		soa.translation.x            = ozz::math::simd_float4::LoadPtrU(values[0]);
		soa.translation.y            = ozz::math::simd_float4::LoadPtrU(values[1]);
		soa.translation.z            = ozz::math::simd_float4::LoadPtrU(values[2]);
		soa.rotation.x               = ozz::math::simd_float4::LoadPtrU(values[3]);
		soa.rotation.y               = ozz::math::simd_float4::LoadPtrU(values[4]);
		soa.rotation.z               = ozz::math::simd_float4::LoadPtrU(values[5]);
		soa.rotation.w               = ozz::math::simd_float4::LoadPtrU(values[6]);
		soa.scale.x                  = ozz::math::simd_float4::LoadPtrU(values[7]);
		soa.scale.y                  = ozz::math::simd_float4::LoadPtrU(values[8]);
		soa.scale.z                  = ozz::math::simd_float4::LoadPtrU(values[9]);
	}
}

Skeleton::Skeleton()                                     = default;
Skeleton::~Skeleton()                                    = default;
Skeleton::Skeleton(Skeleton&& other) noexcept            = default;
Skeleton& Skeleton::operator=(Skeleton&& other) noexcept = default;

bool Skeleton::Build(const std::vector<ModelJoint>& joints, std::string& error)
{
	m_data.reset();
	if (joints.empty() || joints.size() > static_cast<size_t>(ozz::animation::Skeleton::kMaxJoints))
	{
		error = "no joints, or too many";
		return false;
	}
	auto data = std::make_unique<Data>();
	std::set<std::string> seen;
	for (const ModelJoint& joint : joints)
	{
		if (joint.name.empty() || !seen.insert(joint.name).second)
		{
			error = "joints need names of their own ('" + joint.name + "')";
			return false;
		}
		JointTransform rest;
		rest.translation = glm::make_vec3(joint.translation);
		rest.rotation    = glm::quat(joint.rotation[3], joint.rotation[0], joint.rotation[1], joint.rotation[2]);
		rest.scale       = glm::make_vec3(joint.scale);
		data->names.push_back(joint.name);
		data->rest.push_back(rest);
		data->parents.push_back(joint.parent);
		data->inverseBind.push_back(glm::make_mat4(joint.inverseBind));
	}
	// Every joint must lead up to a root.
	for (size_t joint = 0; joint < joints.size(); ++joint)
	{
		int parent   = data->parents[joint];
		size_t steps = 0;
		while (parent >= 0)
		{
			if (parent >= static_cast<int>(joints.size()) || ++steps > joints.size())
			{
				error = "the joint hierarchy is broken at '" + data->names[joint] + "'";
				return false;
			}
			parent = data->parents[static_cast<size_t>(parent)];
		}
	}

	ozz::animation::offline::RawSkeleton raw;
	for (size_t joint = 0; joint < joints.size(); ++joint)
	{
		if (data->parents[joint] < 0)
		{
			raw.roots.resize(raw.roots.size() + 1);
			AddRawJoint(*data, static_cast<int>(joint), raw.roots.back());
		}
	}
	const ozz::animation::offline::SkeletonBuilder builder;
	data->runtime = builder(raw);
	if (!data->runtime)
	{
		error = "ozz couldn't build the skeleton";
		return false;
	}
	data->toRuntime.assign(joints.size(), 0);
	for (int index = 0; index < data->runtime->num_joints(); ++index)
	{
		const std::string name = data->runtime->joint_names()[static_cast<size_t>(index)];
		const auto found       = std::find(data->names.begin(), data->names.end(), name);
		data->toRuntime[static_cast<size_t>(found - data->names.begin())] = index;
	}
	m_data = std::move(data);

	SkeletonPose rest;
	rest.Initialise(*this);
	for (int joint = 0; joint < JointCount(); ++joint)
	{
		m_data->restModel.push_back(rest.GetModel(joint));
	}
	return true;
}

int Skeleton::JointCount() const
{
	return m_data ? static_cast<int>(m_data->names.size()) : 0;
}

int Skeleton::Find(const std::string& name) const
{
	for (int joint = 0; joint < JointCount(); ++joint)
	{
		if (m_data->names[static_cast<size_t>(joint)] == name)
		{
			return joint;
		}
	}
	return -1;
}

SkeletonPose::SkeletonPose()                                         = default;
SkeletonPose::~SkeletonPose()                                        = default;
SkeletonPose::SkeletonPose(SkeletonPose&& other) noexcept            = default;
SkeletonPose& SkeletonPose::operator=(SkeletonPose&& other) noexcept = default;

void SkeletonPose::Initialise(const Skeleton& skeleton)
{
	m_state           = std::make_unique<State>();
	m_state->skeleton = skeleton.GetData();
	m_state->models.resize(static_cast<size_t>(m_state->skeleton->runtime->num_joints()));
	m_state->ordered.assign(static_cast<size_t>(m_state->skeleton->runtime->num_soa_joints()) * 4, -1);
	for (size_t joint = 0; joint < m_state->skeleton->rest.size(); ++joint)
	{
		m_state->ordered[static_cast<size_t>(m_state->skeleton->toRuntime[joint])] = static_cast<int>(joint);
	}
	Reset();
}

void SkeletonPose::Reset()
{
	m_state->locals = m_state->skeleton->rest;
	UpdateModel();
}

glm::quat SkeletonPose::GetLocalRotation(int joint) const
{
	return m_state->locals[static_cast<size_t>(joint)].rotation;
}

void SkeletonPose::SetLocalRotation(int joint, const glm::quat& rotation)
{
	m_state->locals[static_cast<size_t>(joint)].rotation = glm::normalize(rotation);
}

glm::vec3 SkeletonPose::GetLocalTranslation(int joint) const
{
	return m_state->locals[static_cast<size_t>(joint)].translation;
}

void SkeletonPose::SetLocalTranslation(int joint, const glm::vec3& translation)
{
	m_state->locals[static_cast<size_t>(joint)].translation = translation;
}

void SkeletonPose::UpdateModel(int fromJoint)
{
	Pack(*m_state->skeleton, m_state->locals, m_state->ordered, m_state->packed);
	ozz::animation::LocalToModelJob job;
	job.skeleton = m_state->skeleton->runtime.get();
	job.input    = ozz::make_span(m_state->packed);
	job.output   = ozz::make_span(m_state->models);
	if (fromJoint >= 0)
	{
		job.from = m_state->skeleton->toRuntime[static_cast<size_t>(fromJoint)];
	}
	job.Run();
}

glm::mat4 SkeletonPose::GetModel(int joint) const
{
	return ToGlm(m_state->models[static_cast<size_t>(m_state->skeleton->toRuntime[static_cast<size_t>(joint)])]);
}

glm::vec3 SkeletonPose::GetModelPosition(int joint) const
{
	return glm::vec3(GetModel(joint)[3]);
}

glm::quat SkeletonPose::GetModelRotation(int joint) const
{
	return RotationOf(GetModel(joint));
}

glm::quat SkeletonPose::GetRestModelRotation(int joint) const
{
	return RotationOf(m_state->skeleton->restModel[static_cast<size_t>(joint)]);
}

glm::vec3 SkeletonPose::GetRestModelPosition(int joint) const
{
	return glm::vec3(m_state->skeleton->restModel[static_cast<size_t>(joint)][3]);
}

void SkeletonPose::SetModelRotation(int joint, const glm::quat& rotation)
{
	const int parent      = m_state->skeleton->parents[static_cast<size_t>(joint)];
	const glm::quat above = parent >= 0 ? GetModelRotation(parent) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
	SetLocalRotation(joint, glm::inverse(above) * rotation);
	UpdateModel(joint);
}

bool SkeletonPose::SolveTwoBone(int start, int middle, int end, const glm::vec3& target, const glm::vec3& pole,
                                const glm::vec3& openAxis, float weight, float soften)
{
	const Skeleton::Data& skeleton = *m_state->skeleton;
	const glm::vec3 hinge          = glm::normalize(glm::inverse(GetRestModelRotation(middle)) * openAxis);
	const float targetValues[4]    = {target.x, target.y, target.z, 0.0f};
	const float poleValues[4]      = {pole.x, pole.y, pole.z, 0.0f};
	const float hingeValues[4]     = {hinge.x, hinge.y, hinge.z, 0.0f};
	ozz::math::SimdQuaternion startTurn;
	ozz::math::SimdQuaternion middleTurn;
	bool reached = false;
	ozz::animation::IKTwoBoneJob job;
	job.target                 = ozz::math::simd_float4::LoadPtrU(targetValues);
	job.pole_vector            = ozz::math::simd_float4::LoadPtrU(poleValues);
	job.mid_axis               = ozz::math::simd_float4::LoadPtrU(hingeValues);
	job.weight                 = std::clamp(weight, 0.0f, 1.0f);
	job.soften                 = std::clamp(soften, 0.0f, 1.0f);
	job.start_joint            = &m_state->models[static_cast<size_t>(skeleton.toRuntime[static_cast<size_t>(start)])];
	job.mid_joint              = &m_state->models[static_cast<size_t>(skeleton.toRuntime[static_cast<size_t>(middle)])];
	job.end_joint              = &m_state->models[static_cast<size_t>(skeleton.toRuntime[static_cast<size_t>(end)])];
	job.start_joint_correction = &startTurn;
	job.mid_joint_correction   = &middleTurn;
	job.reached                = &reached;
	if (!job.Run())
	{
		return false;
	}
	const int joints[2]                     = {start, middle};
	const ozz::math::SimdQuaternion turn[2] = {startTurn, middleTurn};
	for (int index = 0; index < 2; ++index)
	{
		float values[4];
		ozz::math::StorePtrU(turn[index].xyzw, values);
		SetLocalRotation(joints[index],
		                 GetLocalRotation(joints[index]) * glm::quat(values[3], values[0], values[1], values[2]));
	}
	UpdateModel(start);
	return reached;
}

void SkeletonPose::SkinningMatrices(std::vector<glm::mat4>& out) const
{
	const size_t count = m_state->skeleton->names.size();
	out.resize(count);
	for (size_t joint = 0; joint < count; ++joint)
	{
		out[joint] = GetModel(static_cast<int>(joint)) * m_state->skeleton->inverseBind[joint];
	}
}

void SkeletonPose::SkinningRows(std::vector<float>& out) const
{
	const size_t count = m_state->skeleton->names.size();
	out.resize(count * 12);
	for (size_t joint = 0; joint < count; ++joint)
	{
		const glm::mat4 matrix = GetModel(static_cast<int>(joint)) * m_state->skeleton->inverseBind[joint];
		for (int row = 0; row < 3; ++row)
		{
			for (int column = 0; column < 4; ++column)
			{
				out[joint * 12 + static_cast<size_t>(row) * 4 + static_cast<size_t>(column)] = matrix[column][row];
			}
		}
	}
}
}  // namespace Struktur::Model
