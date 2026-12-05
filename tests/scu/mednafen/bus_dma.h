/* Ce que le moteur de DMA de Mednafen attend du reste de Mednafen : les bus du banc.
   Bus A : chaque mot est une fonction de son adresse ; bus B : toujours 5678H ; bus C : RAM
   haute, octets dans l'ordre du 68000 et du SH-2 (gros-boutiste). */
static sscpu_timestamp_t SCU_DMA_TimeCounter, SCU_DMA_RunUntil;
static int32 SCU_DMA_ReadOverhead;
static uint32 SCU_DMA_VDP1WriteIgnoreKludge;
static uint32 DMA_ReadABus(uint32 a) { return (uint32)mot_bus_a(a) << 16 | mot_bus_a(a + 2); }
static uint32 DMA_ReadBBus(uint32) { return 0x56785678; }
static uint32 DMA_ReadCBus(uint32 a) { a &= 0xFFFFC; return (uint32)WorkRAMH[a] << 24 | WorkRAMH[a + 1] << 16 | WorkRAMH[a + 2] << 8 | WorkRAMH[a + 3]; }
template<typename T> static void ABus_Write_DB32(uint32, uint32, void *, int32 *) { }
template<typename T, bool w> static void BBusRW_DB(uint32, uint16 *, void *, int32 *) { }
template<typename T> static void ne16_wbo_be(uint8 *ram, uint32 a, uint32 v) {
  for (unsigned b = 0; b < sizeof(T); b++) ram[(a + b) & 0xFFFFF] = (uint8)(v >> (8 * (sizeof(T) - 1 - b)));
}
static void RecalcDMAHalt(void) { }
