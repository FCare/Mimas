/*  Composition exacte (incluse par vk_backend.c) : transcription en GLSL de la composition du
    cœur MiSTer Saturn (VDP2.sv, « Priority », « Dots color » ; VDP2_pkg.sv, SpriteData,
    ExtColorCalc, ColorCalc, ColorOffset, Shadow), en entiers, comme l'oracle
    (oracle/vdp2_oracle.c, docs/RENDU_ORACLE.md) qui la vérifie au point près.

    Elle remplace l'ancienne composition (vdp2_compose_glsl.c, calculée en flottants : rapports
    k / 31, arrondis au plus proche, poids 2/3 - 1/3 du calcul étendu...) quand les plans sont
    calculés par le GPU (vk_nbg.c). KRONOS_VDP2_COMPOSE=ancienne revient à l'ancienne.

    Entrées, par point :
      - les six cibles des plans (NBG0 à NBG3, RBG0, RBG1) au format de vk_nbg.c (finish) :
        couleur 24 bits ou indice de CRAM, priorité, calcul permis, palette, présence ;
      - la cible de couleur de ligne des coefficients de RBG0 (KLCE) ;
      - le tampon affiché du VDP1, lu aux coordonnées de l'ancienne composition (getFBCoord) ;
      - la table de CRAM de chaque rangée (la même que les plans) ;
      - les registres de chaque rangée (tampon de vk_nbg.c, 192 mots par rangée : registres par
        adresse, puis en 184 à 191 les fenêtres, le mot de couleur de ligne et le mot du fond des
        rangées d'image paire et impaire, relevés à chaque ligne par vidcs.c). */

