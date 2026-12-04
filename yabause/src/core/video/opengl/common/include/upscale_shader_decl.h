#ifndef UPSCALE_SHADER_DECL_H
#define UPSCALE_SHADER_DECL_H

/*  Déclarations des shaders d'agrandissement (hq4x, xBRZ), propres à chaque rendu.
    OpenGL : texte d'origine. Vulkan (KRONOS_VK_BUILD) : emplacements explicites,
    tailles en constantes poussées (TextureSize, DrawingSize), Texture en liaison 0
    et LUT en liaison 1. */

#ifndef KRONOS_VK_BUILD

#define XBRZ_V_DECL \
" uniform vec2 DrawingSize;\n" \
"out vec2 vTexCoord;\n" \
"out vec4 t1;\n" \
"out vec4 t2;\n" \
"out vec4 t3;\n" \
"out vec4 t4;\n" \
"out vec4 t5;\n" \
"out vec4 t6;\n" \
"out vec4 t7;\n"

#define XBRZ_F_DECL \
"uniform vec2 TextureSize;\n" \
"uniform vec2 DrawingSize;\n" \
"uniform sampler2D Texture;\n" \
"out vec4 fragColor;\n" \
"in vec2 vTexCoord;\n" \
"in vec4 t1;\n" \
"in vec4 t2;\n" \
"in vec4 t3;\n" \
"in vec4 t4;\n" \
"in vec4 t5;\n" \
"in vec4 t6;\n" \
"in vec4 t7;\n"

#define HQ4X_V_DECL \
" uniform vec2 DrawingSize;\n" \
" out vec4 vTexCoord[4];\n"

#define HQ4X_F_DECL \
"uniform sampler2D Texture;\n" \
"uniform sampler2D LUT;\n" \
"uniform vec2 DrawingSize;\n" \
"in vec4 vTexCoord[4];\n" \
"out vec4 fragColor;\n"

#else

#define UPSCALE_PUSH "layout(push_constant) uniform UpscalePush { vec2 TextureSize; vec2 DrawingSize; };\n"

#define XBRZ_V_DECL \
UPSCALE_PUSH \
"layout(location = 0) out vec2 vTexCoord;\n" \
"layout(location = 1) out vec4 t1;\n" \
"layout(location = 2) out vec4 t2;\n" \
"layout(location = 3) out vec4 t3;\n" \
"layout(location = 4) out vec4 t4;\n" \
"layout(location = 5) out vec4 t5;\n" \
"layout(location = 6) out vec4 t6;\n" \
"layout(location = 7) out vec4 t7;\n"

#define XBRZ_F_DECL \
UPSCALE_PUSH \
"layout(set = 0, binding = 0) uniform highp sampler2D Texture;\n" \
"layout(location = 0) out vec4 fragColor;\n" \
"layout(location = 0) in vec2 vTexCoord;\n" \
"layout(location = 1) in vec4 t1;\n" \
"layout(location = 2) in vec4 t2;\n" \
"layout(location = 3) in vec4 t3;\n" \
"layout(location = 4) in vec4 t4;\n" \
"layout(location = 5) in vec4 t5;\n" \
"layout(location = 6) in vec4 t6;\n" \
"layout(location = 7) in vec4 t7;\n"

#define HQ4X_V_DECL \
UPSCALE_PUSH \
"layout(location = 0) out vec4 vTexCoord[4];\n"

#define HQ4X_F_DECL \
UPSCALE_PUSH \
"layout(set = 0, binding = 0) uniform highp sampler2D Texture;\n" \
"layout(set = 0, binding = 1) uniform highp sampler2D LUT;\n" \
"layout(location = 0) in vec4 vTexCoord[4];\n" \
"layout(location = 0) out vec4 fragColor;\n"

#endif

#endif
