// Cartouche du bus A : identifiant lu en 24FFFFFFH (octet bas du mot en 04FFFFFEH), puis vérifications selon
// la cartouche branchée (kronos-run : option kronos_addon_cartridge, sauvegarde de 512 Ko par défaut ;
// lancer.sh : CARTOUCHE=...). Pas de manuel dans les sources : Mednafen (cart/backup.cpp, cart/extram.cpp).
// Sauvegarde : un octet par mot aux adresses impaires de 04000000H, octet haut relu FFH. Extension de RAM :
// 1 Mo (ID 5AH : deux blocs de 512 Ko en 02400000H et 02600000H, repliés tous les 512 Ko) ou 4 Mo (5CH).
#include "banc.h"

#define ID_CART REG8(0x24FFFFFF)

void tests_cartouche(void) {
  u32 id = ID_CART, i, ok;
  bm_section("CARTOUCHE");
  bm_ref("CART MEDNAFEN");
  bm_releve("CARTOUCHE IDENTIFIANT", id);
  if (id >= 0x21 && id <= 0x24) {
    const u32 a = 0x24000000u + 0x7FF00u;        // vers la fin de 512 Ko de données (octets impairs)
    u8 s1 = REG8(a + 1), s3 = REG8(a + 3);
    REG8(a + 1) = 0xA7;
    bm_verifie("SAUVEGARDE : OCTET IMPAIR", 0xA7, REG8(a + 1));
    bm_verifie("SAUVEGARDE : OCTET PAIR FF", 0xFF, REG8(a));
    REG16(a + 2) = 0x1234;
    bm_verifie("SAUVEGARDE : MOT, OCTET BAS", 0x34, REG8(a + 3));
    bm_verifie("SAUVEGARDE : MOT RELU", 0xFF34, REG16(a + 2));
    REG8(a + 1) = s1; REG8(a + 3) = s3;
  } else if (id == 0x5A || id == 0x5C) {
    volatile u32 *b0 = (volatile u32 *)0x22400000u, *b1 = (volatile u32 *)0x22600000u;
    for (i = 0; i < 64; i++) { b0[i] = 0x5A000000u + i; b1[i] = 0xC3000000u + i; }
    for (ok = 0, i = 0; i < 64; i++) ok += (b0[i] == 0x5A000000u + i) + (b1[i] == 0xC3000000u + i);
    bm_verifie("EXTENSION RAM : DEUX BLOCS", 128, ok);
    REG16(0x22400100) = 0xBEEF;
    REG8(0x22400103) = 0x77;
    bm_verifie("EXTENSION RAM : 16 ET 8 BITS", 0xBEEF0077u, REG32(0x22400100) & 0xFFFF00FFu);
    if (id == 0x5A) {
      REG32(0x22400200) = 0x13572468u;
      bm_verifie("EXTENSION 1 MO : REPLI A 512 KO", 0x13572468u, REG32(0x22480200));
    } else {
      REG32(0x22400200) = 0x13572468u; REG32(0x22480200) = 0x0u;
      bm_verifie("EXTENSION 4 MO : PAS DE REPLI", 0x13572468u, REG32(0x22400200));
    }
  }
}