static const char kComposeExacte[] =
    "#version 450\n"
    "layout(location = 0) out vec4 finalColor;\n"
    "layout(std430, set = 0, binding = 0) readonly buffer Regs { uint regs[]; };\n"
    "layout(set = 0, binding = 1) uniform sampler2D s_n0;\n"
    "layout(set = 0, binding = 2) uniform sampler2D s_n1;\n"
    "layout(set = 0, binding = 3) uniform sampler2D s_n2;\n"
    "layout(set = 0, binding = 4) uniform sampler2D s_n3;\n"
    "layout(set = 0, binding = 5) uniform sampler2D s_r0;\n"
    "layout(set = 0, binding = 6) uniform sampler2D s_r1;\n"
    "layout(set = 0, binding = 7) uniform sampler2D s_klce;\n"
    "layout(set = 0, binding = 8) uniform sampler2D s_vdp1;\n"
    "layout(set = 0, binding = 9) uniform sampler2D s_color;\n"
    "layout(set = 0, binding = 10) uniform sampler2D s_color_map;\n"
    "layout(push_constant) uniform Push { vec2 ratio1; vec2 shift; vec4 rot; ivec4 dim; ivec4 opt; float hratio; } pc;\n"
    "const uint NW = 192u;\n"
    "uint g_base, g_word;\n"
    "int g_row;\n"
    "uint R(uint a) { return regs[g_base + (a >> 1)]; }\n"
    "uvec4 tex8(vec4 t) { return uvec4(t * 255.0 + 0.5); }\n"
    "uvec3 c555(uint w) { return uvec3((w & 0x1Fu) << 3, ((w >> 5) & 0x1Fu) << 3, ((w >> 10) & 0x1Fu) << 3); }\n"
    /* couleur de la CRAM de la rangée : mode 0 sur 1024 couleurs, 1 sur 2048, 2 sur 1024 de 24 bits */
    "uvec3 cram(uint i, out bool msb) {\n"
    "  uint m = (R(0x0Eu) >> 12) & 3u;\n"
    "  uvec4 c = tex8(texelFetch(s_color, ivec2(int(i & (m == 1u ? 0x7FFu : 0x3FFu)), g_row), 0));\n"
    "  msb = c.a != 0u;\n"
    "  return c.rgb;\n"
    "}\n"
    /* fenêtres : W0 et W1 de la rangée (début | fin << 16, ou vide), WinTest de MiSTer */
    "bool inwin(uint w, uint x) { return x >= (w & 0xFFFFu) && x <= (w >> 16); }\n"
    "bool fenetre(uint r, uint x, bool wn) {\n"
    "  bool w0e = (r & 2u) != 0u, w1e = (r & 8u) != 0u, swe = (r & 0x20u) != 0u && (R(0xE0u) & 0x10u) != 0u;\n"
    /* aucune fenêtre en service : tout actif en ET, rien en OU (manuel corrigé, bit xxLOG ;
       Mednafen d'accord ; MiSTer : jamais actif ; le manuel fait foi, règle du 6 décembre 2026) */
    "  if (!w0e && !w1e && !swe) return (r & 0x80u) != 0u;\n"
    "  bool et = true, ou = false, v;\n"
    "  if (w0e) { v = inwin(regs[g_word], x) != ((r & 1u) != 0u); et = et && v; ou = ou || v; }\n"
    "  if (w1e) { v = inwin(regs[g_word + 1u], x) != ((r & 4u) != 0u); et = et && v; ou = ou || v; }\n"
    "  if (swe) { v = wn != ((r & 0x10u) != 0u); et = et && v; ou = ou || v; }\n"
    "  return (r & 0x80u) != 0u ? et : ou;\n"
    "}\n"
    "struct Px { bool on; uint prio; bool pal; uvec3 rgb; uint idx; bool cc; bool ccm3; uint ratio; bool coen; bool cosl; bool sd; bool lcen; bool boken; bool sp; bool spcce; };\n"
    "Px vide() { Px p; p.on = false; p.prio = 0u; p.pal = false; p.rgb = uvec3(0u); p.idx = 0u; p.cc = false; p.ccm3 = false; p.ratio = 0u;"
    " p.coen = false; p.cosl = false; p.sd = false; p.lcen = false; p.boken = false; p.sp = false; p.spcce = false; return p; }\n"
    /* point d'un plan (n : bits des registres, 0 à 3 NBG, 4 RBG0) lu dans sa cible */
    "Px plan(vec4 t, uint n, uint x, bool wn, bool ccw, bool sdot, uint sprin) {\n"
    "  Px p = vide();\n"
    "  uvec4 c = tex8(t);\n"
    "  if ((c.a & 1u) == 0u) return p;\n"
    "  p.prio = c.a >> 5;\n"
    "  p.pal = (c.a & 8u) != 0u;\n"
    "  uint pay = c.r | (c.g << 8) | (c.b << 16);\n"
    "  p.idx = pay & 0x7FFu;\n"
    "  p.rgb = uvec3(c.r, c.g, c.b);\n"
    "  uint ccctl = R(0xECu);\n"
    "  p.cc = ((c.a >> 4) & 1u) != 0u && ((ccctl >> n) & 1u) != 0u && !ccw;\n"
    "  p.ccm3 = ((R(0xEEu) >> (n * 2u)) & 3u) == 3u;\n"
    "  p.ratio = n < 4u ? (R(n < 2u ? 0x108u : 0x10Au) >> ((n & 1u) * 8u)) & 31u : R(0x10Cu) & 31u;\n"
    "  p.coen = ((R(0x110u) >> n) & 1u) != 0u;\n"
    "  p.cosl = ((R(0x112u) >> n) & 1u) != 0u;\n"
    "  p.lcen = ((R(0xE8u) >> n) & 1u) != 0u;\n"
    "  uint bokn = n == 4u ? 1u : n == 0u ? 2u : n + 3u;\n"
    "  p.boken = (ccctl & 0x8000u) != 0u && ((ccctl >> 12) & 7u) == bokn && ((R(0x0Eu) >> 12) & 3u) == 0u;\n"
    "  p.sd = ((R(0xE2u) >> n) & 1u) != 0u && sdot && sprin >= p.prio;\n"
    "  uint wr = n < 4u ? (R(n < 2u ? 0xD0u : 0xD2u) >> ((n & 1u) * 8u)) & 0xFFu : R(0xD4u) & 0xFFu;\n"
    "  p.on = !fenetre(wr, x, wn);\n"
    "  return p;\n"
    "}\n"
    /* donnée d'un point de sprite (SpriteData de MiSTer) */
    "struct Spr { bool tp; bool wn; bool sd; bool pal; uvec3 rgb; uint dc; uint pr; uint cc; };\n"
    "bool nsdm(uint d, uint hi) { uint m = (2u << hi) - 2u; return (d & m) == m && (d & 1u) == 0u; }\n"
    "Spr sprite(uint d) {\n"
    "  uint spctl = R(0xE0u), type = spctl & 15u;\n"
    "  bool spwinen = (spctl & 0x10u) != 0u, spclmd = (spctl & 0x20u) != 0u, tpsdsl = (R(0xE2u) & 0x100u) != 0u;\n"
    "  uint msb = 0u, tpen = 1u, pr = 0u, cc = 0u, dc = 0u; bool nsd = false;\n"
    "  uint b15 = (d >> 15) & 1u;\n"
    "  switch (type) {\n"
    "    case 0u: nsd = nsdm(d, 10u); tpen = 0u; pr = (d >> 14) & 3u; cc = (d >> 11) & 7u; dc = d & 0x7FFu; break;\n"
    "    case 1u: nsd = nsdm(d, 10u); tpen = 0u; pr = (d >> 13) & 7u; cc = (d >> 11) & 3u; dc = d & 0x7FFu; break;\n"
    "    case 2u: msb = b15; nsd = nsdm(d, 10u); tpen = b15; pr = (d >> 14) & 1u; cc = (d >> 11) & 7u; dc = d & 0x7FFu; break;\n"
    "    case 3u: msb = b15; nsd = nsdm(d, 10u); tpen = b15; pr = (d >> 13) & 3u; cc = (d >> 11) & 3u; dc = d & 0x7FFu; break;\n"
    "    case 4u: msb = b15; nsd = nsdm(d, 9u); tpen = b15; pr = (d >> 13) & 3u; cc = (d >> 10) & 7u; dc = d & 0x3FFu; break;\n"
    "    case 5u: msb = b15; nsd = nsdm(d, 10u); tpen = b15; pr = (d >> 12) & 7u; cc = (d >> 11) & 1u; dc = d & 0x7FFu; break;\n"
    "    case 6u: msb = b15; nsd = nsdm(d, 9u); tpen = b15; pr = (d >> 12) & 7u; cc = (d >> 10) & 3u; dc = d & 0x3FFu; break;\n"
    "    case 7u: msb = b15; nsd = nsdm(d, 8u); tpen = b15; pr = (d >> 12) & 7u; cc = (d >> 9) & 7u; dc = d & 0x1FFu; break;\n"
    "    case 8u: nsd = nsdm(d, 6u); pr = (d >> 7) & 1u; dc = d & 0x7Fu; break;\n"
    "    case 9u: nsd = nsdm(d, 5u); pr = (d >> 7) & 1u; cc = (d >> 6) & 1u; dc = d & 0x3Fu; break;\n"
    "    case 10u: nsd = nsdm(d, 5u); pr = (d >> 6) & 3u; dc = d & 0x3Fu; break;\n"
    "    case 11u: nsd = nsdm(d, 5u); cc = (d >> 6) & 3u; dc = d & 0x3Fu; break;\n"
    "    case 12u: nsd = nsdm(d, 7u); pr = (d >> 7) & 1u; dc = d & 0xFFu; break;\n"
    "    case 13u: nsd = nsdm(d, 7u); pr = (d >> 7) & 1u; cc = (d >> 6) & 1u; dc = d & 0xFFu; break;\n"
    "    case 14u: nsd = nsdm(d, 7u); pr = (d >> 6) & 3u; dc = d & 0xFFu; break;\n"
    "    default: nsd = nsdm(d, 7u); cc = (d >> 6) & 3u; dc = d & 0xFFu; break;\n"
    "  }\n"
    "  bool tp = !((((d & 0x7F00u) != 0u) && type < 8u) || (d & 0xFFu) != 0u);\n"
    "  Spr s;\n"
    "  s.wn = false; s.sd = false; s.pr = 0u; s.cc = 0u; s.dc = 0u; s.rgb = uvec3(0u);\n"
    "  if (spclmd && b15 != 0u) {\n"
    "    s.pal = false;\n"
    "    s.tp = type >= 8u ? tp : (tp && tpen != 0u && spwinen);\n"
    "    s.rgb = c555(d);\n"
    "    return s;\n"
    "  }\n"
    "  bool msd = msb != 0u && !tp && !spwinen, tsd = msb != 0u && tp && tpsdsl && !spwinen;\n"
    "  s.pal = true;\n"
    "  s.tp = tp || nsd || tsd;\n"
    "  s.wn = msb != 0u;\n"
    "  s.sd = nsd || msd || tsd;\n"
    "  s.pr = pr; s.cc = cc; s.dc = dc;\n"
    "  return s;\n"
    "}\n"
    "struct Pile { Px fst; Px sec; Px thd; Px fth; uint lcsd; bool klce; };\n"
    "uvec3 couleur(Px p, out bool msb) { msb = false; if (p.pal) return cram(p.idx, msb); return p.rgb; }\n"
    /* les trois images du dessus au point x (et la quatrième sous l'écran de couleur de ligne) */
    "Pile pile(uint x, uint y) {\n"
    "  uint ccctl = R(0xECu), crmd = (R(0x0Eu) >> 12) & 3u, bgon = R(0x20u);\n"
    /* sprite */
    "  vec2 sp = (vec2(float(x), float(y)) + 0.5) * pc.ratio1;\n"
    "  ivec2 fc = ivec2(pc.rot.x * sp.x + pc.rot.z * sp.y + pc.shift.x, pc.rot.y * sp.x + pc.rot.w * sp.y + pc.shift.y);\n"
    "  uint d = 0u;\n"
    "  ivec2 fs = textureSize(s_vdp1, 0);\n"
    "  if (fc.x >= 0 && fc.y >= 0 && fc.x < fs.x && fc.y < fs.y) {\n"
    "    uvec4 t = tex8(texelFetch(s_vdp1, fc, 0));\n"
    "    d = pc.opt.z != 0 ? (0xFF00u | t.r) : (t.r | (t.g << 8));\n"
    "  }\n"
    "  Spr s = sprite(d);\n"
    "  uint spctl = R(0xE0u);\n"
    "  bool wn = s.wn && (spctl & 0x10u) != 0u;\n"
    "  bool ccw = fenetre(R(0xD6u) >> 8, x, wn);\n"
    "  uint sprin = (R(0xF0u + (s.pr >> 1) * 2u) >> ((s.pr & 1u) * 8u)) & 7u;\n"
    "  Px a[6]; uint na = 0u;\n"
    "  Px sx = vide();\n"
    "  sx.on = !s.tp && sprin != 0u && !fenetre(R(0xD4u) >> 8, x, wn) && (pc.opt.w & 0x40) != 0;\n"
    "  sx.prio = sprin;\n"
    "  sx.pal = s.pal;\n"
    "  sx.idx = (s.dc + ((R(0xE6u) >> 4) & 7u) * 0x100u) & 0x7FFu;\n"
    "  sx.rgb = s.rgb;\n"
    "  uint cs = (spctl >> 12) & 3u, cn = (spctl >> 8) & 7u;\n"
    "  sx.cc = (ccctl & 0x40u) != 0u && !ccw && (cs == 0u ? sprin <= cn : cs == 1u ? sprin == cn : cs == 2u ? sprin >= cn : true);\n"
    "  sx.ccm3 = cs == 3u;\n"
    "  sx.sp = true;\n"
    "  sx.spcce = (ccctl & 0x40u) != 0u && !ccw;\n"
    "  sx.ratio = (R(0x100u + (s.cc >> 1) * 2u) >> ((s.cc & 1u) * 8u)) & 31u;\n"
    "  sx.coen = (R(0x110u) & 0x40u) != 0u; sx.cosl = (R(0x112u) & 0x40u) != 0u;\n"
    "  sx.sd = s.sd;\n"
    "  sx.lcen = (R(0xE8u) & 0x20u) != 0u;\n"
    "  sx.boken = (ccctl & 0x8000u) != 0u && ((ccctl >> 12) & 7u) == 0u && crmd == 0u;\n"
    "  if (sx.on) a[na++] = sx;\n"
    /* plans : RBG0, puis NBG0 (ou RBG1) à NBG3 ; plans au point des cibles */
    "  vec2 q = (vec2(float(x), float(y)) + 0.5) / vec2(pc.dim.xy);\n"
    "  Pile r;\n"
    "  r.klce = false; r.lcsd = 0u;\n"
    "  if ((pc.opt.w & 0x10) != 0) {\n"
    "    ivec2 ts = textureSize(s_r0, 0);\n"
    "    ivec2 tq = ivec2(q * vec2(ts));\n"
    "    Px p = plan(texelFetch(s_r0, tq, 0), 4u, x, wn, ccw, s.sd, sprin);\n"
    "    if (p.on) a[na++] = p;\n"
    "    uvec4 k = tex8(texelFetch(s_klce, ivec2(q * vec2(textureSize(s_klce, 0))), 0));\n"
    "    r.klce = k.a != 0u; r.lcsd = k.r & 0x7Fu;\n"
    "  }\n"
    "  for (uint n = 0u; n < 4u; ++n) {\n"
    "    vec4 t;\n"
    "    bool on = true;\n"
    "    if (n == 0u && (bgon & 0x20u) != 0u) { on = (pc.opt.w & 0x20) != 0; t = texelFetch(s_r1, ivec2(q * vec2(textureSize(s_r1, 0))), 0); }\n"
    "    else {\n"
    "      on = ((pc.opt.w >> int(n)) & 1) != 0;\n"
    "      if (n == 0u) t = texelFetch(s_n0, ivec2(q * vec2(textureSize(s_n0, 0))), 0);\n"
    "      else if (n == 1u) t = texelFetch(s_n1, ivec2(q * vec2(textureSize(s_n1, 0))), 0);\n"
    "      else if (n == 2u) t = texelFetch(s_n2, ivec2(q * vec2(textureSize(s_n2, 0))), 0);\n"
    "      else t = texelFetch(s_n3, ivec2(q * vec2(textureSize(s_n3, 0))), 0);\n"
    "    }\n"
    "    if (!on) continue;\n"
    "    Px p = plan(t, n, x, wn, ccw, s.sd, sprin);\n"
    "    if (p.on) a[na++] = p;\n"
    "  }\n"
    /* tri par priorité décroissante, ordre d'entrée gardé à priorité égale */
    "  for (uint i = 1u; i < na; ++i)\n"
    "    for (uint j = i; j > 0u && a[j].prio > a[j - 1u].prio; --j) { Px t2 = a[j]; a[j] = a[j - 1u]; a[j - 1u] = t2; }\n"
    /* fond : sous tout ; il remplit les images manquantes */
    "  Px bk = vide();\n"
    "  bk.on = true;\n"
    "  bk.rgb = c555(regs[g_word + 3u]);\n"
    "  bk.ratio = (R(0x10Eu) >> 8) & 31u;\n"
    "  bk.coen = (R(0x110u) & 0x20u) != 0u; bk.cosl = (R(0x112u) & 0x20u) != 0u;\n"
    "  bk.sd = (R(0xE2u) & 0x20u) != 0u && s.sd;\n"
    "  r.fst = na > 0u ? a[0] : bk; r.sec = na > 1u ? a[1] : bk; r.thd = na > 2u ? a[2] : bk;\n"
    "  if (r.fst.boken) { r.sec = r.fst; r.thd = r.fst; r.fth = r.fst; }\n"
    "  else if (r.sec.boken) { r.thd = r.sec; r.fth = r.sec; }\n"
    "  else if (r.fst.lcen) {\n"
    /* écran de couleur de ligne inséré en deuxième image */
    "    r.fth = r.thd; r.thd = r.sec;\n"
    "    Px lc = vide();\n"
    "    lc.pal = true;\n"
    "    lc.idx = regs[g_word + 2u] & 0x7FFu;\n"
    "    if (r.klce) lc.idx = (lc.idx & 0x780u) | r.lcsd;\n"
    "    lc.cc = (ccctl & 0x20u) != 0u && !ccw;\n"
    "    lc.ratio = R(0x10Eu) & 31u;\n"
    "    r.sec = lc;\n"
    "  } else r.fth = vide();\n"
    "  return r;\n"
    "}\n"
    "uint ccr(uint a, uint b, uint ra, uint rb) { uint s = a * ra + b * rb; return s >= 8192u ? 255u : (s >> 5); }\n"
    "void main() {\n"
    "  uint x = uint(gl_FragCoord.x * float(pc.dim.x) / float(pc.dim.z));\n"
    "  uint y = uint(gl_FragCoord.y * float(pc.dim.y) / float(pc.dim.w));\n"
    "  int dbl = pc.opt.x;\n"
    /* entrelacé : seules les rangées de la trame affichée (bit ODD de TVSTAT, comme l'ancienne composition) */
    "  if (dbl != 0 && int(y & 1u) == pc.opt.y) discard;\n"
    "  g_base = (y >> uint(dbl)) * NW;\n"
    "  g_word = g_base + 184u + ((dbl != 0 && (y & 1u) != 0u) ? 4u : 0u);\n"
    "  vec4 cl = texelFetch(s_color_map, ivec2(int(float(y) / pc.hratio), 0), 0);\n"
    "  g_row = (int(cl.g * 255.0 + 0.5) << 8) | int(cl.r * 255.0 + 0.5);\n"
    "  { vec4 cs = texelFetch(s_color_map, ivec2(int(float(y) / pc.hratio), 1), 0);\n"
    "    uint sp = (uint(cs.a * 255.0 + 0.5) << 8) | uint(cs.b * 255.0 + 0.5);\n"
    "    if (x < sp) g_row = (int(cs.g * 255.0 + 0.5) << 8) | int(cs.r * 255.0 + 0.5); }\n"
    "  if ((R(0x00u) & 0x8000u) == 0u) {\n"
    /* affichage coupé : couleur du fond si BDCLMD, sinon noir */
    "    finalColor = (R(0x00u) & 0x100u) != 0u ? vec4(vec3(c555(regs[g_word + 3u])) / 255.0, 1.0) : vec4(0.0, 0.0, 0.0, 1.0);\n"
    "    return;\n"
    "  }\n"
    "  uint ccctl = R(0xECu), crmd = (R(0x0Eu) >> 12) & 3u;\n"
    "  bool haute = (R(0x00u) & 2u) != 0u;\n"
    "  bool excc = (ccctl & 0x400u) != 0u && (ccctl & 0x8000u) == 0u;\n"
    "  Pile p = pile(x, y);\n"
    "  bool msbf, m2;\n"
    "  uvec3 cfst = couleur(p.fst, msbf);\n"
    "  uvec3 csecr = couleur(p.sec, m2);\n"
    "  uvec3 csec;\n"
    "  bool ccen;\n"
    "  if (!haute) {\n"
    /* ExtColorCalc : calcul étendu et gradation ; images de gauche pour la gradation */
    "    uvec3 cthd = couleur(p.thd, m2), cfth = couleur(p.fth, m2);\n"
    "    if (p.sec.boken && crmd == 0u) {\n"
    "      if (x >= 1u) { Pile p1 = pile(x - 1u, y); if (p1.sec.boken) cthd = couleur(p1.sec, m2); }\n"
    "      if (x >= 2u) { Pile p2 = pile(x - 2u, y); if (p2.sec.boken) cfth = couleur(p2.sec, m2); }\n"
    "    }\n"
    "    bool bok = p.sec.boken && crmd == 0u;\n"
    /* sprite en deuxième image : seul SPCCEN compte pour le calcul étendu, pas la condition de
       calcul des sprites (relevé sur console, ticket 812 ; MiSTer prend la condition) */
    "    bool sec_cc = p.sec.sp ? p.sec.spcce : p.sec.cc;\n"
    "    bool rtsec = (sec_cc && !(crmd != 0u && p.thd.pal) && excc) || bok;\n"
    "    bool rtthd = (p.thd.cc && p.fst.lcen && excc) || bok;\n"
    "    if (!rtsec) csec = csecr;\n"
    "    else if (!rtthd) csec = (csecr >> 1) + (cthd >> 1);\n"
    "    else csec = (csecr >> 1) + (cthd >> 2) + (cfth >> 2);\n"
    "    ccen = p.fst.ccm3 ? (p.fst.cc && (msbf || !p.fst.pal)) : p.fst.cc;\n"
    "  } else {\n"
    "    csec = csecr;\n"
    "    ccen = (crmd != 0u && p.sec.pal) ? false : p.fst.ccm3 ? (p.fst.cc && (msbf || !p.fst.pal)) : p.fst.cc;\n"
    "  }\n"
    /* ColorCalc */
    "  uvec3 col = cfst;\n"
    "  if (ccen) {\n"
    "    if ((ccctl & 0x100u) != 0u) col = min(cfst + csec, uvec3(255u));\n"
    "    else {\n"
    "      uint rt = (ccctl & 0x200u) != 0u ? p.sec.ratio : p.fst.ratio;\n"
    "      col = uvec3(ccr(cfst.r, csec.r, 31u - rt, rt + 1u), ccr(cfst.g, csec.g, 31u - rt, rt + 1u), ccr(cfst.b, csec.b, 31u - rt, rt + 1u));\n"
    "    }\n"
    "  }\n"
    /* ColorOffset puis Shadow */
    "  if (p.fst.coen) {\n"
    "    uint b = p.fst.cosl ? 0x11Au : 0x114u;\n"
    "    ivec3 o = ivec3(int(R(b) << 23) >> 23, int(R(b + 2u) << 23) >> 23, int(R(b + 4u) << 23) >> 23);\n"
    "    col = uvec3(clamp(ivec3(col) + o, ivec3(0), ivec3(255)));\n"
    "  }\n"
    "  if (p.fst.sd) col = col >> 1;\n"
    "  finalColor = vec4(vec3(col) / 255.0, 1.0);\n"
    "}\n";

