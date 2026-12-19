// Socle du banc de test matériel : types, registres, console, enregistrement des résultats.
#ifndef BANC_H
#define BANC_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed short s16;
typedef signed int s32;

#define REG8(a) (*(volatile u8 *)(a))
#define REG16(a) (*(volatile u16 *)(a))
#define REG32(a) (*(volatile u32 *)(a))

// ---- Bloc de résultats, lu par kronos-run (--banc) et par outils/rapport.py -------------
// Adresse fixe en mémoire de travail haute. Tout est gros-boutiste.
//   +0x00  "KBM1"
//   +0x04  état : 0 en cours, 1 terminé
//   +0x08  nombre d'entrées
//   +0x0C  scène demandée à la capture (0 : aucune) ; change à chaque nouvelle scène
//   +0x10  nombre de relevés de zone
//   +0x40  entrées de 64 octets (struct bm_entree)
//   +0x1DF00  relevés de zone (struct bm_releve), pour les premiers écarts de zone (8 au plus)
#define BM_BLOC 0x06080000
#define BM_SCENE (BM_BLOC + 0x24000)   // image attendue de la scène en cours (rom/scenes.c)
#define BM_MAX_ENTREES 1915   // (0x1DF00 - 0x40) / 64
#define BM_MAX_RELEVES 8

#define BM_CONFORME 1
#define BM_ECART 2
#define BM_RELEVE 3     // valeur relevée sans verdict (la doc ne tranche pas)
// drapeaux
#define BM_PROVISOIRE 0x01   // attendu déduit de la doc mais à confirmer sur le matériel

struct bm_entree {
  char nom[28];
  char ref[12];      // référence dans la doc Sega (manuel et section)
  u32 attendu;
  u32 obtenu;
  u32 aux0, aux1;    // zone : aux0 = x<<16|y du premier écart, aux1 = attendu<<16|obtenu
  u8 statut, drapeaux;
  u16 section;
  u32 reserve;
};

// Zone de vérification du tampon d'image du VDP1.
#define ZL 32
#define ZH 24
struct bm_releve {
  u32 entree;
  u32 origine;       // x<<16|y de la zone à l'écran
  u16 attendu[ZH][ZL];
  u16 obtenu[ZH][ZL];
};

void bm_init(void);
void bm_affichage(void);                  // remet l'affichage de texte en place (registres, police, couleurs)
void bm_section(const char *nom);
void bm_ref(const char *ref);            // référence doc des vérifications suivantes
void bm_provisoire(void);                // marque la vérification suivante PROVISOIRE
int bm_verifie(const char *nom, u32 attendu, u32 obtenu);
void bm_releve(const char *nom, u32 valeur);
struct bm_entree *bm_derniere(void);
struct bm_releve *bm_nouveau_releve(void);
void bm_scene(u32 numero);               // signale la scène à capturer et la tient 8 images
void bm_fin(void);
void bm_ecarts(void);                    // pages des écarts (dix par page), pour lecture sur console

void attente_vblank(void);
u32 bm_tics_vers_reels(u32 t);
u32 bm_tics_nominaux(void);
u32 bm_phi_hz(void);          // fréquence de l'horloge du système (φ) selon la norme et l'horloge   // tics du FRT par image selon la norme et l'horloge (320 ou 352)
void bm_attend_images(u32 n);              // attente au FRT (écran éteint)
void sc_modele_eteint(const char *nom, const char *ref, u16 tvmd);   // scène écran éteint (DISP = 0)            // tics du FRT mesurés -> tics nominaux (rythme du FRT de l'émulateur corrigé)               // attend le début du prochain retour de trame
void ecrit(int col, int lig, int palette, const char *texte);
void ecrit_hex(int col, int lig, int palette, u32 v, int chiffres);
void ecrit_dec(int col, int lig, int palette, u32 v);

