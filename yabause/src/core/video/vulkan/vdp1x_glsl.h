/*  Tracé exact du VDP1 sur GPU : texte GLSL des passes (docs/modernisation/VDP1_EXACT.md).

    Transcription de yabause/src/sys/vdp1/src/vdp1_exact.c :
      - VDP1X_LIGNES (PASS 0 compte, PASS 1 dépôt) : une invocation par ligne refait la boucle
        de tracé de v1x_tracer_ligne et range chaque écriture dans la liste de son mot du
        tampon (clé : rang de la ligne dans le lot, rang de l'écriture dans la ligne) ;
      - VDP1X_SOMME1..3 : somme préfixe des comptes (début de la liste de chaque mot) ;
      - VDP1X_RESOLUTION : une invocation par mot du tampon trie ses écritures par clé et les
        applique dans l'ordre (calcul de couleur de MiSTer, 8 bits, MSB On).
    Enregistrements : V1xLigne (40 mots) et V1xCmd (22 mots) de vdp1_exact.h, lus mot à mot.

    Liaisons : 0 VRAM du VDP1, 1 commandes, 2 lignes, 3 comptes, 4 débuts, 5 écritures,
    6 curseurs, 7 sommes de blocs, 8 tampon d'image (rgba8 : octet bas en r, haut en g ; en
    8 bits un point par octet, en r). */
#ifndef VDP1X_GLSL_H
#define VDP1X_GLSL_H

#define VDP1X_GLSL_COMMUN \
"#version 450\n" \
"layout(std430, binding = 0) readonly buffer VR { uint vram[]; };\n" \
"layout(std430, binding = 1) readonly buffer CM { uint cmds[]; };\n" \
"layout(std430, binding = 2) readonly buffer LI { uint lines[]; };\n" \
"layout(std430, binding = 3) buffer CO { uint counts[]; };\n" \
"layout(std430, binding = 4) buffer OF { uint offsets[]; };\n" \
"layout(std430, binding = 5) buffer FR { uint frags[]; };\n" \
"layout(std430, binding = 6) buffer CU { uint cursor[]; };\n" \
"layout(std430, binding = 7) buffer BS { uint blocks[]; };\n" \
"layout(rgba8, binding = 8) uniform image2D fb;\n" \
"layout(std430, binding = 9) buffer GR { uint nbig; uint big[]; };\n" \
"layout(push_constant) uniform P { uint nlines; uint cap; uint tvm; uint nwords; } pc;\n" \
"uint mk(uint v, int b) { return v & ((1u << b) - 1u); }\n" \
"int sx(uint v, int b) { return int(v << (32 - b)) >> (32 - b); }\n" \
"uint vram_w(uint wa) {\n" \
"  uint a = (wa & 0x3FFFFu) * 2u;\n" \
"  uint u = vram[a >> 2];\n" \
"  if ((a & 2u) != 0u) u >>= 16;\n" \
"  return ((u & 0xFFu) << 8) | ((u >> 8) & 0xFFu);\n" \
"}\n" \
"uint R5(uint c) { return c & 0x1Fu; }\n" \
"uint G5(uint c) { return (c >> 5) & 0x1Fu; }\n" \
"uint B5(uint c) { return (c >> 10) & 0x1Fu; }\n" \
"uint RGB(uint r, uint g, uint b) { return (r & 0x1Fu) | ((g & 0x1Fu) << 5) | ((b & 0x1Fu) << 10); }\n" \
"uint gouraud_add(uint co, uint cg) {\n" \
"  uint res = 0u;\n" \
"  for (int c = 0; c < 3; c++) {\n" \
"    uint s = mk(((co >> (5 * c)) & 0x1Fu) + ((cg >> (5 * c)) & 0x1Fu) - 0x10u, 7);\n" \
"    uint h = (s >> 5) & 3u;\n" \
"    uint v = h == 3u ? 0u : (h == 1u ? 0x1Fu : (s & 0x1Fu));\n" \
"    res |= v << (5 * c);\n" \
"  }\n" \
"  return res;\n" \
"}\n" \
"uint half5(uint c) { return RGB(R5(c) >> 1, G5(c) >> 1, B5(c) >> 1); }\n" \
"uint add5(uint a, uint b) { return RGB(R5(a) + R5(b), G5(a) + G5(b), B5(a) + B5(b)); }\n" \
"uint avg5(uint a, uint b) { return RGB((R5(a) + R5(b)) >> 1, (G5(a) + G5(b)) >> 1, (B5(a) + B5(b)) >> 1); }\n" \
"uint color_calc(uint orig, uint back, uint cg, uint ccb) {\n" \
"  uint gour = gouraud_add(orig & 0x7FFFu, cg);\n" \
"  uint o = orig & 0x7FFFu, bk = back & 0x7FFFu, a = 0u, b = 0u, msb = 0u;\n" \
"  uint bm = (back >> 15) & 1u, om = (orig >> 15) & 1u;\n" \
"  switch (ccb & 7u) {\n" \
"    case 0u: a = o; msb = om; break;\n" \
"    case 1u: b = bm != 0u ? half5(bk) : bk; msb = bm; break;\n" \
"    case 2u: a = half5(o); msb = om; break;\n" \
"    case 3u: a = bm != 0u ? avg5(o, bk) : o; msb = bm | om; break;\n" \
"    case 4u: a = gour; msb = om; break;\n" \
"    case 5u: b = bk; msb = bm; break;\n" \
"    case 6u: a = half5(gour); msb = om; break;\n" \
"    default: a = bm != 0u ? avg5(gour, bk) : gour; msb = bm | om; break;\n" \
"  }\n" \
"  return (msb << 15) | add5(a, b);\n" \
"}\n"

