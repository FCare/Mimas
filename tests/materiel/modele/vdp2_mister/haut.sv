// Haut de simulation : le VDP1 et le VDP2 du cœur MiSTer reliés comme dans Saturn.sv (sortie du
// tampon du VDP1 vers le VDP2, signaux de temps du VDP2 vers le VDP1). Le VDP1 ne trace pas : il
// affiche le tampon 0, chargé par le banc (vdp2sim.cpp), sans effacement ni changement (FBCR = 3).
import VDP2_PKG::*;
module haut (
	input             CLK,
	input             RST_N,
	input             CE_R,
	input             CE_F,
	input      [15:0] DI,
	input             CS2_N,
	input             AD_N,
	input             DTEN_N,
	input             REQ_N,
	input      [15:0] SIM_TVMR,
	input             SIM_PAL,
	output     [17:1] RA0_A,
	output     [16:1] RA1_A,
	output            RA_RD,
	input      [31:0] RA0_Q,
	input      [31:0] RA1_Q,
	output     [17:1] RB0_A,
	output     [16:1] RB1_A,
	output            RB_RD,
	input      [31:0] RB0_Q,
	input      [31:0] RB1_Q,
	output     [17:1] FB0_A,
	input      [15:0] FB0_Q,
	output     [17:1] FB1_A,
	input      [15:0] FB1_Q,
	output      [7:0] R,
	output      [7:0] G,
	output      [7:0] B,
	output            DCE_R,
	output            DCE_F_O,
	output            FIELD_O,
	output            HBL_N,
	output            VBL_N,
	output     [15:0] DBG_TVMD,
	output     [15:0] DBG_BGON,
	output     [15:0] DBG_PAL
);
	assign DBG_TVMD = vdp2.REGS.TVMD;
	assign DBG_BGON = vdp2.REGS.BGON;
	assign DBG_PAL = {vdp2.DCOL.R, vdp2.DCOL.G};
	wire DCE_F, HTIM_N, VTIM_N;
	wire [15:0] FBDI, FBDO, DO1, DO2;
	wire [63:0] RA_D, RB_D;
	wire [7:0] RA_WE, RB_WE;
	wire [15:0] FB0_D, FB1_D;
	wire [1:0] FB0_WE, FB1_WE;
	wire FB0_RD, FB1_RD;
	wire DCLK, HS_N, VS_N, FIELD, INTERLACE;
	assign DCE_F_O = DCE_F;
	assign FIELD_O = FIELD;
	wire [2:0] HRES;
	wire [1:0] VRES;
	VDP1 vdp1 (
		.CLK(CLK), .RST_N(RST_N), .CE_R(CE_R), .CE_F(CE_F), .EN(1'b1), .RES_N(1'b1),
		.DI(16'h0000), .DO(DO1), .CS_N(1'b1), .AD_N(1'b1), .DTEN_N(1'b1), .REQ_N(1'b1), .RDY_N(),
		.IRQ_N(), .DCE_R(DCE_R), .DCE_F(DCE_F), .HTIM_N(HTIM_N), .VTIM_N(VTIM_N), .VOUTI(FBDO), .VOUTO(FBDI),
		.VRAM_A(), .VRAM_D(), .VRAM_Q(16'h8000), .VRAM_WE(), .VRAM_RD(), .VRAM_BLEN(), .VRAM_RDY(1'b1),
		.FB0_A(FB0_A), .FB0_D(FB0_D), .FB0_Q(FB0_Q), .FB0_WE(FB0_WE), .FB0_RD(FB0_RD),
		.FB1_A(FB1_A), .FB1_D(FB1_D), .FB1_Q(FB1_Q), .FB1_WE(FB1_WE), .FB1_RD(FB1_RD),
		.FB_RDY(1'b1), .FB_MODE3(), .FAST(1'b0), .BLUR_MESH(1'b0), .DBG_EXT(8'h00),
		.SIM_TVMR(SIM_TVMR), .SIM_FBCR(16'h0003), .SIM_START(1'b0));
	VDP2 vdp2 (
		.CLK(CLK), .RST_N(RST_N), .CE_R(CE_R), .CE_F(CE_F), .RES_N(1'b1),
		.DI(DI), .DO(DO2), .CS_N(CS2_N), .AD_N(AD_N), .DTEN_N(DTEN_N), .REQ_N(REQ_N), .RDY_N(),
		.VINT_N(), .HINT_N(), .DCE_R(DCE_R), .DCE_F(DCE_F), .HTIM_N(HTIM_N), .VTIM_N(VTIM_N),
		.FBDI(FBDI), .FBDO(FBDO), .PAL(SIM_PAL), .EXLAT_N(1'b1),
		.RA0_A(RA0_A), .RA1_A(RA1_A), .RA_D(RA_D), .RA_WE(RA_WE), .RA_RD(RA_RD), .RA0_Q(RA0_Q), .RA1_Q(RA1_Q),
		.RB0_A(RB0_A), .RB1_A(RB1_A), .RB_D(RB_D), .RB_WE(RB_WE), .RB_RD(RB_RD), .RB0_Q(RB0_Q), .RB1_Q(RB1_Q),
		.R(R), .G(G), .B(B), .DCLK(DCLK), .HS_N(HS_N), .VS_N(VS_N), .HBL_N(HBL_N), .VBL_N(VBL_N),
		.FIELD(FIELD), .INTERLACE(INTERLACE), .HRES(HRES), .VRES(VRES), .SCRN_EN(8'hFF), .DBG_EXT(8'h00));
endmodule
