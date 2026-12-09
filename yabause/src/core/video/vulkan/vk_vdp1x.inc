/*  Tracé exact du VDP1 sur GPU (docs/modernisation/VDP1_EXACT.md) : lot de lignes et passes.
    Inclus à la fin de vk_vdp1.c (mêmes lots de commandes, anneau, barrières, images).

    Le marcheur (sys/vdp1/src/vdp1_exact.c, fil des SH-2) rend des enregistrements de
    commande (V1xCmd) et de ligne (V1xLigne) ; le fil VDP1 les range ici dans le lot courant.
    À la clôture du lot (fin de liste, écriture dans la VRAM du VDP1, accès au tampon par le
    processeur), le lot part en sept répartitions : compte, somme préfixe (trois), dépôt,
    résolution, sur le tampon d'image en cours de tracé. */
#include "vdp1_exact.h"
#include "vdp1x_glsl.h"

#define VK1X_LIGNES_MAX 65536u                 /* lignes par lot (au-delà : lot coupé) */
#define VK1X_CMDS_MAX 16384u
#define VK1X_FRAGS_MAX (2u << 20)              /* écritures par lot */
#define VK1X_MOTS 0x20000u                     /* mots du tampon */
#define VK1X_LIGNE_MOTS 40u
#define VK1X_CMD_MOTS 22u

typedef char vk1x_ligne_check[(sizeof(V1xLigne) == VK1X_LIGNE_MOTS * 4) ? 1 : -1];
typedef char vk1x_cmd_check[(sizeof(V1xCmd) == VK1X_CMD_MOTS * 4) ? 1 : -1];

enum { X_COMPTE = 0, X_SOMME1, X_SOMME2, X_SOMME3, X_DEPOT, X_RESOLUTION, X_GROS, X_NB };

static struct {
  int ready, failed;
  Vk1Buffer cmds, lines, counts, offsets, frags, cursor, blocks, gros;
  VkDescriptorSetLayout set_layout;
  VkPipelineLayout layout;
  VkDescriptorPool pool;
  VkDescriptorSet set[2];
  VkPipeline pipe[X_NB];
  VkImageView vue[2];        /* image liée à chaque jeu de descripteurs */
  /* lot en préparation (fil VDP1) */
  V1xCmd* lot_cmds;
  V1xLigne* lot_lines;
  u32 n_cmds, n_lines;
  int frame;
  u32 tvm;
  u32 blocs[2048 / 32];      /* blocs de 256 octets de VRAM lus par les lignes du lot (commandes finies) */
  u32 blocs_cmd[2048 / 32];  /* ... et par celles de la dernière commande, peut-être encore en cours */
  /* mesures */
  unsigned long long lots, lignes, coupes_vram;
} X;

typedef struct { u32 nlines, cap, tvm, nwords; } Vk1xPush;

static VkPipeline vk1x_pipeline(int id) {
  static const char* noms[X_NB] = {"VDP1X compte", "VDP1X somme 1", "VDP1X somme 2", "VDP1X somme 3", "VDP1X dépôt", "VDP1X résolution", "VDP1X gros mots"};
  const char* corps;
  char* src;
  size_t n;
  if (X.pipe[id]) return X.pipe[id];
  switch (id) {
    case X_COMPTE: corps = "#define PASS 0\n" VDP1X_GLSL_LIGNES; break;
    case X_DEPOT: corps = "#define PASS 1\n" VDP1X_GLSL_LIGNES; break;
    case X_SOMME1: corps = VDP1X_GLSL_SOMME1; break;
    case X_SOMME2: corps = VDP1X_GLSL_SOMME2; break;
    case X_SOMME3: corps = VDP1X_GLSL_SOMME3; break;
    case X_GROS: corps = VDP1X_GLSL_GROS; break;
    default: corps = VDP1X_GLSL_RESOLUTION; break;
  }
  n = strlen(VDP1X_GLSL_COMMUN) + strlen(corps) + 1;
  src = (char*)malloc(n);
  strcpy(src, VDP1X_GLSL_COMMUN);
  strcat(src, corps);
  VkShaderModule cs = kvk_compile_glsl(src, VK_SHADER_STAGE_COMPUTE_BIT, noms[id]);
  free(src);
  if (!cs) return VK_NULL_HANDLE;
  VkComputePipelineCreateInfo cpi = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
  cpi.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  cpi.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  cpi.stage.module = cs;
  cpi.stage.pName = "main";
  cpi.layout = X.layout;
  if (vkCreateComputePipelines(g_vk.device, g_vk.pcache, 1, &cpi, NULL, &X.pipe[id]) == VK_SUCCESS) kvk_pipeline_created();
  vkDestroyShaderModule(g_vk.device, cs, NULL);
  return X.pipe[id];
}