/* Passes 0 (compte) et 1 (dépôt) : une invocation par ligne. */
#define VDP1X_GLSL_LIGNES \
"layout(local_size_x = 64) in;\n" \
"uint L(uint l, uint i) { return lines[l * 40u + i]; }\n" \
"uint C(uint c, uint i) { return cmds[c * 22u + i]; }\n" \
"uint clt(uint c, uint i) { uint w = C(c, 14u + (i >> 1)); return (i & 1u) != 0u ? (w >> 16) : (w & 0xFFFFu); }\n" \
"uint spr_data(uint d, uint cm, uint offsx) {\n" \
"  if (cm <= 1u) return (d >> (12u - 4u * (offsx & 3u))) & 0xFu;\n" \
"  if (cm <= 4u) return (offsx & 1u) != 0u ? (d & 0xFFu) : (d >> 8);\n" \
"  return d;\n" \
"}\n" \
"uint texel(uint c, uint l, uint k) {\n" \
"  uint pc0 = L(l, 34u) + k * L(l, 35u), w = C(c, 3u), base = L(l, 33u), dirx = L(l, 37u), a;\n" \
"  uint cm = (C(c, 1u) >> 3) & 7u;\n" \
"  if (cm <= 1u) a = dirx == 0u ? base + (pc0 >> 2) : base + ((w >> 2) - (pc0 >> 2) - 1u);\n" \
"  else if (cm <= 4u) a = dirx == 0u ? base + (pc0 >> 1) : base + ((w >> 1) - (pc0 >> 1) - 1u);\n" \
"  else a = dirx == 0u ? base + pc0 : base + (w - pc0 - 1u);\n" \
"  return spr_data(vram_w(mk(a, 18)), cm, (pc0 & 3u) ^ (dirx != 0u ? 3u : 0u));\n" \
"}\n" \
"uint fifo_tete(uint c, uint l, uint pr) {\n" \
"  uint total = L(l, 36u);\n" \
"  if (L(l, 32u) == 0u || total == 0u) return 0u;\n" \
"  if (pr < total) return texel(c, l, pr);\n" \
"  if (total >= 2u) return texel(c, l, total - 2u);\n" \
"  return L(l, 38u + (total & 1u));\n" \
"}\n" \
"void main() {\n" \
"  uint l = gl_GlobalInvocationID.x;\n" \
"  if (l >= pc.nlines) return;\n" \
"  uint c = L(l, 0u);\n" \
"  uint st = L(l, 1u);\n" \
"  uint comm = C(c, 0u), pmod = C(c, 1u), colr = C(c, 2u), tvm = C(c, 4u) & 7u, fbcr = C(c, 5u);\n" \
"  uint locx = C(c, 12u), locy = C(c, 13u);\n" \
"  uint sx2 = C(c, 6u), sy2 = C(c, 7u), ux1 = C(c, 8u), uy1 = C(c, 9u), ux2 = C(c, 10u), uy2 = C(c, 11u);\n" \
"  uint cm = (pmod >> 3) & 7u, spd = (pmod >> 6) & 1u, ecd = (pmod >> 7) & 1u, mesh = (pmod >> 8) & 1u;\n" \
"  uint cmod = (pmod >> 9) & 1u, clip = (pmod >> 10) & 1u, pclp = (pmod >> 11) & 1u;\n" \
"  uint die = (fbcr >> 3) & 1u, dil = (fbcr >> 2) & 1u;\n" \
"  int x1 = sx(L(l, 17u), 13), y1 = sx(L(l, 18u), 13), x2 = sx(L(l, 19u), 13), y2 = sx(L(l, 20u), 13);\n" \
"  uint dirx = L(l, 6u), diry = L(l, 7u), line_s = L(l, 8u), lei = L(l, 10u), lea = L(l, 11u), tei = L(l, 13u), tea = L(l, 14u);\n" \
"  uint aaxi = L(l, 15u), aayi = L(l, 16u), hss = L(l, 21u), dir0 = L(l, 22u), spr = L(l, 32u), total = L(l, 36u);\n" \
"  uint bx = L(l, 4u), by = L(l, 5u);\n" \
"  uint ix = dirx != 0u ? 0xFFFu : 1u, iy = diry != 0u ? 0xFFFu : 1u;\n" \
"  uint ax = L(l, 2u), ay = L(l, 3u), le = L(l, 9u), te = L(l, 12u), aax = 0u, aay = 0u, aa = 0u, pr = 0u, rang = 0u;\n" \
"  uint ec_find = 0u, dpc = 0u, dtp = 0u, dec = 0u, dgh = 0u;\n" \
"  uint g[3], gs[3], gd[3];\n" \
"  for (int i = 0; i < 3; i++) { g[i] = L(l, 23u + uint(i)); gs[i] = L(l, 26u + uint(i)); gd[i] = L(l, 29u + uint(i)); }\n" \
"  for (uint garde = 0u; garde < 20000u; garde++) {\n" \
"    if (st == 5u) break;\n" \
"    uint lds = 0u, txrs = 0u, aa_step = 0u, nte = 0u, nle = 0u, ec_old = ec_find, fin = 0u, x, y;\n" \
"    if (st == 0u) { lds = 1u; txrs = 1u; }\n" \
"    else if (st == 1u || st == 2u) {\n" \
"      if (comm >= 4u) lds = 1u;\n" \
"      else {\n" \
"        if ((te & 0x2000u) == 0u) { uint adj = mk(te - tea, 14); if ((adj & 0x2000u) != 0u) { lds = 1u; nte = mk(adj + tei, 14); } else nte = adj; }\n" \
"        else { lds = 1u; nte = mk(te + tei, 14); }\n" \
"        if ((nte & 0x2000u) == 0u) txrs = 1u;\n" \
"      }\n" \
"      if (lds != 0u && st == 2u) {\n" \
"        uint inc = mk(le + lei, 14);\n" \
"        if (sx(inc, 14) >= 1) { nle = mk(inc + lea, 14); aa_step = 1u; } else nle = inc;\n" \
"      }\n" \
"    } else lds = aa;\n" \
"    uint pd = fifo_tete(c, l, pr), pcc, ptp, pec0;\n" \
"    if (cm <= 1u) { pcc = pd & 0xFu; ptp = pcc == 0u ? 1u : 0u; pec0 = pcc == 0xFu ? 1u : 0u; }\n" \
"    else if (cm <= 4u) { pcc = pd & 0xFFu; ptp = pcc == 0u ? 1u : 0u; pec0 = pcc == 0xFFu ? 1u : 0u; }\n" \
"    else { pcc = pd; ptp = (pd >> 15) == 0u ? 1u : 0u; pec0 = pd == 0x7FFFu ? 1u : 0u; }\n" \
"    uint pec = (comm <= 3u && ecd == 0u && pec0 != 0u && hss == 0u) ? 1u : 0u;\n" \
"    if (st == 3u || st == 4u) { x = mk(locx + aax, 12); y = mk(locy + aay, 12); }\n" \
"    else {\n" \
"      x = (aa_step != 0u && line_s != 0u) ? mk(locx + ax + ix, 12) : mk(locx + ax, 12);\n" \
"      y = (aa_step != 0u && line_s == 0u) ? mk(locy + ay + iy, 12) : mk(locy + ay, 12);\n" \
"      if (!(txrs != 0u && ec_find != 0u && pec != 0u)) { dpc = pcc; dtp = ptp; dec = pec0; dgh = RGB(g[0] >> 12, g[1] >> 12, g[2] >> 12); }\n" \
"    }\n" \
"    if (lds != 0u && pec == 0u && (die & (dil ^ (y & 1u))) == 0u && (mesh & ((x ^ y) & 1u)) == 0u) {\n" \
"      uint orig, tp, ec;\n" \
"      if ((comm & 4u) == 0u) {\n" \
"        if (cm == 0u) orig = (colr & 0xFFF0u) | (dpc & 0xFu);\n" \
"        else if (cm == 1u) orig = clt(c, dpc & 0xFu);\n" \
"        else if (cm == 2u) orig = (colr & 0xFFC0u) | (dpc & 0x3Fu);\n" \
"        else if (cm == 3u) orig = (colr & 0xFF80u) | (dpc & 0x7Fu);\n" \
"        else if (cm == 4u) orig = (colr & 0xFF00u) | (dpc & 0xFFu);\n" \
"        else orig = dpc & 0xFFFFu;\n" \
"        tp = dtp; ec = dec;\n" \
"      } else { orig = colr & 0xFFFFu; tp = 0u; ec = 0u; }\n" \
"      bool sclip = (x >> 10) == 0u && (x & 0x3FFu) <= sx2 && (y >> 10) == 0u && (y & 0x3FFu) <= sy2;\n" \
"      bool uclip = (x >> 10) == 0u && (x & 0x3FFu) >= ux1 && (x & 0x3FFu) <= ux2 && (y >> 10) == 0u && (y & 0x3FFu) >= uy1 && (y & 0x3FFu) <= uy2;\n" \
"      if ((tp == 0u || spd != 0u) && (ec == 0u || ecd != 0u) && sclip && ((uclip != (cmod != 0u)) || clip == 0u)) {\n" \
"        uint fy = die != 0u ? ((y >> 1) & 0x1FFu) : (y & 0x1FFu), adr;\n" \
"        if ((tvm & 1u) == 0u) adr = ((fy & 0xFFu) << 9) | (x & 0x1FFu);\n" \
"        else if ((tvm & 3u) == 1u) adr = ((fy & 0xFFu) << 9) | ((x >> 1) & 0x1FFu);\n" \
"        else adr = ((fy & 0x1FFu) << 8) | ((x >> 1) & 0xFFu);\n" \
"        adr &= 0x1FFFFu;\n" \
"#if PASS == 0\n" \
"        atomicAdd(counts[adr], 1u);\n" \
"#else\n" \
"        uint slot = offsets[adr] + atomicAdd(cursor[adr], 1u);\n" \
"        if (slot < pc.cap) { frags[slot * 3u] = l; frags[slot * 3u + 1u] = rang; frags[slot * 3u + 2u] = orig | (dgh << 16) | ((x & 1u) << 31); }\n" \
"#endif\n" \
"        rang++;\n" \
"      }\n" \
"    }\n" \
"    if (st <= 1u) {\n" \
"      if (txrs != 0u) { if (pec != 0u) ec_find = 1u; if (pr < total) pr++; }\n" \
"      te = nte;\n" \
"      if (lds != 0u) {\n" \
"        uint ox = ax;\n" \
"        ax = mk(ax + ix, 12);\n" \
"        for (int i = 0; i < 3; i++) { uint n = dir0 ^ gd[i]; g[i] = mk(g[i] + (n != 0u ? (~gs[i] & 0x1FFFFu) : gs[i]) + n, 17); }\n" \
"        if (ox == bx) fin = 1u;\n" \
"      }\n" \
"      if (pec != 0u && ec_old != 0u && txrs != 0u) fin = 1u;\n" \
"      if (fin != 0u) st = 5u;\n" \
"    } else if (st == 2u) {\n" \
"      uint xo = 0u, yo = 0u, aa_draw = 0u;\n" \
"      int vx = sx(ax, 12), vy = sx(ay, 12);\n" \
"      if (txrs != 0u) { if (pec != 0u) ec_find = 1u; if (spr != 0u && pr < total) pr++; }\n" \
"      te = nte;\n" \
"      aax = mk(ax + aaxi, 12);\n" \
"      aay = mk(ay + aayi, 12);\n" \
"      if (lds != 0u) {\n" \
"        if (aa_step != 0u) {\n" \
"          if (line_s == 0u) ay = mk(ay + iy, 12); else ax = mk(ax + ix, 12);\n" \
"          aa = 1u; aa_draw = 1u;\n" \
"        } else if (line_s == 0u) {\n" \
"          xo = ((ax == bx) || (vx < x1 && dirx != 0u && pclp == 0u) || (vx > x2 && dirx == 0u && pclp == 0u)) ? 1u : 0u;\n" \
"          yo = ((vy < y1 && diry != 0u && pclp == 0u) || (vy > y2 && diry == 0u && pclp == 0u)) ? 1u : 0u;\n" \
"          ax = mk(ax + ix, 12);\n" \
"        } else {\n" \
"          xo = ((vx < x1 && dirx != 0u && pclp == 0u) || (vx > x2 && dirx == 0u && pclp == 0u)) ? 1u : 0u;\n" \
"          yo = ((ay == by) || (vy < y1 && diry != 0u && pclp == 0u) || (vy > y2 && diry == 0u && pclp == 0u)) ? 1u : 0u;\n" \
"          ay = mk(ay + iy, 12);\n" \
"        }\n" \
"        le = nle;\n" \
"        for (int i = 0; i < 3; i++) { uint n = dir0 ^ gd[i]; g[i] = mk(g[i] + (n != 0u ? (~gs[i] & 0x1FFFFu) : gs[i]) + n, 17); }\n" \
"      }\n" \
"      if (pec != 0u && ec_old != 0u && txrs != 0u) st = aa_draw != 0u ? 4u : 5u;\n" \
"      else if ((xo != 0u || yo != 0u) && lds != 0u) st = aa_draw != 0u ? 4u : 5u;\n" \
"      else if (aa_draw != 0u) st = 3u;\n" \
"    } else if (st == 3u) {\n" \
"      uint o;\n" \
"      aa = 0u;\n" \
"      if (line_s == 0u) { o = ax == bx ? 1u : 0u; ax = mk(ax + ix, 12); }\n" \
"      else { o = ay == by ? 1u : 0u; ay = mk(ay + iy, 12); }\n" \
"      st = (o != 0u && lds != 0u) ? 5u : 2u;\n" \
"    } else { aa = 0u; st = 5u; }\n" \
"  }\n" \
"}\n"

