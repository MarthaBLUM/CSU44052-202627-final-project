# Tracing the Unbounded World

An endless-corridor computer graphics project inspired by horror and the game *Exit 8*, built in C++ with OpenGL and a CPU BVH ray tracer. You navigate a dimly lit corridor using a flashlight while avoiding/managing moving characters, recycling corridor segments, and viewing real-time and ray-traced mirror reflections.

## Prerequisites

* **CMake:** 3.5 or higher (CMake 3.10+ avoids the legacy `< 3.10` policy deprecation warning)
* **Compiler:** C++11-compatible compiler (such as AppleClang / GCC / MSVC)
* **Graphics / Libraries:** OpenGL; `GLFW`, `GLM`, `glad`, and `tinygltf` are included under `external/`

## Features

* **Core OpenGL Rendering:** Geometry rendering, texture mapping, animated `.gltf` models (from Mesh2Motion), dynamic lighting and shadows, camera movement, and user interaction.
* **Controls:**
    * `WASD` to move forward, backward, left, and right
    * Arrow keys to look/move the camera up, down, left, and right
    * Mouse cursor to aim the flashlight up, down, and across
    * `U` key to toggle ray-traced effects on and off (enabled by default at startup)
* **Real-Time & Extra Rendering Effects:**
    * Post-processing bloom and ambient occlusion (AO)
    * Spotlight cone attenuation and PCF soft shadows
    * Endless corridor generation and segment recycling with 2D $(x, z)$ grid and radius-based collision resolution
* **CPU Ray-Traced Mirror Reflections:**
    * BVH-accelerated ray tracing over corridor and model triangles, blended into the OpenGL scene at interactive frame rates (~1.5–2.5 FPS active in Release mode, ~100 FPS when toggled off)

## Project Structure

The main executable target (`final_project`) is built from `final_project.cpp`, which serves as the entry point and orchestrates the render loop:

* `final_project.cpp` — Application entry point (`main`), GLFW/OpenGL initialization, shadow map and post-processing passes, player/model collision handling, input callbacks, and per-frame rendering
* `corridor.cpp` / `corridor.h` — Endless corridor segment generation, segment recycling, wall colliders, and corridor mirror/ray-tracing geometry
* `model.cpp` / `model.h` — `.gltf` model loading (`tinygltf`), skeletal/animation updates, OpenGL mesh rendering, and triangle extraction for ray tracing
* `ray_trace.cpp` / `ray_trace.h` — CPU BVH construction, ray intersection, and mirror reflection rendering (`RayTracedMirror`)

## Building and Running

Compile in **Release** mode (`-DCMAKE_BUILD_TYPE=Release`) so CPU ray tracing runs at interactive frame rates:

```bash
# build project
cmake -DCMAKE_BUILD_TYPE=Release -G "Unix Makefiles" -S . -B cmake-build-release
cmake --build cmake-build-release --target final_project -j
# run project
cd cmake-build-release
./final_project