void tests_vdp1(void);
void tests_scenes(void);
void tests_plans(void);
void tests_registres(void);
void sc_provisoire(void);
void sc_tolerance(u32 t);
void sc_modele(const char *nom, const char *ref);   // scène dont l'image attendue vient du modèle de l'hôte
void bm_scene_sans_attente(u32 numero);
void sc_modele_vdp1(const char *nom, const char *ref);
void sc_modele_sim(const char *nom, const char *ref);
void sc_modele_oracle(const char *nom, const char *ref);   // attendu de l'oracle du rendu (ORA1)    // attendu du VDP2 du cœur MiSTer simulé   // scène de tracé du VDP1 (état KBV1 déjà rangé)
void tests_trace(void);
// Scène à modèle dont l'image change à la ligne `ligne` : à chaque image, adr[i] reçoit nouv[i] au
// début de la ligne et anc[i] au retour vertical. adr : registre VDP2 (< 0x200), 0x100000 + décalage
// en CRAM, sinon décalage en VRAM. Au plus 25 changements.
void sc_modele_coupe(const char *nom, const char *ref, int ligne, int n, const u32 *adr, const u16 *anc, const u16 *nouv);
// Variante à plusieurs lignes : le changement i a lieu au début de la ligne lignes[i] (croissantes).
// Changement au milieu de la ligne `ligne`, vers le point `point` (relevé par HCNT, liste « KBL3 »).
void sc_modele_milieu(const char *nom, const char *ref, int ligne, int point, int n, const u32 *adr, const u16 *anc, const u16 *nouv);
// Changement par interruption de la minuterie 0 de la SCU à la ligne `ligne` (liste « KBL1 »).
void sc_modele_it(const char *nom, const char *ref, int ligne, int n, const u32 *adr, const u16 *anc, const u16 *nouv);
void sc_modele_coupes(const char *nom, const char *ref, int n, const u16 *lignes, const u32 *adr, const u16 *anc, const u16 *nouv);

// ---- État de scène pour le modèle de référence sur l'hôte (modele/vdp2ref.c) ------------
// Rangé en mémoire de travail basse : "KBE1", +4 registres du VDP2 tels qu'écrits (0x120
// octets), +0x200 CRAM, +0x2000 tampon de sprites présenté (512 x 256 mots), +0x42000 VRAM.
#define BM_ETAT 0x00200000
void v2w(unsigned registre, u16 valeur);   // écrit un registre du VDP2 et en garde la valeur
u16 v2r(unsigned registre);                // dernière valeur écrite
void bm_etat_tampon(void);                 // copie le tampon de tracé du VDP1 (à appeler avant de le présenter)
void bm_etat_scene(int avec);              // avec = 1 : copie registres, CRAM et VRAM ; 0 : pas d'état pour cette scène
void tests_cache(void);
void tests_smpc(void);
void tests_smpc_fin(void);   // fin du script du SMPC (CDOFF, CDON), après le CD et le SCSP
void tests_cd(void);
void tests_scsp(void);
void tests_scsp_tranches(void);   // rom/scsp_tranche.c : sortie des tranches par le DSP (EFREG0)
void tests_sh2(void);
void tests_sh2_durees(void);   // rom/sh2_durees.c : durées du multiplieur et du diviseur (attendus MiSTer)
void tests_esclave(void);
void tests_sauvegarde(void);
void tests_sh2_suite(void);
void tests_cartouche(void);
void tests_manettes(void);     // rom/manettes.c : manettes de tous types selon le manuel    // rom/cartouche.c : cartouche du bus A selon son identifiant    // rom/sh2_suite.c : FRT, WDT, SCI, DMAC, UBC   // rom/sauvegarde.c : mémoire sauvegardée interne   // rom/esclave.c : SH-2 esclave (SSHON, SSHOFF, MINIT, SINIT)
void tests_sh7604(void);   // rom/sh7604.c : exceptions, INTC, DMAC, BSC, veille
void tests_scu(void);    // rom/scu.c : minuteries de la SCU dans la machine    // rom/sh2.c : DIVU, DMAC, FRT du SH7604   // rom/scsp.c : SCSP vu du SH-2 (mémoire du son, minuteries)     // rom/cd.c : bloc CD (commandes et réponses)   // rom/smpc.c : commandes du SMPC contre le SMPC de MiSTer simulé

#endif