/* Somme préfixe en trois répartitions : blocs de 1024 mots (256 invocations x 4). */
#define VDP1X_GLSL_SOMME1 \
"layout(local_size_x = 256) in;\n" \
"shared uint sh[256];\n" \
"void main() {\n" \
"  uint t = gl_LocalInvocationID.x, b = gl_WorkGroupID.x * 1024u + t * 4u;\n" \
"  uint v0 = counts[b], v1 = counts[b + 1u], v2 = counts[b + 2u], v3 = counts[b + 3u];\n" \
"  uint s = v0 + v1 + v2 + v3;\n" \
"  sh[t] = s;\n" \
"  barrier();\n" \
"  for (uint d = 1u; d < 256u; d <<= 1) {\n" \
"    uint a = t >= d ? sh[t - d] : 0u;\n" \
"    barrier();\n" \
"    sh[t] += a;\n" \
"    barrier();\n" \
"  }\n" \
"  uint ex = sh[t] - s;\n" \
"  offsets[b] = ex; offsets[b + 1u] = ex + v0; offsets[b + 2u] = ex + v0 + v1; offsets[b + 3u] = ex + v0 + v1 + v2;\n" \
"  if (t == 255u) blocks[gl_WorkGroupID.x] = sh[255];\n" \
"}\n"

