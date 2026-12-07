// Lecteur Video CD de Kronos : socle commun au module et au lecteur (types, registres, bloc CD).
// Programme libre (GPL v2 ou plus, comme Kronos), écrit pour la ROM de la carte MPEG émulée.
#ifndef SOCLE_H
#define SOCLE_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed int s32;

#define REG8(a) (*(volatile u8 *)(a))
#define REG16(a) (*(volatile u16 *)(a))
#define REG32(a) (*(volatile u32 *)(a))

// Bloc CD (manuel du bloc CD de Sega, « CD communication interface »)
#define HIRQ   REG16(0x25890008)
#define CR1    REG16(0x25890018)
#define CR2    REG16(0x2589001C)
#define CR3    REG16(0x25890020)
#define CR4    REG16(0x25890024)
#define DONNEE16 REG16(0x25818000)
#define DONNEE32 REG32(0x25818000)
#define CMOK   0x0001
#define DRDY   0x0002
#define CSCT   0x0004
#define MPED   0x0800

extern u16 rep[4];   // réponse de la dernière commande (CR1 à CR4)

// Envoie une commande au bloc CD et attend CMOK ; rend 0 si le bloc ne répond pas.
static inline int commande(u16 c1, u16 c2, u16 c3, u16 c4) {
  u32 i;
  HIRQ = (u16)~CMOK;
  CR1 = c1; CR2 = c2; CR3 = c3; CR4 = c4;
  for (i = 0; i < 4000000; i++) if (HIRQ & CMOK) break;
  rep[0] = CR1; rep[1] = CR2; rep[2] = CR3; rep[3] = CR4;
  return i < 4000000;
}

// Attend un drapeau de HIRQ (attente active, au plus n tours) puis l'efface ; rend 0 sans lui.
static inline int attend_hirq(u16 bit, u32 n) {
  u32 i;
  for (i = 0; i < n; i++) if (HIRQ & bit) { HIRQ = (u16)~bit; return 1; }
  return 0;
}

// Prend n secteurs de 2048 octets de la partition p (Get Then Delete Sector Data, 63H) vers dst.
static inline int prend_secteurs(u32 p, u32 n, u32 *dst) {
  u32 i;
  commande(0x6300, 0, (u16)(p << 8), (u16)n);
  for (i = 0; i < 4000000; i++) if (HIRQ & DRDY) break;
  if (i >= 4000000) return 0;
  for (i = 0; i < n * 512; i++) dst[i] = DONNEE32;
  commande(0x0600, 0, 0, 0);   // fin du transfert
  return 1;
}

#endif
