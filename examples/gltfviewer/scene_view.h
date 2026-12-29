#pragma once

#include "ice/assets/scene_asset.h"
#include "ice/render/camera.h"
#include "ice/render/device.h"
#include <memory>
#include <string>
#include <vector>

namespace gltf_viewer {
/// Uniform bytes of one draw, matching the std140 block in scene.glsl.
struct draw_uniforms {
	/// Camera-to-clip and local-to-world transforms.
	ice::math::mat4 clip{1}, model{1};
	/// Linear RGBA material factor.
	ice::math::vec4 base_color{1};
	/// Unlit, alpha mode (0 opaque, 1 mask, 2 blend), alpha cutoff, double sided.
	ice::math::vec4 material{0};
	/// S/T address mode (0 repeat, 1 clamp, 2 mirror), mirrored transform, unused.
	ice::math::vec4 sampling{0};
};
/// GPU resources of one imported scene, drawn at its authored rest pose. Keep the device alive for
/// as long as this object. Use it on the render thread only.
///
/// It draws base color, vertex color, alpha masks and sorted transparency. Metallic/roughness,
/// normal, occlusion and emissive maps, skins and animation are left out of this small example.
class scene_view {
public:
	/// Upload every mesh and image of the scene and prepare both pipelines. The scene is only read
	/// during this call. The resolver must supply shader_uri. Failure returns a diagnostic.
	static ice::expected<std::unique_ptr<scene_view>, ice::render::diagnostic>
	create(ice::render::device &device, const ice::assets::scene_asset &scene,
	       const ice::io::resource_resolver &resolver, const std::string &shader_uri);
	/// Order the draws for a zero-to-one camera: solid surfaces first, then blended ones from far
	/// to near. The returned items borrow storage which stays valid until the next call.
	std::span<const ice::render::draw_item> prepare(const ice::render::camera_view &camera);

private:
	struct instance {
		unsigned        primitive = 0;
		int             image     = -1;
		bool            blended   = false;
		ice::math::vec3 center{0};
		draw_uniforms   uniforms;
	};
	scene_view() = default;
	std::unique_ptr<ice::render::pipeline>             solid_, blended_;
	std::unique_ptr<ice::render::texture>              white_;
	std::vector<std::unique_ptr<ice::render::texture>> images_;
	std::vector<std::unique_ptr<ice::render::mesh>>    meshes_;
	std::vector<instance>                              instances_;
	std::vector<ice::render::draw_item>                draws_;
};
} // namespace gltf_viewer