#define VDP1X_GLSL_SOMME2 \
"layout(local_size_x = 256) in;\n" \
"shared uint sh[256];\n" \
"void main() {\n" \
"  uint t = gl_LocalInvocationID.x;\n" \
"  uint n = pc.nwords / 1024u;\n" \
"  uint s = t < n ? blocks[t] : 0u;\n" \
"  sh[t] = s;\n" \
"  barrier();\n" \
"  for (uint d = 1u; d < 256u; d <<= 1) {\n" \
"    uint a = t >= d ? sh[t - d] : 0u;\n" \
"    barrier();\n" \
"    sh[t] += a;\n" \
"    barrier();\n" \
"  }\n" \
"  if (t < n) blocks[t] = sh[t] - s;\n" \
"}\n"

#define VDP1X_GLSL_SOMME3 \
"layout(local_size_x = 256) in;\n" \
"void main() {\n" \
"  uint i = gl_GlobalInvocationID.x;\n" \
"  if (i < pc.nwords) offsets[i] += blocks[i >> 10];\n" \
"}\n"

/* Résolution. Seuls la demi-transparence, l'ombre et MSB On lisent le fond (CCB bit 0, MON) :
   en 16 bits, on part de la dernière écriture qui ne le lit pas (sa valeur ne dépend que d'elle)
   et on n'ordonne que celles qui la suivent. Jusqu'à 32, l'invocation du mot les trie elle-même ;
   au-delà, le mot passe à la passe VDP1X_GLSL_GROS (un groupe par mot, tri en mémoire partagée).
   Clé d'une écriture : rang de la ligne (16 bits) << 14 | rang dans la ligne. */
