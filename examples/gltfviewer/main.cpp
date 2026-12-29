#include "ice/render/scene_camera.h"
#include "scene_view.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <string_view>
#ifdef ICE_HAS_DESKTOP
#include <chrono>
#include <set>
#include <thread>
#endif

namespace {
using namespace ice::render;
using ice::math::vec3;

struct viewer_options {
	std::string         scene, capture;
	backend_kind        backend = backend_kind::opengl;
	int                 width = 1280, height = 720;
	std::optional<vec3> eye, target;
	float               vertical_fov = 60;
	std::size_t         import_bytes = ice::assets::gltf_import_limits{}.bytes;
};
constexpr std::string_view usage =
    "gltf_viewer SCENE [--capture OUT.ppm] [--backend opengl|gles] [--size W H]\n"
    "            [--eye X Y Z] [--target X Y Z] [--fov DEGREES] [--import-mib N]\n"
    "Without --capture a window opens: drag to look, WASD and QE to move, scroll for speed.\n";

template <typename number> bool parse(std::string_view text, number &output) {
	auto result = std::from_chars(text.data(), text.data() + text.size(), output);
	return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}
std::optional<viewer_options> parse_options(int argc, char **argv) {
	viewer_options options;
#ifndef ICE_HAS_OPENGL
	options.backend = backend_kind::opengles;
#endif
	int  index = 1;
	auto next  = [&] { return std::string_view(++index < argc ? argv[index] : ""); };
	auto point = [&](std::optional<vec3> &output) {
		vec3 value(0);
		for (int axis = 0; axis < 3; ++axis)
			if (!parse(next(), value[axis]) || !std::isfinite(value[axis]))
				return false;
		output = value;
		return true;
	};
	for (; index < argc; ++index) {
		const std::string_view name  = argv[index];
		bool                   valid = true;
		if (name == "--capture")
			valid = !(options.capture = next()).empty();
		else if (name == "--backend") {
			const auto backend = next();
			valid              = backend == "opengl" || backend == "gles";
			options.backend = backend == "gles" ? backend_kind::opengles : backend_kind::opengl;
		} else if (name == "--size")
			valid = parse(next(), options.width) && parse(next(), options.height);
		else if (name == "--eye")
			valid = point(options.eye);
		else if (name == "--target")
			valid = point(options.target);
		else if (name == "--fov")
			valid = parse(next(), options.vertical_fov);
		else if (name == "--import-mib") {
			std::size_t mebibytes = 0;
			valid = parse(next(), mebibytes) && mebibytes > 0 && mebibytes < (SIZE_MAX >> 20);
			options.import_bytes = mebibytes << 20;
		} else if (options.scene.empty() && !name.starts_with("--"))
			options.scene = name;
		else
			valid = false;
		if (!valid)
			return std::nullopt;
	}
	if (options.scene.empty() || options.width < 1 || options.height < 1 ||
	    !(options.vertical_fov > 0 && options.vertical_fov < 180))
		return std::nullopt;
	return options;
}
int fail(const std::string &message) {
	std::cerr << message << '\n';
	return 1;
}
/// Eye position and view angles; the scene fit supplies whatever the command line leaves out.
struct fly_camera {
	vec3  eye{0};
	float yaw = 0, pitch = 0;
	/// Scene bounds diagonal, which scales clipping and movement.
	float             span = 1;
	camera_projection projection;