typedef struct {
  float ratio1[2], shift[2], rot[4];
  int32_t dim[4], opt[4];
  float hratio;
} KvkCxPush;

static struct {
  VkDescriptorSetLayout set_layout;
  VkPipelineLayout layout;
  VkDescriptorPool pool;
  VkDescriptorSet set[KVK_MAX_FRAMES];
  VkPipeline pipe;
  int ready, failed;
} CX;

static int cx_init(void) {
  if (CX.ready) return 1;
  if (CX.failed) return 0;
  CX.failed = 1;
  VkDescriptorSetLayoutBinding b[11];
  for (int i = 0; i < 11; ++i) {
    VkDescriptorSetLayoutBinding x = {(uint32_t)i, i == 0 ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                      VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    b[i] = x;
  }
  VkDescriptorSetLayoutCreateInfo dli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  dli.bindingCount = 11;
  dli.pBindings = b;
  if (vkCreateDescriptorSetLayout(g_vk.device, &dli, NULL, &CX.set_layout) != VK_SUCCESS) return 0;
  VkPushConstantRange pr = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(KvkCxPush)};
  VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pli.setLayoutCount = 1;
  pli.pSetLayouts = &CX.set_layout;
  pli.pushConstantRangeCount = 1;
  pli.pPushConstantRanges = &pr;
  if (vkCreatePipelineLayout(g_vk.device, &pli, NULL, &CX.layout) != VK_SUCCESS) return 0;
  VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, KVK_MAX_FRAMES}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 10 * KVK_MAX_FRAMES}};
  VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpi.maxSets = KVK_MAX_FRAMES;
  dpi.poolSizeCount = 2;
  dpi.pPoolSizes = ps;
  if (vkCreateDescriptorPool(g_vk.device, &dpi, NULL, &CX.pool) != VK_SUCCESS) return 0;
  for (int f = 0; f < KVK_MAX_FRAMES; ++f) {
    VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool = CX.pool;
    dai.descriptorSetCount = 1;
    dai.pSetLayouts = &CX.set_layout;
    if (vkAllocateDescriptorSets(g_vk.device, &dai, &CX.set[f]) != VK_SUCCESS) return 0;
  }
  VkShaderModule fs = kvk_compile_glsl(kComposeExacte, VK_SHADER_STAGE_FRAGMENT_BIT, "composition exacte");
  if (!fs) return 0;
  KvkGraphicsDesc d = {R.comp_vs, fs, NULL, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, CX.layout, R.out_pass};
  CX.pipe = make_graphics(&d);
  vkDestroyShaderModule(g_vk.device, fs, NULL);
  if (!CX.pipe) return 0;
  CX.failed = 0;
  CX.ready = 1;
  return 1;
}