static int vk1x_init(void) {
  const VkShaderStageFlags cs = VK_SHADER_STAGE_COMPUTE_BIT;
  const VkBufferUsageFlags su = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  const VkMemoryPropertyFlags dl = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
  if (X.ready) return 1;
  if (X.failed || !vk1_init_once()) return 0;
  X.failed = 1;
  if (!vk1_buffer(&X.cmds, (VkDeviceSize)VK1X_CMDS_MAX * sizeof(V1xCmd), su, dl) ||
      !vk1_buffer(&X.lines, (VkDeviceSize)VK1X_LIGNES_MAX * sizeof(V1xLigne), su, dl) ||
      !vk1_buffer(&X.counts, VK1X_MOTS * 4, su, dl) || !vk1_buffer(&X.offsets, VK1X_MOTS * 4, su, dl) ||
      !vk1_buffer(&X.cursor, VK1X_MOTS * 4, su, dl) || !vk1_buffer(&X.blocks, 1024 * 4, su, dl) ||
      !vk1_buffer(&X.frags, (VkDeviceSize)VK1X_FRAGS_MAX * 12, su, dl) ||
      !vk1_buffer(&X.gros, 4 + (VkDeviceSize)VK1X_MOTS * 8, su, dl))
    return 0;
  {
    VkDescriptorSetLayoutBinding b[10];
    for (int i = 0; i < 8; ++i) {
      b[i].binding = (uint32_t)i;
      b[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
      b[i].descriptorCount = 1;
      b[i].stageFlags = cs;
      b[i].pImmutableSamplers = NULL;
    }
    b[8].binding = 8;
    b[8].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    b[8].descriptorCount = 1;
    b[8].stageFlags = cs;
    b[8].pImmutableSamplers = NULL;
    b[9] = b[0];
    b[9].binding = 9;
    VkDescriptorSetLayoutCreateInfo dli = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dli.bindingCount = 10;
    dli.pBindings = b;
    vkCreateDescriptorSetLayout(g_vk.device, &dli, NULL, &X.set_layout);
    VkPushConstantRange pr = {cs, 0, sizeof(Vk1xPush)};
    VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &X.set_layout;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pr;
    vkCreatePipelineLayout(g_vk.device, &pli, NULL, &X.layout);
    VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 20}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 2}};
    VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.maxSets = 2;
    dpi.poolSizeCount = 2;
    dpi.pPoolSizes = ps;
    vkCreateDescriptorPool(g_vk.device, &dpi, NULL, &X.pool);
    for (int f = 0; f < 2; ++f) {
      VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
      dai.descriptorPool = X.pool;
      dai.descriptorSetCount = 1;
      dai.pSetLayouts = &X.set_layout;
      vkAllocateDescriptorSets(g_vk.device, &dai, &X.set[f]);
      write_buffer(X.set[f], 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, V.ram.buffer, 0x80000);
      write_buffer(X.set[f], 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, X.cmds.buffer, X.cmds.size);
      write_buffer(X.set[f], 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, X.lines.buffer, X.lines.size);
      write_buffer(X.set[f], 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, X.counts.buffer, X.counts.size);
      write_buffer(X.set[f], 4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, X.offsets.buffer, X.offsets.size);
      write_buffer(X.set[f], 5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, X.frags.buffer, X.frags.size);
      write_buffer(X.set[f], 6, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, X.cursor.buffer, X.cursor.size);
      write_buffer(X.set[f], 7, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, X.blocks.buffer, X.blocks.size);
      write_buffer(X.set[f], 9, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, X.gros.buffer, X.gros.size);
    }
  }
  for (int i = 0; i < X_NB; ++i)
    if (!vk1x_pipeline(i)) return 0;
  X.lot_cmds = (V1xCmd*)malloc(sizeof(V1xCmd) * VK1X_CMDS_MAX);
  X.lot_lines = (V1xLigne*)malloc(sizeof(V1xLigne) * VK1X_LIGNES_MAX);
  if (!X.lot_cmds || !X.lot_lines) return 0;
  X.failed = 0;
  X.ready = 1;
  return 1;
}

