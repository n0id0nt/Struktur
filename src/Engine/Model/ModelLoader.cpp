#include "Engine/Model/ModelLoader.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <limits>
#include <vector>

#include "cgltf.h"

namespace Struktur::Model
{
static constexpr size_t MAX_VERTICES = 4u * 1024u * 1024u;
static constexpr size_t MAX_JOINTS   = 255;

// Frees cgltf's data on every way out of ParseModel.
struct GltfData
{
	cgltf_data* data = nullptr;
	~GltfData()
	{
		cgltf_free(data);
	}
};

// The triangles collected for one material's textures, before they're joined into the model's index buffer.
struct PartBuilder
{
	std::string texture;
	std::string emissive;
	int node          = -1;
	float alphaCutoff = 0.0f;
	bool doubleSided  = false;
	std::vector<uint32_t> indices;
};

bool ResolveRelativePath(const std::string& basePath, const std::string& relative, std::string& out)
{
	const size_t slash   = basePath.find_last_of('/');
	std::string combined = slash == std::string::npos ? relative : basePath.substr(0, slash + 1) + relative;
	std::vector<std::string> segments;
	size_t start = 0;
	while (start <= combined.size())
	{
		size_t end = combined.find('/', start);
		if (end == std::string::npos)
		{
			end = combined.size();
		}
		const std::string segment = combined.substr(start, end - start);
		if (segment == "..")
		{
			if (segments.empty())
			{
				return false;
			}
			segments.pop_back();
		}
		else if (!segment.empty() && segment != ".")
		{
			segments.push_back(segment);
		}
		start = end + 1;
	}
	out.clear();
	for (const std::string& segment : segments)
	{
		if (!out.empty())
		{
			out += '/';
		}
		out += segment;
	}
	return !out.empty();
}

// glTF colours are linear; the engine lights and draws colours as stored in textures.
static float LinearToDisplay(float value)
{
	const float clamped = std::clamp(value, 0.0f, 1.0f);
	return clamped <= 0.0031308f ? clamped * 12.92f : 1.055f * std::pow(clamped, 1.0f / 2.4f) - 0.055f;
}

static uint32_t ToByte(float value)
{
	return static_cast<uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

static uint32_t PackColor(const float color[4])
{
	return ToByte(LinearToDisplay(color[0])) | (ToByte(LinearToDisplay(color[1])) << 8) |
	       (ToByte(LinearToDisplay(color[2])) << 16) | (ToByte(color[3]) << 24);
}

// The builder for the textures of a node, added if this is its first primitive.
static PartBuilder& PartFor(std::vector<PartBuilder>& parts, const std::string& texture, const std::string& emissive,
                            int node, float alphaCutoff, bool doubleSided)
{
	for (PartBuilder& part : parts)
	{
		if (part.texture == texture && part.emissive == emissive && part.node == node &&
		    part.alphaCutoff == alphaCutoff && part.doubleSided == doubleSided)
		{
			return part;
		}
	}
	parts.push_back(PartBuilder{texture, emissive, node, alphaCutoff, doubleSided, {}});
	return parts.back();
}

// A vertex's joints and weights, the weights as bytes adding up to exactly 255.
static bool ReadSkin(const cgltf_accessor& joints, const cgltf_accessor& weights, cgltf_size index, size_t jointCount,
                     ModelVertexSkin& out, std::string& error)
{
	cgltf_uint wanted[4] = {0, 0, 0, 0};
	float amounts[4]     = {0.0f, 0.0f, 0.0f, 0.0f};
	cgltf_accessor_read_uint(&joints, index, wanted, 4);
	cgltf_accessor_read_float(&weights, index, amounts, 4);
	const float total = amounts[0] + amounts[1] + amounts[2] + amounts[3];
	if (!(total > 0.0f))
	{
		error = "a vertex isn't weighted to any joint";
		return false;
	}
	int used     = 0;
	int heaviest = 0;
	int bytes[4] = {0, 0, 0, 0};
	for (int slot = 0; slot < 4; ++slot)
	{
		if (wanted[slot] >= jointCount)
		{
			if (amounts[slot] > 0.0f)
			{
				error = "a vertex uses a joint that doesn't exist";
				return false;
			}
			wanted[slot] = 0;
		}
		bytes[slot] = static_cast<int>(std::clamp(amounts[slot] / total, 0.0f, 1.0f) * 255.0f + 0.5f);
		used += bytes[slot];
		if (bytes[slot] > bytes[heaviest])
		{
			heaviest = slot;
		}
	}
	bytes[heaviest] += 255 - used;  // rounding goes to the joint that matters most
	for (int slot = 0; slot < 4; ++slot)
	{
		out.joints[slot]  = static_cast<uint8_t>(wanted[slot]);
		out.weights[slot] = static_cast<uint8_t>(std::clamp(bytes[slot], 0, 255));
	}
	return true;
}

static const cgltf_accessor* FindAttribute(const cgltf_primitive& primitive, cgltf_attribute_type type)
{
	for (cgltf_size index = 0; index < primitive.attributes_count; ++index)
	{
		const cgltf_attribute& attribute = primitive.attributes[index];
		if (attribute.type == type && attribute.index == 0)
		{
			return attribute.data;
		}
	}
	return nullptr;
}

// The path of a material's texture ("" when it has none). False for a texture the engine can't load.
static bool TexturePath(const cgltf_texture* texture, const std::string& path, std::string& out, std::string& error)
{
	out.clear();
	if (!texture || !texture->image)
	{
		return true;
	}
	const char* uri = texture->image->uri;
	if (!uri || std::strncmp(uri, "data:", 5) == 0)
	{
		error = "embedded images aren't supported: textures must be separate files";
		return false;
	}
	std::string decoded(uri);
	decoded.resize(cgltf_decode_uri(decoded.data()));
	if (!ResolveRelativePath(path, decoded, out))
	{
		error = "texture path leaves the asset folder: " + decoded;
		return false;
	}
	return true;
}

// `world` is applied to the vertices; `node` is the node the part belongs to (-1 when flattened). With `jointCount`
// above 0 the primitive must be skinned.
static bool AddPrimitive(const cgltf_primitive& primitive, const glm::mat4& world, int node, size_t jointCount,
                         const std::string& path, std::vector<PartBuilder>& parts, ModelData& out, std::string& error)
{
	if (primitive.type != cgltf_primitive_type_triangles)
	{
		return true;  // points and lines aren't drawn
	}
	const cgltf_accessor* positions = FindAttribute(primitive, cgltf_attribute_type_position);
	if (!positions)
	{
		error = "a mesh has no positions";
		return false;
	}
	const cgltf_accessor* normals = FindAttribute(primitive, cgltf_attribute_type_normal);
	const cgltf_accessor* uvs     = FindAttribute(primitive, cgltf_attribute_type_texcoord);
	const cgltf_accessor* colors  = FindAttribute(primitive, cgltf_attribute_type_color);
	const cgltf_accessor* joints  = FindAttribute(primitive, cgltf_attribute_type_joints);
	const cgltf_accessor* weights = FindAttribute(primitive, cgltf_attribute_type_weights);
	if (jointCount > 0 &&
	    (!joints || !weights || joints->count != positions->count || weights->count != positions->count))
	{
		error = "a mesh of a skinned model has no joints and weights";
		return false;
	}
	if (out.vertices.size() + positions->count > MAX_VERTICES)
	{
		error = "too many vertices";
		return false;
	}

	const cgltf_material* material = primitive.material;
	std::string texture;
	std::string emissive;
	if (material &&
	    ((material->has_pbr_metallic_roughness &&
	      !TexturePath(material->pbr_metallic_roughness.base_color_texture.texture, path, texture, error)) ||
	     !TexturePath(material->emissive_texture.texture, path, emissive, error)))
	{
		return false;
	}
	float factor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
	if (primitive.material && primitive.material->has_pbr_metallic_roughness)
	{
		std::memcpy(factor, primitive.material->pbr_metallic_roughness.base_color_factor, sizeof(factor));
	}

	const glm::mat3 normalMatrix = glm::inverseTranspose(glm::mat3(world));
	const uint32_t base          = static_cast<uint32_t>(out.vertices.size());
	for (cgltf_size index = 0; index < positions->count; ++index)
	{
		float position[3] = {0.0f, 0.0f, 0.0f};
		float normal[3]   = {0.0f, 1.0f, 0.0f};
		float uv[2]       = {0.0f, 0.0f};
		float color[4]    = {1.0f, 1.0f, 1.0f, 1.0f};
		cgltf_accessor_read_float(positions, index, position, 3);
		if (normals)
		{
			cgltf_accessor_read_float(normals, index, normal, 3);
		}
		if (uvs)
		{
			cgltf_accessor_read_float(uvs, index, uv, 2);
		}
		if (colors)
		{
			cgltf_accessor_read_float(colors, index, color, cgltf_num_components(colors->type));
		}
		for (int channel = 0; channel < 4; ++channel)
		{
			color[channel] *= factor[channel];
		}
		const glm::vec3 placed = glm::vec3(world * glm::vec4(position[0], position[1], position[2], 1.0f));
		glm::vec3 turned       = normalMatrix * glm::vec3(normal[0], normal[1], normal[2]);
		turned                 = glm::length(turned) > 0.0f ? glm::normalize(turned) : glm::vec3(0.0f, 1.0f, 0.0f);
		if (jointCount > 0)
		{
			ModelVertexSkin skin{};
			if (!ReadSkin(*joints, *weights, index, jointCount, skin, error))
			{
				return false;
			}
			out.skin.push_back(skin);
		}
		out.vertices.push_back(ModelVertex{
		    {placed.x, placed.y, placed.z}, {turned.x, turned.y, turned.z}, {uv[0], uv[1]}, PackColor(color)});
	}

	const float alphaCutoff = material && material->alpha_mode == cgltf_alpha_mode_mask ? material->alpha_cutoff : 0.0f;
	PartBuilder& part       = PartFor(parts, texture, emissive, node, alphaCutoff, material && material->double_sided);
	const cgltf_size count = primitive.indices ? primitive.indices->count : positions->count;
	const bool mirrored    = glm::determinant(glm::mat3(world)) < 0.0f;
	for (cgltf_size corner = 0; corner + 2 < count; corner += 3)
	{
		uint32_t triangle[3];
		for (int offset = 0; offset < 3; ++offset)
		{
			const cgltf_size index =
			    primitive.indices ? cgltf_accessor_read_index(primitive.indices, corner + offset) : corner + offset;
			if (index >= positions->count)
			{
				error = "a triangle uses a vertex that doesn't exist";
				return false;
			}
			triangle[offset] = base + static_cast<uint32_t>(index);
		}
		// A mirroring transform turns triangles inside out.
		if (mirrored)
		{
			std::swap(triangle[1], triangle[2]);
		}
		part.indices.insert(part.indices.end(), triangle, triangle + 3);
	}
	return true;
}

// Appends `node` and everything under it, so a parent always comes before its children.
static void AddNode(const cgltf_node& node, int parent, std::vector<const cgltf_node*>& order, ModelData& out)
{
	ModelNode added;
	added.name   = node.name ? node.name : "";
	added.parent = parent;
	cgltf_node_transform_local(&node, added.local);
	const int index = static_cast<int>(out.nodes.size());
	out.nodes.push_back(added);
	order.push_back(&node);
	for (cgltf_size child = 0; child < node.children_count; ++child)
	{
		AddNode(*node.children[child], index, order, out);
	}
}

static glm::mat4 WorldOf(const cgltf_node& node)
{
	float matrix[16];
	cgltf_node_transform_world(&node, matrix);
	return glm::make_mat4(matrix);
}

// The skin's joints, each relative to the nearest joint above it (anything between, such as an armature node, is
// folded in).
static bool ReadJoints(const cgltf_skin& skin, ModelData& out, std::string& error)
{
	if (skin.joints_count == 0 || skin.joints_count > MAX_JOINTS)
	{
		error = "the skin has no joints, or more than 255";
		return false;
	}
	if (skin.inverse_bind_matrices && skin.inverse_bind_matrices->count < skin.joints_count)
	{
		error = "the skin has too few inverse bind matrices";
		return false;
	}
	for (cgltf_size index = 0; index < skin.joints_count; ++index)
	{
		const cgltf_node& node = *skin.joints[index];
		ModelJoint joint;
		joint.name = node.name ? node.name : "";
		for (const cgltf_node* above = node.parent; above && joint.parent < 0; above = above->parent)
		{
			for (cgltf_size candidate = 0; candidate < skin.joints_count; ++candidate)
			{
				if (skin.joints[candidate] == above)
				{
					joint.parent = static_cast<int>(candidate);
					break;
				}
			}
		}
		glm::mat4 local = WorldOf(node);
		if (joint.parent >= 0)
		{
			local = glm::inverse(WorldOf(*skin.joints[joint.parent])) * local;
		}
		glm::mat3 axes(local);
		for (int column = 0; column < 3; ++column)
		{
			joint.scale[column] = glm::length(axes[column]);
			if (!(joint.scale[column] > 0.0f))
			{
				error = "a joint is scaled to nothing";
				return false;
			}
			axes[column] /= joint.scale[column];
			joint.translation[column] = local[3][column];
		}
		const glm::quat rotation = glm::normalize(glm::quat_cast(axes));
		joint.rotation[0]        = rotation.x;
		joint.rotation[1]        = rotation.y;
		joint.rotation[2]        = rotation.z;
		joint.rotation[3]        = rotation.w;
		if (skin.inverse_bind_matrices)
		{
			cgltf_accessor_read_float(skin.inverse_bind_matrices, index, joint.inverseBind, 16);
		}
		out.joints.push_back(joint);
	}
	return true;
}

bool ParseModel(const uint8_t* data, size_t size, const std::string& path, ModelData& out, std::string& error,
                ModelStructure structure)
{
	out = ModelData();
	cgltf_options options{};
	GltfData gltf;
	if (!data || cgltf_parse(&options, data, size, &gltf.data) != cgltf_result_success)
	{
		error = "not a readable glTF file";
		return false;
	}
	if (gltf.data->file_type != cgltf_file_type_glb)
	{
		error = "not a glTF binary (.glb)";
		return false;
	}
	for (cgltf_size index = 0; index < gltf.data->buffers_count; ++index)
	{
		if (gltf.data->buffers[index].uri)
		{
			error = "external buffers aren't supported";
			return false;
		}
	}
	if (cgltf_load_buffers(&options, gltf.data, nullptr) != cgltf_result_success ||
	    cgltf_validate(gltf.data) != cgltf_result_success)
	{
		error = "the file's buffers are incomplete or invalid";
		return false;
	}

	std::vector<PartBuilder> parts;
	// Every node, parents first.
	std::vector<const cgltf_node*> order;
	for (cgltf_size index = 0; index < gltf.data->nodes_count; ++index)
	{
		const cgltf_node& node = gltf.data->nodes[index];
		if (node.parent)
		{
			continue;
		}
		if (out.extras.empty() && node.extras.data)
		{
			out.extras = node.extras.data;
		}
		AddNode(node, -1, order, out);
	}
	const bool keepNodes = structure == ModelStructure::NODES;
	const bool skinned   = structure == ModelStructure::SKINNED;
	if (skinned)
	{
		if (gltf.data->skins_count != 1)
		{
			error = "a skinned model needs exactly one skin";
			return false;
		}
		if (!ReadJoints(gltf.data->skins[0], out, error))
		{
			return false;
		}
	}
	for (size_t index = 0; index < order.size(); ++index)
	{
		const cgltf_node& node = *order[index];
		if (!node.mesh)
		{
			continue;
		}
		if (skinned && !node.skin)
		{
			continue;  // a skinned model draws only what the skeleton moves
		}
		// Skinned vertices are placed by their joints alone (the glTF rule): the node's own transform doesn't apply.
		const glm::mat4 world = keepNodes || skinned ? glm::mat4(1.0f) : WorldOf(node);
		for (cgltf_size primitive = 0; primitive < node.mesh->primitives_count; ++primitive)
		{
			if (!AddPrimitive(node.mesh->primitives[primitive], world, keepNodes ? static_cast<int>(index) : -1,
			                  out.joints.size(), path, parts, out, error))
			{
				return false;
			}
		}
	}
	for (PartBuilder& builder : parts)
	{
		if (builder.indices.empty())
		{
			continue;
		}
		out.parts.push_back(ModelPart{static_cast<uint32_t>(out.indices.size()),
		                              static_cast<uint32_t>(builder.indices.size()), builder.texture, builder.node,
		                              builder.emissive, builder.alphaCutoff, builder.doubleSided});
		out.indices.insert(out.indices.end(), builder.indices.begin(), builder.indices.end());
	}
	if (out.parts.empty())
	{
		error = "no triangles";
		return false;
	}

	for (int axis = 0; axis < 3; ++axis)
	{
		out.boundsMin[axis] = std::numeric_limits<float>::max();
		out.boundsMax[axis] = std::numeric_limits<float>::lowest();
	}
	// The rest pose, wherever the vertices are kept.
	for (const ModelPart& part : out.parts)
	{
		const glm::mat4 world = part.node >= 0 ? WorldOf(*order[static_cast<size_t>(part.node)]) : glm::mat4(1.0f);
		for (uint32_t index = part.firstIndex; index < part.firstIndex + part.indexCount; ++index)
		{
			const float* position  = out.vertices[out.indices[index]].position;
			const glm::vec3 placed = glm::vec3(world * glm::vec4(position[0], position[1], position[2], 1.0f));
			for (int axis = 0; axis < 3; ++axis)
			{
				out.boundsMin[axis] = std::min(out.boundsMin[axis], placed[axis]);
				out.boundsMax[axis] = std::max(out.boundsMax[axis], placed[axis]);
			}
		}
	}
	if (!keepNodes)
	{
		out.nodes.clear();
	}
	return true;
}
}  // namespace Struktur::Model
