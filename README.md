# Tracing the Unbounded World

An endless-corridor computer graphics project inspired by horror and the game *Exit 8*, built in C++ with OpenGL and a CPU BVH ray tracer. You navigate a dimly lit corridor using a flashlight while avoiding/managing moving characters, recycling corridor segments, and viewing real-time and ray-traced mirror reflections.

## Features

* **Core OpenGL Rendering:** Geometry rendering, texture mapping, animated `.gltf` models (from Mesh2Motion), dynamic lighting and shadows, camera movement, and user interaction.
* **Controls:**
    * `WASD` to move forward, backward, left, and right.
    * Arrow keys to look/move the camera up, down, left, and right.
    * Mouse cursor to aim the flashlight up, down, and across.
    * `U` key to toggle ray-traced effects on and off (enabled by default at startup)
* **Real-Time & Extra Rendering Effects:**
    * Post-processing bloom and ambient occlusion (AO).
    * Spotlight cone attenuation and PCF soft shadows.
    * Endless corridor generation and segment recycling with 2D $(x, z)$ grid and radius-based collision resolution.
* **CPU Ray-Traced Mirror Reflections:**
    * BVH-accelerated ray tracing over corridor and model triangles, blended into the OpenGL scene at interactive frame rates (~1.5–2.5 FPS active in Release mode, ~100 FPS when toggled off).

## Building and Running

Compile in **Release** mode (`-DCMAKE_BUILD_TYPE=Release`) so CPU ray tracing runs at interactive frame rates:

```bash
# build project
cmake -DCMAKE_BUILD_TYPE=Release -G "Unix Makefiles" -S . -B cmake-build-release
cmake --build cmake-build-release --target final_project -j
# run project
cd cmake-build-release
./final_project