#define VDP1X_GLSL_RESOL_COMMUN \
"uint rd(ivec2 p) { vec4 v = imageLoad(fb, p); return uint(v.r * 255.0 + 0.5) | (uint(v.g * 255.0 + 0.5) << 8); }\n" \
"uint cle(uint j) { return (frags[j * 3u] << 14) | frags[j * 3u + 1u]; }\n" \
"bool opaque(uint j) { uint pm = cmds[lines[frags[j * 3u] * 40u] * 22u + 1u]; return (pm & 0x8001u) == 0u; }\n" \
"uint appliquer(uint j, uint fond, bool octets) {\n" \
"  uint pay = frags[j * 3u + 2u];\n" \
"  uint pmod = cmds[lines[frags[j * 3u] * 40u] * 22u + 1u];\n" \
"  uint mon = (pmod >> 15) & 1u, ccb = pmod & 7u, orig = pay & 0xFFFFu, gour = (pay >> 16) & 0x7FFFu, xp = pay >> 31;\n" \
"  uint calc = mon != 0u ? fond : (!octets ? color_calc(orig, fond, gour, ccb) : orig), d, wb;\n" \
"  if (!octets) { d = calc | (mon << 15); wb = 3u; }\n" \
"  else { d = ((calc & 0xFFu) << 8) | (calc & 0xFFu) | (mon << 15); wb = (((xp ^ 1u) << 1) | xp) | (mon != 0u ? 3u : 0u); }\n" \
"  if ((wb & 2u) != 0u) fond = (fond & 0x00FFu) | (d & 0xFF00u);\n" \
"  if ((wb & 1u) != 0u) fond = (fond & 0xFF00u) | (d & 0x00FFu);\n" \
"  return fond;\n" \
"}\n" \
"bool pixels(uint w, out ivec2 p0, out ivec2 p1) {\n" \
"  uint tvm = pc.tvm & 7u;\n" \
"  if ((tvm & 1u) == 0u) { p0 = ivec2(int(w & 511u), int(w >> 9)); p1 = p0; return true; }\n" \
"  uint y = (tvm & 3u) == 1u ? (w >> 9) : (w >> 8), xw = (tvm & 3u) == 1u ? (w & 511u) : (w & 255u);\n" \
"  p0 = ivec2(int(xw * 2u), int(y)); p1 = ivec2(int(xw * 2u + 1u), int(y));\n" \
"  ivec2 sz = imageSize(fb);\n" \
"  return p1.x < sz.x && p1.y < sz.y;\n" \
"}\n" \
"uint lire(ivec2 p0, ivec2 p1, bool octets) { return !octets ? rd(p0) : (((rd(p0) & 0xFFu) << 8) | (rd(p1) & 0xFFu)); }\n" \
"void ecrire(ivec2 p0, ivec2 p1, bool octets, uint fond) {\n" \
"  if (!octets) imageStore(fb, p0, vec4(float(fond & 0xFFu) / 255.0, float(fond >> 8) / 255.0, 0.0, 0.0));\n" \
"  else {\n" \
"    imageStore(fb, p0, vec4(float(fond >> 8) / 255.0, 0.0, 0.0, 0.0));\n" \
"    imageStore(fb, p1, vec4(float(fond & 0xFFu) / 255.0, 0.0, 0.0, 0.0));\n" \
"  }\n" \
"}\n"

