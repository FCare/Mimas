// Banc : le SH7604 maître de MiSTer, câblé comme dans rtl/Saturn/Saturn.sv (MD, tailles de
// bus, mode de temporisation des zones), le bus sorti vers le modèle de mémoire en C++.
module banc (
  input         CLK,
  input         RST_N,
  input         CE_R,
  input         CE_F,
  input         RES_N,
  input         WAIT_N,
  output [26:0] A,
  input  [31:0] DI,
  output [31:0] DO,
  output        BS_N,
  output        CS0_N,
  output        CS1_N,
  output        CS2_N,
  output        CS3_N,
  output        RD_WR_N,
  output [3:0]  WE_N,
  output        RD_N);

  wire CE_N, OE_N, IVECF_N, RFS, BGR_N, DACK0, DACK1, FTOA, FTOB, TXD, SCKO, WDTOVF_N;
  wire [31:0] EDI;

  SH7604 #(.UBC_DISABLE(1), .SCI_DISABLE(1), .BUS_AREA_TIMIMG(4'b0111), .BUS_SIZE_BYTE_DISABLE(1)) MSH (
    .CLK(CLK), .RST_N(RST_N), .CE_R(CE_R), .CE_F(CE_F), .EN(1'b1),
    .RES_N(RES_N), .NMI_N(1'b1), .IRL_N(4'hF),
    .A(A), .DI(DI), .DO(DO), .BS_N(BS_N), .CS0_N(CS0_N), .CS1_N(CS1_N), .CS2_N(CS2_N), .CS3_N(CS3_N),
    .RD_WR_N(RD_WR_N), .CE_N(CE_N), .OE_N(OE_N), .WE_N(WE_N), .RD_N(RD_N), .IVECF_N(IVECF_N), .RFS(RFS),
    .EA(27'd0), .EDI(EDI), .EDO(32'd0), .EBS_N(1'b1), .ECS0_N(1'b1), .ECS1_N(1'b1), .ECS2_N(1'b1), .ECS3_N(1'b1),
    .ERD_WR_N(1'b1), .ECE_N(1'b1), .EOE_N(1'b1), .EWE_N(4'hF), .ERD_N(1'b1), .EIVECF_N(1'b1),
    .WAIT_N(WAIT_N), .BRLS_N(1'b1), .BGR_N(BGR_N),
    .DREQ0(1'b1), .DACK0(DACK0), .DREQ1(1'b1), .DACK1(DACK1),
    .FTOA(FTOA), .FTOB(FTOB), .FTCI(1'b1), .FTI(1'b1),
    .RXD(1'b1), .TXD(TXD), .SCKO(SCKO), .SCKI(1'b1),
    .WDTOVF_N(WDTOVF_N),
    .MD(6'b001000),
    .FAST(1'b0));
endmodule