static void cx_deinit(void) {
  if (!g_vk.device) return;
  if (CX.pipe) vkDestroyPipeline(g_vk.device, CX.pipe, NULL);
  if (CX.pool) vkDestroyDescriptorPool(g_vk.device, CX.pool, NULL);
  if (CX.layout) vkDestroyPipelineLayout(g_vk.device, CX.layout, NULL);
  if (CX.set_layout) vkDestroyDescriptorSetLayout(g_vk.device, CX.set_layout, NULL);
  memset(&CX, 0, sizeof(CX));
}

/* Enregistre la composition exacte dans la passe de sortie (déjà commencée par l'appelant non :
   elle commence et finit sa propre passe). Rend 1 si elle a été tracée. */
static int cx_render(VkCommandBuffer cmd, unsigned frame, unsigned ow, unsigned oh, int layers_on, const VkImageView* layer6,
                     VkImageView klce, VkImageView vdp1, const KvkBlitUniforms* u) {
  if (!cx_init()) return 0;
  VkBuffer rb = vknbg_regs_buffer(frame);
  if (!rb) return 0;
  VkDescriptorSet set = CX.set[frame % KVK_MAX_FRAMES];
  VkDescriptorBufferInfo bi = {rb, 0, VK_WHOLE_SIZE};
  VkDescriptorImageInfo ii[10];
  for (int i = 0; i < 6; ++i) ii[i] = (VkDescriptorImageInfo){R.sampler, layer6[i] ? layer6[i] : R.dummy.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
  ii[6] = (VkDescriptorImageInfo){R.sampler, klce ? klce : R.dummy.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
  ii[7] = (VkDescriptorImageInfo){R.sampler, vdp1 ? vdp1 : R.dummy.view, vdp1 ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
  ii[8] = (VkDescriptorImageInfo){R.sampler, R.cram.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
  ii[9] = (VkDescriptorImageInfo){R.sampler, R.cmap.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
  VkWriteDescriptorSet w[11];
  memset(w, 0, sizeof(w));
  for (int i = 0; i < 11; ++i) {
    w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w[i].dstSet = set;
    w[i].dstBinding = (uint32_t)i;
    w[i].descriptorCount = 1;
    if (i == 0) { w[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER; w[i].pBufferInfo = &bi; }
    else { w[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; w[i].pImageInfo = &ii[i - 1]; }
  }
  vkUpdateDescriptorSets(g_vk.device, 11, w, 0, NULL);
  KvkCxPush pc;
  memset(&pc, 0, sizeof(pc));
  pc.ratio1[0] = u->u_emu_vdp1_ratio[0] * (float)_Ygl->width / (float)_Ygl->rwidth;   /* en points de l'image Saturn */
  pc.ratio1[1] = u->u_emu_vdp1_ratio[1] * (float)_Ygl->height / (float)_Ygl->rheight;
  pc.shift[0] = u->vdp1Shift[0] * u->vdp1Ratio[0];
  pc.shift[1] = u->vdp1Shift[1] * u->vdp1Ratio[1];
  pc.rot[0] = u->rotVdp1[0];  /* m[0][0] */
  pc.rot[1] = u->rotVdp1[1];  /* m[0][1] */
  pc.rot[2] = u->rotVdp1[4];  /* m[1][0] */
  pc.rot[3] = u->rotVdp1[5];  /* m[1][1] */
  pc.dim[0] = _Ygl->rwidth;
  pc.dim[1] = _Ygl->rheight;
  pc.dim[2] = (int32_t)ow;
  pc.dim[3] = (int32_t)oh;
  pc.opt[0] = _Ygl->interlace == DOUBLE_INTERLACE ? 1 : 0;
  pc.opt[1] = u->nbFrame;
  pc.opt[2] = (Vdp1Regs->TVMR & 1) ? 1 : 0;
  pc.opt[3] = layers_on;
  pc.hratio = _Ygl->vdp2hdensity > 0.0f ? _Ygl->vdp2hdensity : 1.0f;
  VkRenderPassBeginInfo rbi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  rbi.renderPass = R.out_pass;
  rbi.framebuffer = R.out_fb;
  rbi.renderArea.extent.width = ow;
  rbi.renderArea.extent.height = oh;
  vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
  VkViewport vp = {0.0f, 0.0f, (float)ow, (float)oh, 0.0f, 1.0f};
  vkCmdSetViewport(cmd, 0, 1, &vp);
  VkRect2D sc = {{0, 0}, {ow, oh}};
  vkCmdSetScissor(cmd, 0, 1, &sc);
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, CX.pipe);
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, CX.layout, 0, 1, &set, 0, NULL);
  vkCmdPushConstants(cmd, CX.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
  vkCmdDraw(cmd, 4, 1, 0, 0);
  vkCmdEndRenderPass(cmd);
  return 1;
}
