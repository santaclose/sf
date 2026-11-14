#define TINYGLTF_IMPLEMENTATION
#define TINYGLTF_USE_CPP14
#include <tiny_gltf.h>

#ifdef SF_USE_OPENGL
#define IMGUI_IMPL_OPENGL_LOADER_GLAD
#include <backends/imgui_impl_opengl3.cpp>
#endif
#include <backends/imgui_impl_glfw.cpp>

/* The NanoSVG implementation is compiled by SvgImporter.cpp through slughorn */
#include <nanosvg.h>
#define NANOSVGRAST_IMPLEMENTATION
#include <nanosvgrast.h>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>