#define VDP1X_GLSL_RESOLUTION \
"layout(local_size_x = 64) in;\n" \
VDP1X_GLSL_RESOL_COMMUN \
"void main() {\n" \
"  uint w = gl_GlobalInvocationID.x;\n" \
"  if (w >= pc.nwords) return;\n" \
"  uint n = counts[w];\n" \
"  if (n == 0u) return;\n" \
"  uint off = offsets[w];\n" \
"  if (off + n > pc.cap) return;\n" \
"  bool octets = (pc.tvm & 1u) != 0u;\n" \
"  ivec2 p0, p1;\n" \
"  if (!pixels(w, p0, p1)) return;\n" \
"  uint fond = lire(p0, p1, octets);\n" \
"  uint coupe = 0u, jc = 0u;\n" \
"  bool a_coupe = false;\n" \
"  if (!octets)\n" \
"    for (uint j = off; j < off + n; j++)\n" \
"      if (opaque(j)) { uint k = cle(j); if (!a_coupe || k > coupe) { coupe = k; jc = j; a_coupe = true; } }\n" \
"  if (a_coupe) fond = appliquer(jc, fond, octets);\n" \
"  uint ks[32], is[32], m = 0u;\n" \
"  bool gros = false;\n" \
"  for (uint j = off; j < off + n; j++) {\n" \
"    uint k = cle(j);\n" \
"    if (a_coupe && k <= coupe) continue;\n" \
"    if (m == 32u) { gros = true; break; }\n" \
"    uint i = m++;\n" \
"    while (i > 0u && ks[i - 1u] > k) { ks[i] = ks[i - 1u]; is[i] = is[i - 1u]; i--; }\n" \
"    ks[i] = k; is[i] = j;\n" \
"  }\n" \
"  if (gros) {\n" \
"    /* plus de 32 écritures à ordonner : le fond (après la coupe) est rangé, la passe des\n" \
"       gros mots fait le reste */\n" \
"    ecrire(p0, p1, octets, fond);\n" \
"    uint b = atomicAdd(nbig, 1u);\n" \
"    big[b * 2u] = w; big[b * 2u + 1u] = a_coupe ? coupe + 1u : 0u;\n" \
"    return;\n" \
"  }\n" \
"  for (uint i = 0u; i < m; i++) fond = appliquer(is[i], fond, octets);\n" \
"  ecrire(p0, p1, octets, fond);\n" \
"}\n"