	fly_camera(const viewer_options &options, const ice::assets::scene_asset &scene) {
		const vec3 low(scene.bounds_min[0], scene.bounds_min[1], scene.bounds_min[2]),
		    high(scene.bounds_max[0], scene.bounds_max[1], scene.bounds_max[2]);
		scene_camera fitted;
		fitted.fit(scene);
		const auto view = fitted.view(options.width, options.height);
		// The sphere round the bounds just fills the shorter side of the picture.
		const float aspect = std::min(1.f, float(options.width) / float(options.height));
		const float half   = std::atan(std::tan(glm::radians(options.vertical_fov) * .5f) * aspect);
		const float away   = glm::length(high - low) * .5f / std::sin(half);
		eye                = options.eye.value_or((low + high) * .5f - view.forward * away);
		vec3 direction  = view.forward;
		if (options.target)
			direction = *options.target - eye;
		else if (options.eye)
			direction = (low + high) * .5f - eye;
		if (!(glm::length(direction) > 0))
			direction = view.forward;
		direction = glm::normalize(direction);
		yaw       = std::atan2(-direction.x, -direction.z);
		pitch     = std::asin(std::clamp(direction.y, -1.f, 1.f));
		span      = std::max(glm::length(high - low), 1e-3f);
		projection.vertical_fov = glm::radians(options.vertical_fov);
		// Near and far keep a fixed ratio, so depth precision does not depend on scene units.
		projection.near_plane = span * 1e-4f;
		projection.far_plane  = span + glm::length(eye - (low + high) * .5f);
	}
	ice::math::quat orientation() const {
		return glm::angleAxis(yaw, vec3(0, 1, 0)) * glm::angleAxis(pitch, vec3(1, 0, 0));
	}
	ice::expected<camera_view, diagnostic> view(int width, int height) const {
		return make_camera_view({eye, orientation()}, projection, width, height);
	}
};
constexpr std::array<float, 4> background{.02f, .02f, .03f, 1};

int capture(const viewer_options &options, device &device, gltf_viewer::scene_view &scene,
            const fly_camera &camera) {
	auto view = camera.view(options.width, options.height);
	if (!view)
		return fail(view.error().message);
	auto image = device.render_offscreen({scene.prepare(*view), background}, options.width,
	                                     options.height);
	if (!image)
		return fail(image.error().message);
	std::ofstream output(options.capture, std::ios::binary);
	output << "P6\n" << options.width << ' ' << options.height << "\n255\n";
	for (std::size_t at = 0; at < image->rgba.size(); at += 4)
		output.write(reinterpret_cast<const char *>(&image->rgba[at]), 3);
	output.close();
	return output ? 0 : fail("Cannot write " + options.capture);
}
#ifdef ICE_HAS_DESKTOP
int present(const viewer_options &options, device &device, gltf_viewer::scene_view &scene,
            fly_camera camera) {
	using namespace ice::platform;
	auto window = desktop_window::create({"ICE glTF viewer", options.width, options.height, true});
	if (!window)
		return fail(window.error().message);
	auto surface = device.attach(**window);
	if (!surface)
		return fail(surface.error().message);
	std::set<physical_key> held;
	bool                   looking = false;
	// Cross the scene in ten seconds to begin with; scrolling changes it.
	float speed = camera.span / 10;
	auto  last  = std::chrono::steady_clock::now();
	while (!(*window)->should_close()) {
		desktop_window::pump_events();
		platform_event event;
		while (platform_events::poll(event)) {
			if (event.type == platform_event_type::input_cancelled) {
				held.clear();
				looking = false;
			}
			if (event.window != (*window)->id())
				continue;
			if (event.type == platform_event_type::physical_key) {
				if (event.key == physical_key::escape && event.pressed)
					(*window)->request_close();
				if (event.pressed)
					held.insert(event.key);
				else
					held.erase(event.key);
			} else if (event.type == platform_event_type::pointer_button &&
			           event.button == mouse_button::primary)
				looking = event.pressed;
			else if (event.type == platform_event_type::pointer_move && looking) {
				constexpr float radians_per_unit = .004f, limit = 1.55f;
				camera.yaw -= float(event.delta_x) * radians_per_unit;
				camera.pitch = std::clamp(camera.pitch - float(event.delta_y) * radians_per_unit,
				                          -limit, limit);
			} else if (event.type == platform_event_type::scroll)
				speed *= std::exp2(std::clamp(float(event.scroll_y), -4.f, 4.f) * .25f);
		}
		const auto  now     = std::chrono::steady_clock::now();
		const float seconds = std::chrono::duration<float>(now - last).count();
		last                = now;
		auto axis           = [&](physical_key forward, physical_key back) {
            return float(held.contains(forward)) - float(held.contains(back));
		};
		const vec3 move(axis(physical_key::d, physical_key::a),
		                axis(physical_key::e, physical_key::q),
		                axis(physical_key::s, physical_key::w));
		camera.eye += camera.orientation() * move * speed * seconds;
		const auto extent = (*window)->extent();
		if (!(*surface)->resize(extent.pixel_width, extent.pixel_height))
			return fail("Window size exceeds the renderer limits");
		if (extent.pixel_width > 0 && extent.pixel_height > 0) {
			auto view = camera.view(extent.pixel_width, extent.pixel_height);
			if (!view)
				return fail(view.error().message);
			auto drawn = (*surface)->draw_batch({scene.prepare(*view), background});
			if (!drawn)
				return fail(drawn.error().message);
		}
		// Presentation may not block, so leave the processor idle between frames.
		std::this_thread::sleep_for(std::chrono::milliseconds(4));
	}
	auto drained = (*surface)->wait_idle();
	return drained ? 0 : fail(drained.error().message);
}
#endif
} // namespace

int main(int argc, char **argv) {
	const auto options = parse_options(argc, argv);
	if (!options) {
		std::cerr << usage;
		return 2;
	}
	ice::io::resource_resolver resolver;
	ice::io::resource_uri      shaders;
	ice::assets::scene_asset   scene;
	std::string                error;
	if (!ice::io::resource_uri::from_path(ICE_GLTF_VIEWER_SHADERS "/", shaders, error) ||
	    !resolver.mount("shaders://gltfviewer/", shaders.string(), error) ||
	    !ice::assets::load_gltf(options->scene, resolver, scene, error, {options->import_bytes}))
		return fail(error);
	for (const auto &warning : scene.warnings)
		std::cerr << "Warning: " << warning << '\n';
	auto device = device::create(options->backend);
	if (!device)
		return fail(device.error().message);
	auto view = gltf_viewer::scene_view::create(**device, scene, resolver,
	                                            "shaders://gltfviewer/scene.glsl");
	if (!view)
		return fail(view.error().message);
	std::cout << (*device)->name() << ": " << scene.instances.size() << " draws, "
	          << scene.images.size() << " images\n";
	const fly_camera camera(*options, scene);
	if (!options->capture.empty())
		return capture(*options, **device, **view, camera);
#ifdef ICE_HAS_DESKTOP
	return present(*options, **device, **view, camera);
#else
	return fail("This build has no desktop windows; use --capture OUT.ppm");
#endif
}
