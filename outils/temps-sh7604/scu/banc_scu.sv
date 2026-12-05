// Banc : le SH7604 maître et le SCU de MiSTer, câblés comme dans rtl/Saturn/Saturn.sv. Les
// zones CS1 et CS2 du processeur vont au SCU (bus A : cartouche, bloc CD ; bus B : VDP1, VDP2,
// SCSP ; registres du SCU), CS0 et CS3 au modèle de mémoire en C++. Les bus A, B et C du SCU
// sortent du module : le C++ y branche ses modèles de cibles et la RAM haute (bus C, pour les
// DMA). WAIT_N du processeur = attente du SCU et attente externe venue du C++ (DCC.sv sur CS0),
// comme `assign WAIT_N = WTIN_N & ~MEM_WAIT` dans DCC.sv.
// Modèle partagé : le banc des DMA et interruptions du SCU (fil processeurs annexes) s'en sert
// aussi ; les entrées d'interruption du SCU sont donc des ports.
module banc_scu (
  input         CLK,
  input         RST_N,
  input         CE_R,
  input         CE_F,
  input         RES_N,
  input         EXT_WAIT_N,      // attente externe (CS0, DCC.sv), tenue par le C++
  // bus du processeur, vers les mémoires CS0 et CS3 en C++
  output [26:0] A,
  input  [31:0] MEM_DI,
  output [31:0] DO,
  output        BS_N,
  output        CS0_N,
  output        CS1_N,
  output        CS2_N,
  output        CS3_N,
  output        RD_WR_N,
  output [3:0]  WE_N,
  output        RD_N,
  output        CPU_WAIT_N,       // ce que voit le processeur (pour l'étude)
  // bus C côté SCU (DMA vers la RAM haute)
  output [24:0] ECA,
  input  [31:0] ECDI,
  output [31:0] ECDO,
  output [3:0]  ECDQM_N,
  output        ECRD_WR_N,
  output        ECCS3_N,
  output        ECRD_N,
  input         ECWAIT_N,
  // bus A
  output [25:0] AA,
  input  [15:0] ADI,
  output [15:0] ADO,
  output        AAS_N,
  output        ACS0_N,
  output        ACS1_N,
  output        ACS2_N,
  input         AWAIT_N,
  input         AIRQ_N,
  output        ARD_N,
  output        AWRL_N,
  output        AWRU_N,
  // bus B
  input  [15:0] BDI,
  output [15:0] BDO,
  output        BADDT_N,
  output        BDTEN_N,
  output        BREQ_N,
  output        BCS1_N,
  input         BRDY1_N,
  output        BCS2_N,
  input         BRDY2_N,
  output        BCSS_N,
  input         BRDYS_N,
  // interruptions vers le SCU, niveau d'interruption vers le processeur
  input         IRQ1_N,
  input         IRQV_N,
  input         IRQH_N,
  input         IRQL_N,
  input         IRQS_N,
  input         MIREQ_N,
  output [3:0]  CIRL_N);

  wire CE_N, OE_N, IVECF_N, RFS, BGR_N, DACK0, DACK1, FTOA, FTOB, TXD, SCKO, WDTOVF_N;
  wire [31:0] EDI;
  wire [31:0] SCU_DO;
  wire SCU_WAIT_N, CBREQ_N;
  wire [1:0] AFC;
  wire ATIM0_N, ATIM1_N, ATIM2_N, ECBURST, ECRFS;

  assign CPU_WAIT_N = SCU_WAIT_N & EXT_WAIT_N;
  // zones du SCU, et lecture du vecteur d'interruption (le SCU le place sur CDO pendant IVECF)
  wire [31:0] DI = (!CS1_N || !CS2_N || !IVECF_N) ? SCU_DO : MEM_DI;

  SH7604 #(.UBC_DISABLE(1), .SCI_DISABLE(1), .BUS_AREA_TIMIMG(4'b0111), .BUS_SIZE_BYTE_DISABLE(1)) MSH (
    .CLK(CLK), .RST_N(RST_N), .CE_R(CE_R), .CE_F(CE_F), .EN(1'b1),
    .RES_N(RES_N), .NMI_N(1'b1), .IRL_N(CIRL_N),
    .A(A), .DI(DI), .DO(DO), .BS_N(BS_N), .CS0_N(CS0_N), .CS1_N(CS1_N), .CS2_N(CS2_N), .CS3_N(CS3_N),
    .RD_WR_N(RD_WR_N), .CE_N(CE_N), .OE_N(OE_N), .WE_N(WE_N), .RD_N(RD_N), .IVECF_N(IVECF_N), .RFS(RFS),
    .EA(27'd0), .EDI(EDI), .EDO(32'd0), .EBS_N(1'b1), .ECS0_N(1'b1), .ECS1_N(1'b1), .ECS2_N(1'b1), .ECS3_N(1'b1),
    .ERD_WR_N(1'b1), .ECE_N(1'b1), .EOE_N(1'b1), .EWE_N(4'hF), .ERD_N(1'b1), .EIVECF_N(1'b1),
    .WAIT_N(CPU_WAIT_N), .BRLS_N(CBREQ_N), .BGR_N(BGR_N),
    .DREQ0(1'b1), .DACK0(DACK0), .DREQ1(1'b1), .DACK1(DACK1),
    .FTOA(FTOA), .FTOB(FTOB), .FTCI(1'b1), .FTI(1'b1),
    .RXD(1'b1), .TXD(TXD), .SCKO(SCKO), .SCKI(1'b1),
    .WDTOVF_N(WDTOVF_N),
    .MD(6'b001000),
    .FAST(1'b0));

  SCU #(.RAMH_SLOW(1'b0)) SCU (
    .CLK(CLK), .RST_N(RST_N), .CE_R(CE_R), .CE_F(CE_F), .RES_N(RES_N),
    .CA(A[24:0]), .CDI(DO), .CDO(SCU_DO), .CCS1_N(CS1_N), .CCS2_N(CS2_N), .CCS3_N(CS3_N),
    .CRD_WR_N(RD_WR_N), .CDQM_N(WE_N), .CRD_N(RD_N), .CWAIT_N(SCU_WAIT_N), .CIVECF_N(IVECF_N),
    .CIRL_N(CIRL_N), .CBREQ_N(CBREQ_N), .CBACK_N(BGR_N),
    .ECA(ECA), .ECDI(ECDI), .ECDO(ECDO), .ECDQM_N(ECDQM_N), .ECRD_WR_N(ECRD_WR_N), .ECCS3_N(ECCS3_N),
    .ECRD_N(ECRD_N), .ECBURST(ECBURST), .ECRFS(ECRFS), .ECWAIT_N(ECWAIT_N),
    .AA(AA), .ADI(ADI), .ADO(ADO), .AFC(AFC), .AAS_N(AAS_N), .ACS0_N(ACS0_N), .ACS1_N(ACS1_N), .ACS2_N(ACS2_N),
    .AWAIT_N(AWAIT_N), .AIRQ_N(AIRQ_N), .ARD_N(ARD_N), .AWRL_N(AWRL_N), .AWRU_N(AWRU_N),
    .ATIM0_N(ATIM0_N), .ATIM1_N(ATIM1_N), .ATIM2_N(ATIM2_N),
    .BDI(BDI), .BDO(BDO), .BADDT_N(BADDT_N), .BDTEN_N(BDTEN_N), .BREQ_N(BREQ_N),
    .BCS1_N(BCS1_N), .BRDY1_N(BRDY1_N), .IRQ1_N(IRQ1_N), .BCS2_N(BCS2_N), .BRDY2_N(BRDY2_N),
    .IRQV_N(IRQV_N), .IRQH_N(IRQH_N), .IRQL_N(IRQL_N), .BCSS_N(BCSS_N), .BRDYS_N(BRDYS_N), .IRQS_N(IRQS_N),
    .MIREQ_N(MIREQ_N),
    .FAST(1'b0));
endmodule
