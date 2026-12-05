#ifndef COMMON_GLSHADER_H
#define COMMON_GLSHADER_H

#include "ygl.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const GLchar *vdp2blit_palette_mode_f[2];
extern const GLchar *vdp2blit_srite_type_f[16];
extern const GLchar *Yglprg_color_condition_f[5];
extern const GLchar *Yglprg_color_mode_f[4];

#define QuoteIdent(ident) #ident
#define Stringify(macro) QuoteIdent(macro)

#ifdef __cplusplus
}
#endif

#endif //COMMON_GLSHADER_H
