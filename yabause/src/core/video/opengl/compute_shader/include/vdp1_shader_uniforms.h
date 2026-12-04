#ifndef VDP1_SHADER_UNIFORMS_H
#define VDP1_SHADER_UNIFORMS_H

/*  Déclarations des uniformes des shaders VDP1, propres à chaque rendu.
    OpenGL : uniformes isolés à emplacement fixe (texte d'origine inchangé).
    Vulkan (KRONOS_VK_BUILD, seconde compilation de vdp1_compute.c) : un bloc de
    constantes poussées anonyme, mêmes noms ; dispositions reprises par les
    structures Kvk1*Push de vulkan/vk_vdp1.h. */

#ifndef KRONOS_VK_BUILD

#define VDP1_LINE_UNIFORMS \
"layout(location = 4) uniform bool is8bit;\n" \
"layout(location = 8) uniform ivec2 sysClip;\n" \
"layout(location = 9) uniform ivec4 usrClip;\n" \
"layout(location = 11) uniform bool antialiased;\n" \
"layout(location = 12) uniform int nbLines;\n" \
"layout(location = 13) uniform int nbLineDraw;\n" \
"layout(location = 14) uniform ivec2 bound;\n"

#define VDP1_UPSCALE_DRAW_UNIFORMS \
"layout(location = 4) uniform bool is8bit;\n" \
"layout(location = 7) uniform vec2 upscale;\n" \
"layout(location = 8) uniform ivec2 sysClip;\n" \
"layout(location = 9) uniform ivec4 usrClip;\n" \
"layout(location = 10) uniform ivec2 tl;\n"

#define VDP1_RW_UNIFORMS \
"layout(location = 2) uniform vec2 upscale;\n"

#define VDP1_CLEAR_UNIFORMS \
"layout(location = 2) uniform vec4 col;\n" \
"layout(location = 3) uniform ivec4 limits;\n"

#else

#define VDP1_LINE_UNIFORMS \
"layout(push_constant) uniform VDP1LinePush {\n" \
"  ivec4 usrClip; ivec2 sysClip; ivec2 bound;\n" \
"  bool is8bit; bool antialiased; int nbLines; int nbLineDraw;\n" \
"};\n"

#define VDP1_UPSCALE_DRAW_UNIFORMS \
"layout(push_constant) uniform VDP1DrawPush {\n" \
"  ivec4 usrClip; ivec2 sysClip; ivec2 tl; vec2 upscale; bool is8bit;\n" \
"};\n"

#define VDP1_RW_UNIFORMS \
"layout(push_constant) uniform VDP1RWPush { vec2 upscale; };\n"

#define VDP1_CLEAR_UNIFORMS \
"layout(push_constant) uniform VDP1ClearPush { vec4 col; ivec4 limits; };\n"

#endif

#endif
