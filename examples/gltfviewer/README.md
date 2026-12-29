# glTF viewer

A small program which draws a glTF 2.0 or GLB scene through `ice::assets` and
`ice::render`. It covers base color factors and maps, vertex colors (`COLOR_0`), unlit
materials, alpha masks, single- and double-sided surfaces, texture wrap modes and
transparency sorted from far to near. Lit materials get one fixed sun. There is no
PBR, skinning, animation or mipmapping here.

```sh
cmake --build build/desktop-debug --target ice_gltf_viewer
build/desktop-debug/bin/ice_gltf_viewer scene.glb
build/desktop-debug/bin/ice_gltf_viewer scene.glb --capture scene.ppm --eye 0 1.7 0 --target 5 1.7 0
```

Without `--capture` a window opens: drag to look, WASD and QE to move, scroll to change
speed, Escape to leave. With `--capture` no window is created and one PPM picture is
written; `--backend gles` does this in an `ICE_BUILD_GLES` build without any display.
`--import-mib` raises the importer's 256 MiB budget for a large scene.

Transparent surfaces are ordered by the center of each primitive. Surfaces that
intersect, or one large primitive around another, can still blend in the wrong order.

The shader is GLSL only, so the example needs the OpenGL or GLES backend.
