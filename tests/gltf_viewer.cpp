#include "scene_view.h"
#include <cmath>
#include <cstdio>

#define CHECK(condition)                                                                           \
	do {                                                                                           \
		if (!(condition)) {                                                                        \
			std::fprintf(stderr, "glTF viewer check %d: %s (%s)\n", __LINE__, #condition,          \
			             error.c_str());                                                           \
			return 1;                                                                              \
		}                                                                                          \
	} while (0)

int main(int argc, char **argv) {
	using namespace ice::render;
	std::string error;
	if (argc != 3)
		return 2;
	ice::io::resource_resolver resolver;
	ice::io::resource_uri      directory;
	CHECK(ice::io::resource_uri::from_path(std::string(argv[1]) + "/", directory, error));
	CHECK(resolver.mount("shaders://viewer/", directory.string(), error));
	auto device = device::create(backend_kind::opengles);
	if (!device)
		error = device.error().message;
	CHECK(device);
	std::printf("%s\n", (*device)->name().c_str());
	// One world unit is twenty pixels, so a probe can name the surface it looks at.
	constexpr int     width = 120, height = 80;
	camera_projection flat;
	flat.kind            = projection_kind::orthographic;
	flat.vertical_extent = 4;
	flat.near_plane      = 1;
	flat.far_plane       = 10;
	auto draw            = [&](const std::string &name, float side) -> image {
		ice::assets::scene_asset scene;
		if (!ice::assets::load_gltf(std::string(argv[2]) + name, scene, error))
			return {};
		auto view = gltf_viewer::scene_view::create(**device, scene, resolver,
		                                            "shaders://viewer/scene.glsl");
		auto pose = look_at_pose({0, 0, side * 5}, {0, 0, 0});
		if (!view || !pose) {
			error = view ? pose.error().message : view.error().message;
			return {};
		}
		auto camera = make_camera_view(*pose, flat, width, height);
		if (!camera) {
			error = camera.error().message;
			return {};
		}
		auto drawn = (*device)->render_offscreen({(*view)->prepare(*camera)}, width, height);
		if (!drawn) {
			error = drawn.error().message;
			return {};
		}
		return std::move(*drawn);
	};
	auto is = [&](const image &from, float x, float y, int red, int green, int blue) {
		if (from.rgba.empty())
			return false;
		const int   column = int(60 + x * 20), row = int(40 - y * 20);
		const auto *pixel = &from.rgba[std::size_t(row * width + column) * 4];
		error = std::to_string(pixel[0]) + ' ' + std::to_string(pixel[1]) + ' ' +
		        std::to_string(pixel[2]);
		return std::abs(pixel[0] - red) <= 2 && std::abs(pixel[1] - green) <= 2 &&
		       std::abs(pixel[2] - blue) <= 2;
	};
	const auto probe = draw("/renderprobe/RenderProbe.glb", 1);
	CHECK(is(probe, -2.6f, .5f, 255, 0, 0)); // base color map through UV0
	CHECK(is(probe, 0, 1, 0, 0, 255));       // UV1 on a mirrored node is not culled
	CHECK(is(probe, 2, 1, 0, 0, 0));         // the mask discards every texel
	// Red at half over green at half over solid blue, although red comes first in the file.
	CHECK(is(probe, 0, -1, 128, 64, 64));
	const auto behind = draw("/renderprobe/RenderProbe.glb", -1);
	CHECK(is(behind, 0, 1, 0, 0, 0)); // single-sided surfaces vanish from behind
	const auto painted = draw("/vertexcolor/VertexColor.glb", 1);
	// The pixel center is 1/40 off the diagonal: linear .4875 red and blue, .025 green. The shader
	// encodes them once.
	CHECK(is(painted, 0, 0, 185, 44, 185));
	CHECK((*device)->take_error().empty());
	std::puts("glTF viewer passed: vertex color, UV sets, masks, culling and transparent order");
}
