#include "scene_view.h"
#include <algorithm>
#include <limits>

namespace gltf_viewer {
namespace {
using namespace ice::render;

/// Keep the texture coordinates which the material's base color selects.
colored_mesh_data mesh_description(const ice::assets::scene_primitive &primitive, int uv_set) {
	colored_mesh_data result;
	result.indices = primitive.indices;
	result.vertices.reserve(primitive.vertices.size());
	for (const auto &source : primitive.vertices) {
		mesh_vertex_color vertex;
		std::copy_n(source.position, 3, vertex.position.begin());
		std::copy_n(source.normal, 3, vertex.normal.begin());
		std::copy_n(source.uv[uv_set], 2, vertex.uv.begin());
		std::copy_n(source.color, 4, vertex.color.begin());
		result.vertices.push_back(vertex);
	}
	return result;
}
/// Translate a glTF sampler address token for the shader.
float address_mode(int token) {
	constexpr int clamp_to_edge = 33071, mirrored_repeat = 33648;
	return token == clamp_to_edge ? 1.f : token == mirrored_repeat ? 2.f : 0.f;
}
/// Local center of the vertex bounds, used only to order transparent draws.
ice::math::vec3 local_center(const ice::assets::scene_primitive &primitive) {
	ice::math::vec3 low(std::numeric_limits<float>::max()), high(-low);
	for (const auto &vertex : primitive.vertices) {
		const ice::math::vec3 point(vertex.position[0], vertex.position[1], vertex.position[2]);
		low  = glm::min(low, point);
		high = glm::max(high, point);
	}
	return (low + high) * .5f;
}
} // namespace

ice::expected<std::unique_ptr<scene_view>, diagnostic>
scene_view::create(device &device, const ice::assets::scene_asset &scene,
                   const ice::io::resource_resolver &resolver, const std::string &shader_uri) {
	std::unique_ptr<scene_view> view(new scene_view);
	const shader_source         source{shader_uri, "vertex_main", "fragment_main"};
	pipeline_options            options;
	options.vertices         = vertex_layout::position_normal_uv_color;
	options.depth_test       = true;
	options.depth_write      = true;
	options.sampled_bindings = 1;
	auto solid               = device.prepare_pipeline(resolver, source, options);
	if (!solid)
		return ice::unexpected(solid.error());
	view->solid_ = std::move(*solid);
	// Transparent surfaces are hidden by solid ones but never hide each other.
	options.depth_write = false;
	options.alpha_blend = true;
	auto blended        = device.prepare_pipeline(resolver, source, options);
	if (!blended)
		return ice::unexpected(blended.error());
	view->blended_ = std::move(*blended);
	auto white     = device.create_texture({1, 1, {255, 255, 255, 255}});
	if (!white)
		return ice::unexpected(white.error());
	view->white_ = std::move(*white);
	for (const auto &image : scene.images) {
		auto uploaded = device.create_texture({image.width, image.height, image.rgba});
		if (!uploaded)
			return ice::unexpected(diagnostic{image.name + ": " + uploaded.error().message});
		view->images_.push_back(std::move(*uploaded));
	}
	for (const auto &primitive : scene.primitives) {
		const auto &map      = scene.materials[primitive.material].base_color_map;
		auto        uploaded = device.create_mesh(mesh_description(primitive, map.uv_set));
		if (!uploaded)
			return ice::unexpected(uploaded.error());
		view->meshes_.push_back(std::move(*uploaded));
	}
	for (const auto &placed : scene.instances) {
		const auto &primitive = scene.primitives[placed.primitive];
		const auto &material  = scene.materials[primitive.material];
		const auto &world     = scene.nodes[placed.node].world;
		instance    drawn;
		drawn.primitive = placed.primitive;
		drawn.blended   = material.alpha_mode == ice::assets::alpha_mode::blend;
		drawn.center    = ice::math::vec3(world * ice::math::vec4(local_center(primitive), 1));
		auto &uniforms  = drawn.uniforms;
		uniforms.model  = world;
		std::copy_n(material.base_color, 4, &uniforms.base_color[0]);
		uniforms.material   = {float(material.unlit), float(material.alpha_mode),
		                       material.alpha_cutoff, float(material.double_sided)};
		uniforms.sampling.z = float(glm::determinant(glm::mat3(world)) < 0);
		if (material.base_color_map.texture >= 0) {
			const auto &texture = scene.textures[std::size_t(material.base_color_map.texture)];
			drawn.image         = texture.image;
			uniforms.sampling.x = address_mode(texture.wrap_s);
			uniforms.sampling.y = address_mode(texture.wrap_t);
		}
		view->instances_.push_back(drawn);
	}
	// Solid surfaces keep this order; prepare() only reorders the blended tail.
	std::stable_partition(view->instances_.begin(), view->instances_.end(),
	                      [](const instance &item) { return !item.blended; });
	return view;
}

std::span<const draw_item> scene_view::prepare(const camera_view &camera) {
	const auto first = std::find_if(instances_.begin(), instances_.end(),
	                                [](const instance &item) { return item.blended; });
	std::stable_sort(first, instances_.end(), [&](const instance &left, const instance &right) {
		return glm::dot(left.center - camera.eye, camera.forward) >
		       glm::dot(right.center - camera.eye, camera.forward);
	});
	const auto view_projection = camera.projection * camera.view;
	draws_.clear();
	for (auto &item : instances_) {
		item.uniforms.clip = view_projection * item.uniforms.model;
		draw_item draw;
		draw.pipeline          = item.blended ? blended_.get() : solid_.get();
		draw.geometry          = meshes_[item.primitive].get();
		draw.uniforms          = std::as_bytes(std::span(&item.uniforms, 1));
		draw.sampled_images[0] = item.image >= 0 ? images_[std::size_t(item.image)].get()
		                                         : white_.get();
		draws_.push_back(draw);
	}
	return draws_;
}
} // namespace gltf_viewer