/* Le tampon d'image a-t-il la disposition du tracé exact (échelle 1) ? */
static int vk1x_tampon_ok(void) {
  /* tampon unique de 1024 x 512 au tracé non agrandi (vk1_taille_alloc) */
  return V.ready && V.w == 1024 && V.h == 512;
}

/* Copie d'un tableau du processeur vers un tampon du GPU, par tranches de l'anneau. */
static void vk1x_copier(Vk1Buffer* dst, const void* src, VkDeviceSize size) {
  VkDeviceSize fait = 0;
  while (fait < size) {
    VkDeviceSize n = size - fait;
    if (n > (1u << 20)) n = 1u << 20;
    void* p;
    VkDeviceSize off = ring_alloc(n, &p);
    memcpy(p, (const char*)src + fait, (size_t)n);
    VkBufferCopy region = {off, fait, n};
    vkCmdCopyBuffer(begin()->cmd, V.ring.buffer, dst->buffer, 1, &region);
    fait += n;
  }
}

static void vk1x_disp(VkCommandBuffer cmd, int id, int frame, const Vk1xPush* pc, u32 groupes) {
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, X.pipe[id]);
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, X.layout, 0, 1, &X.set[frame], 0, NULL);
  vkCmdPushConstants(cmd, X.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(*pc), pc);
  vkCmdDispatch(cmd, groupes, 1, 1);
}

/* vdp1_backend_init : images recréées, descripteurs à refaire */
static void vk1x_images_changees(void) { X.vue[0] = X.vue[1] = VK_NULL_HANDLE; }