/* Gros mots : un groupe de 256 invocations par mot ; jusqu'à 2048 écritures triées (tri
   bitonique en mémoire partagée), au-delà sélection du minimum suivant par réduction. */
#define VDP1X_GLSL_GROS \
"layout(local_size_x = 256) in;\n" \
VDP1X_GLSL_RESOL_COMMUN \
"shared uint sk[2048];\n" \
"shared uint si[2048];\n" \
"shared uint sm;\n" \
"shared uint red_k[256];\n" \
"shared uint red_i[256];\n" \
"void main() {\n" \
"  uint t = gl_LocalInvocationID.x;\n" \
"  for (uint b = gl_WorkGroupID.x; b < nbig; b += gl_NumWorkGroups.x) {\n" \
"    uint w = big[b * 2u], c1 = big[b * 2u + 1u];\n" \
"    uint n = counts[w], off = offsets[w];\n" \
"    bool octets = (pc.tvm & 1u) != 0u;\n" \
"    ivec2 p0, p1;\n" \
"    pixels(w, p0, p1);\n" \
"    if (t == 0u) sm = 0u;\n" \
"    barrier();\n" \
"    for (uint j = off + t; j < off + n; j += 256u) {\n" \
"      uint k = cle(j);\n" \
"      if (c1 != 0u && k <= c1 - 1u) continue;\n" \
"      uint i = atomicAdd(sm, 1u);\n" \
"      if (i < 2048u) { sk[i] = k; si[i] = j; }\n" \
"    }\n" \
"    barrier();\n" \
"    uint m = sm;\n" \
"    if (m <= 2048u) {\n" \
"      uint p = 1u;\n" \
"      while (p < m) p <<= 1;\n" \
"      for (uint i = m + t; i < p; i += 256u) { sk[i] = 0xFFFFFFFFu; si[i] = 0u; }\n" \
"      barrier();\n" \
"      for (uint k2 = 2u; k2 <= p; k2 <<= 1)\n" \
"        for (uint j2 = k2 >> 1; j2 > 0u; j2 >>= 1) {\n" \
"          for (uint i = t; i < p; i += 256u) {\n" \
"            uint l = i ^ j2;\n" \
"            if (l > i) {\n" \
"              bool asc = (i & k2) == 0u;\n" \
"              if ((sk[i] > sk[l]) == asc) { uint a = sk[i]; sk[i] = sk[l]; sk[l] = a; a = si[i]; si[i] = si[l]; si[l] = a; }\n" \
"            }\n" \
"          }\n" \
"          barrier();\n" \
"        }\n" \
"      if (t == 0u) {\n" \
"        uint fond = lire(p0, p1, octets);\n" \
"        for (uint i = 0u; i < m; i++) fond = appliquer(si[i], fond, octets);\n" \
"        ecrire(p0, p1, octets, fond);\n" \
"      }\n" \
"    } else {\n" \
"      uint fond = 0u, der = c1 != 0u ? c1 - 1u : 0u;\n" \
"      bool premier = c1 == 0u;\n" \
"      if (t == 0u) fond = lire(p0, p1, octets);\n" \
"      for (uint e = 0u; e < m; e++) {\n" \
"        uint bk = 0xFFFFFFFFu, bi = 0u;\n" \
"        for (uint j = off + t; j < off + n; j += 256u) {\n" \
"          uint k = cle(j);\n" \
"          if ((premier || k > der) && k < bk) { bk = k; bi = j; }\n" \
"        }\n" \
"        red_k[t] = bk; red_i[t] = bi;\n" \
"        barrier();\n" \
"        for (uint s2 = 128u; s2 > 0u; s2 >>= 1) {\n" \
"          if (t < s2 && red_k[t + s2] < red_k[t]) { red_k[t] = red_k[t + s2]; red_i[t] = red_i[t + s2]; }\n" \
"          barrier();\n" \
"        }\n" \
"        der = red_k[0]; premier = false;\n" \
"        if (t == 0u) fond = appliquer(red_i[0], fond, octets);\n" \
"        barrier();\n" \
"      }\n" \
"      if (t == 0u) ecrire(p0, p1, octets, fond);\n" \
"    }\n" \
"    barrier();\n" \
"  }\n" \
"}\n"

#endif
