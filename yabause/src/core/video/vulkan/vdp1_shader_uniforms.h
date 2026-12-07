#ifndef VDP1_SHADER_UNIFORMS_H
#define VDP1_SHADER_UNIFORMS_H

/*  Déclarations des uniformes des shaders VDP1, propres à chaque rendu.
    OpenGL : uniformes isolés à emplacement fixe (texte d'origine inchangé).
    Vulkan (KRONOS_VK_BUILD, seconde compilation de vdp1_compute.c) : un bloc de
    constantes poussées anonyme, mêmes noms ; dispositions reprises par les
    structures Kvk1*Push de vulkan/vk_vdp1.h. */


#define VDP1_LINE_UNIFORMS \
"layout(push_constant) uniform VDP1LinePush {\n" \
"  ivec4 usrClip; ivec2 sysClip; ivec2 bound;\n" \
"  bool is8bit; bool antialiased; int nbLines; int nbLineDraw; int dieLine;\n" \
"};\n"

#define VDP1_UPSCALE_DRAW_UNIFORMS \
"layout(push_constant) uniform VDP1DrawPush {\n" \
"  ivec4 usrClip; ivec2 sysClip; ivec2 tl; vec2 upscale; bool is8bit;\n" \
"};\n"

#define VDP1_RW_UNIFORMS \
"layout(push_constant) uniform VDP1RWPush { vec2 upscale; int rangee; };\n"

#define VDP1_CLEAR_UNIFORMS \
"layout(push_constant) uniform VDP1ClearPush { vec4 col; ivec4 limits; };\n"


#endif