/* Clôture du lot : tout ce qui a été rangé part vers le GPU, dans l'ordre. */
void vk1x_flush_lot(void) {
  Vk1xPush pc;
  VkCommandBuffer cmd;
  if (X.n_lines == 0) { X.n_cmds = 0; return; }
  if (!vk1x_init() || !vk1x_tampon_ok()) { X.n_cmds = X.n_lines = 0; return; }
  X.lots++;
  X.lignes += X.n_lines;
  /* écritures du processeur dans le tampon en attente (texture d'accès) : posées avant le
     tracé, comme le fait vdp1_add pour l'ancien tracé */
  if (_Ygl->vdp1IsNotEmpty[X.frame] != -1) {
    const int d = _Ygl->drawframe;
    _Ygl->drawframe = X.frame;
    vdp1_write();
    _Ygl->drawframe = d;
    _Ygl->vdp1IsNotEmpty[X.frame] = -1;
  }
  vdp1_upload_ram();
  vk1x_copier(&X.cmds, X.lot_cmds, (VkDeviceSize)X.n_cmds * sizeof(V1xCmd));
  vk1x_copier(&X.lines, X.lot_lines, (VkDeviceSize)X.n_lines * sizeof(V1xLigne));
  cmd = begin()->cmd;
  pc.nlines = X.n_lines;
  pc.cap = VK1X_FRAGS_MAX;
  pc.tvm = X.tvm;
  pc.nwords = VK1X_MOTS;
  if (X.vue[X.frame] != V.fb[X.frame].view) {
    /* les images ne changent qu'après vdp1_backend_init, qui attend le GPU */
    write_image(X.set[X.frame], 8, V.fb[X.frame].view);
    X.vue[X.frame] = V.fb[X.frame].view;
  }
  {
    /* temps GPU de chaque passe (KRONOS_TIMING) : le premier lot de chaque enregistrement */
    static KvkMarks lot_marks[VK1_BATCHES];
    static unsigned lot_gen[VK1_BATCHES];
    static const char* const lot_passes[] = {"remise à zéro", "compte", "sommes préfixes", "dépôt", "résolution", "gros mots", NULL};
    KvkMarks* mk = NULL;
    if (lot_gen[V.cur] != V.batch[V.cur].gen) {
      lot_gen[V.cur] = V.batch[V.cur].gen;
      mk = &lot_marks[V.cur];
      kvk_marks_begin(mk, cmd, "lot VDP1 exact", lot_passes);
    }
    vkCmdFillBuffer(cmd, X.counts.buffer, 0, VK_WHOLE_SIZE, 0);
    vkCmdFillBuffer(cmd, X.cursor.buffer, 0, VK_WHOLE_SIZE, 0);
    vkCmdFillBuffer(cmd, X.gros.buffer, 0, 4, 0);
    barrier(cmd);
    if (mk) kvk_mark(mk, cmd, 1);
    vk1x_disp(cmd, X_COMPTE, X.frame, &pc, (X.n_lines + 63) / 64);
    barrier(cmd);
    if (mk) kvk_mark(mk, cmd, 2);
    vk1x_disp(cmd, X_SOMME1, X.frame, &pc, VK1X_MOTS / 1024);
    barrier(cmd);
    vk1x_disp(cmd, X_SOMME2, X.frame, &pc, 1);
    barrier(cmd);
    vk1x_disp(cmd, X_SOMME3, X.frame, &pc, VK1X_MOTS / 256);
    barrier(cmd);
    if (mk) kvk_mark(mk, cmd, 3);
    vk1x_disp(cmd, X_DEPOT, X.frame, &pc, (X.n_lines + 63) / 64);
    barrier(cmd);
    if (mk) kvk_mark(mk, cmd, 4);
    vk1x_disp(cmd, X_RESOLUTION, X.frame, &pc, VK1X_MOTS / 64);
    barrier(cmd);
    if (mk) kvk_mark(mk, cmd, 5);
    vk1x_disp(cmd, X_GROS, X.frame, &pc, 64);
    barrier(cmd);
    if (mk) kvk_mark(mk, cmd, 6);
  }
  X.n_cmds = X.n_lines = 0;
  memset(X.blocs, 0, sizeof(X.blocs));
  memset(X.blocs_cmd, 0, sizeof(X.blocs_cmd));
}

/* Une écriture du processeur dans la VRAM du VDP1 touche-t-elle une rangée de texture lue par
   une ligne du lot ouvert ? (Les tables de couleurs et de Gouraud sont déjà recopiées par le
   marcheur.) en_cours : le VDP1 trace encore la dernière commande (vdp1.c, Vdp1RamWrite*) ; ses
   rangées ne comptent pas : le marcheur l'a rangée d'un coup à son départ, mais le VDP1 lit sa
   texture au fil du tracé, et un accès du processeur l'arrête (Vdp1AccesProcesseur) : ce que le
   processeur écrit pendant ce tracé est lu par le VDP1 (intro de YU-NO : texture du film écrite par
   le SH-2 pendant le tracé du sprite). Approximation : aussi pour les rangées déjà tracées. */
