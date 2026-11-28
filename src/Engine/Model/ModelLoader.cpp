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

// Frees cgltf's data on every way out of ParseModel.
struct GltfData
{
	cgltf_data* data = nullptr;
	~GltfData()
	{
		cgltf_free(data);
	}
};

// The triangles collected for one texture, before they're joined into the model's index buffer.
struct PartBuilder
{
	std::string texture;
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

// The builder for a texture, added if this is its first primitive.
static PartBuilder& PartFor(std::vector<PartBuilder>& parts, const std::string& texture)
{
	for (PartBuilder& part : parts)
	{
		if (part.texture == texture)
		{
			return part;
		}
	}
	parts.push_back(PartBuilder{texture, {}});
	return parts.back();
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

// The texture path of a material ("" when it has none). False for a texture the engine can't load.
static bool TexturePath(const cgltf_material* material, const std::string& path, std::string& out, std::string& error)
{
	out.clear();
	if (!material || !material->has_pbr_metallic_roughness)
	{
		return true;
	}
	const cgltf_texture* texture = material->pbr_metallic_roughness.base_color_texture.texture;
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

static bool AddPrimitive(const cgltf_primitive& primitive, const glm::mat4& world, const std::string& path,
                         std::vector<PartBuilder>& parts, ModelData& out, std::string& error)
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
	if (out.vertices.size() + positions->count > MAX_VERTICES)
	{
		error = "too many vertices";
		return false;
	}

	std::string texture;
	if (!TexturePath(primitive.material, path, texture, error))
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
		out.vertices.push_back(ModelVertex{
		    {placed.x, placed.y, placed.z}, {turned.x, turned.y, turned.z}, {uv[0], uv[1]}, PackColor(color)});
	}

	PartBuilder& part      = PartFor(parts, texture);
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

bool ParseModel(const uint8_t* data, size_t size, const std::string& path, ModelData& out, std::string& error)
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
	for (cgltf_size index = 0; index < gltf.data->nodes_count; ++index)
	{
		const cgltf_node& node = gltf.data->nodes[index];
		if (!node.parent && out.extras.empty() && node.extras.data)
		{
			out.extras = node.extras.data;
		}
		if (!node.mesh)
		{
			continue;
		}
		float matrix[16];
		cgltf_node_transform_world(&node, matrix);
		const glm::mat4 world = glm::make_mat4(matrix);
		for (cgltf_size primitive = 0; primitive < node.mesh->primitives_count; ++primitive)
		{
			if (!AddPrimitive(node.mesh->primitives[primitive], world, path, parts, out, error))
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
		                              static_cast<uint32_t>(builder.indices.size()), builder.texture});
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
	for (const ModelVertex& vertex : out.vertices)
	{
		for (int axis = 0; axis < 3; ++axis)
		{
			out.boundsMin[axis] = std::min(out.boundsMin[axis], vertex.position[axis]);
			out.boundsMax[axis] = std::max(out.boundsMax[axis], vertex.position[axis]);
		}
	}
	return true;
}
}  // namespace Struktur::Model
