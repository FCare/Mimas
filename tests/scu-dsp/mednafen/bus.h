// Bus vus par le DMA du DSP de Mednafen : chaque accès est rendu au banc.
// Inclus dans l'espace de noms MDFN_IEN_SS, avant le code extrait de scu.inc.
void banc_ecrit(int bus, uint32 adr, int taille, uint32 val);
uint32 banc_lit(int bus, uint32 adr, int taille);
extern int32 banc_cout_mot;   // cycles retirés à T0_Until par mot transféré
static uint8 WorkRAMH[4];
template<typename T> static INLINE void ne16_wbo_be(uint8*, uint32 adr, uint32 val) { banc_ecrit(2, 0x06000000 | adr, sizeof(T), val); }
template<typename T> static INLINE uint32 ne16_rbo_be(uint8*, uint32 adr) { return banc_lit(2, 0x06000000 | adr, sizeof(T)); }
template<typename T, bool IsWrite, bool SecondPhase = false>
static INLINE void BBusRW_DB(uint32 A, uint16* DB, int32*, int32* dma_time_thing = NULL, int32* = NULL)
{
 if(IsWrite) banc_ecrit(1, A, 2, *DB); else *DB = banc_lit(1, A, 2);
 if(dma_time_thing && SecondPhase) *dma_time_thing -= banc_cout_mot;
}
template<typename T>
static INLINE void ABus_Write_DB32(uint32 A, uint32 DB32, int32*, int32* dma_time_thing = NULL, int32* = NULL)
{
 banc_ecrit(0, A, 4, DB32);
 if(dma_time_thing) *dma_time_thing -= banc_cout_mot;
}
static INLINE uint32 ABus_Read(uint32 A, int32*, int32* dma_time_thing = NULL, int32* = NULL)
{
 if(dma_time_thing) *dma_time_thing -= banc_cout_mot;
 return banc_lit(0, A, 4);
}