static int vk1x_bloc(const u32* t, u32 b) { return (t[b >> 5] >> (b & 31)) & 1; }
int vk1x_vram_lue(u32 adr, int taille, int en_cours) {
  u32 b0 = (adr & 0x7FFFF) >> 8, b1 = ((adr + (u32)taille - 1) & 0x7FFFF) >> 8;
  if (X.n_lines == 0) return 0;
  if (vk1x_bloc(X.blocs, b0) || vk1x_bloc(X.blocs, b1)) return 1;
  return !en_cours && (vk1x_bloc(X.blocs_cmd, b0) || vk1x_bloc(X.blocs_cmd, b1));
}

/* Fil VDP1 : une commande du marcheur (les lignes qui suivent s'y rapportent). */
void vk1x_cmd(const V1xCmd* c) {
  if (!vk1x_init()) return;
  if (X.n_cmds >= VK1X_CMDS_MAX || (X.n_lines && (c->tvmr & 7) != X.tvm)) vk1x_flush_lot();
  if (X.n_lines == 0) {
    X.frame = _Ygl->drawframe & 1;
    X.tvm = c->tvmr & 7;
  }
  /* la commande précédente est finie : ses rangées rejoignent celles des commandes finies */
  for (int k = 0; k < 2048 / 32; k++) { X.blocs[k] |= X.blocs_cmd[k]; X.blocs_cmd[k] = 0; }
  X.lot_cmds[X.n_cmds++] = *c;
}

void vk1x_ligne(const V1xLigne* l) {
  if (!X.ready || X.n_cmds == 0) return;
  if (X.n_lines >= VK1X_LIGNES_MAX) {
    V1xCmd c = X.lot_cmds[X.n_cmds - 1];
    vk1x_flush_lot();
    vk1x_cmd(&c);
  }
  X.lot_lines[X.n_lines] = *l;
  X.lot_lines[X.n_lines].cmd = X.n_cmds - 1;
  X.n_lines++;
  if (l->spr_read) {
    /* octets de la rangée : tex_base en mots, largeur selon le mode de couleur */
    const V1xCmd* c = &X.lot_cmds[X.n_cmds - 1];
    u32 cm = (c->pmod >> 3) & 7, w = c->w;
    u32 debut = (l->tex_base << 1) & 0x7FFFF, n = cm <= 1 ? (w + 1) / 2 : cm <= 4 ? w : 2 * w, b;
    for (b = debut >> 8; b <= ((debut + n - 1) >> 8); b++) X.blocs_cmd[(b & 2047) >> 5] |= 1u << (b & 31);
  }
}

void vk1x_report(void) {
  if (getenv("KRONOS_VK_TRACE"))
    YuiMsg("[vdp1 exact] %llu lots, %llu lignes, %llu coupés par la VRAM\n", X.lots, X.lignes, X.coupes_vram);
}
void vk1x_note_coupe_vram(void) { X.coupes_vram++; }

static void vk1x_deinit(void) {
  VkDevice d = g_vk.device;
  if (!X.ready && !X.failed) return;
  vk1x_report();
  for (int i = 0; i < X_NB; ++i)
    if (X.pipe[i]) vkDestroyPipeline(d, X.pipe[i], NULL);
  if (X.layout) vkDestroyPipelineLayout(d, X.layout, NULL);
  if (X.set_layout) vkDestroyDescriptorSetLayout(d, X.set_layout, NULL);
  if (X.pool) vkDestroyDescriptorPool(d, X.pool, NULL);
  vk1_buffer_destroy(&X.cmds);
  vk1_buffer_destroy(&X.lines);
  vk1_buffer_destroy(&X.counts);
  vk1_buffer_destroy(&X.offsets);
  vk1_buffer_destroy(&X.frags);
  vk1_buffer_destroy(&X.cursor);
  vk1_buffer_destroy(&X.blocks);
  vk1_buffer_destroy(&X.gros);
  free(X.lot_cmds);
  free(X.lot_lines);
  memset(&X, 0, sizeof(X));
}
