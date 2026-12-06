// Banc des attentes du bus B côté VDP2 : le VDP2 du cœur MiSTer seul, son bus B piloté par le C++
// comme le pilote la SCU (SCU.sv, états BBUS_*), sa VRAM servie comme sdram1.sv (voir
// tests/materiel/modele/vdp2_mister/vdp2sim.cpp). Sorties de débogage : compteurs H et V.
import VDP2_PKG::*;
module haut_bbus (
	input             CLK,
	input             RST_N,
	input             CE_R,
	input             CE_F,
	input      [15:0] DI,
	output     [15:0] DO,
	input             CS_N,
	input             AD_N,
	input             DTEN_N,
	input             REQ_N,
	output            RDY_N,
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
	output     [ 8:0] DBG_H,
	output     [ 8:0] DBG_V,
	output            DBG_DOT
);
	wire [63:0] RA_D, RB_D;
	wire [7:0] RA_WE, RB_WE;
	wire DCE_R, DCE_F, HTIM_N, VTIM_N, DCLK, HS_N, VS_N, HBL_N, VBL_N, FIELD, INTERLACE, VINT_N, HINT_N;
	wire [15:0] FBDO;
	wire [7:0] R, G, B;
	wire [2:0] HRES;
	wire [1:0] VRES;
	assign DBG_H = vdp2.H_CNT;
	assign DBG_V = vdp2.V_CNT;
	assign DBG_DOT = DCE_R;
	VDP2 vdp2 (
		.CLK(CLK), .RST_N(RST_N), .CE_R(CE_R), .CE_F(CE_F), .RES_N(1'b1),
		.DI(DI), .DO(DO), .CS_N(CS_N), .AD_N(AD_N), .DTEN_N(DTEN_N), .REQ_N(REQ_N), .RDY_N(RDY_N),
		.VINT_N(VINT_N), .HINT_N(HINT_N), .DCE_R(DCE_R), .DCE_F(DCE_F), .HTIM_N(HTIM_N), .VTIM_N(VTIM_N),
		.FBDI(16'h0000), .FBDO(FBDO), .PAL(1'b0), .EXLAT_N(1'b1),
		.RA0_A(RA0_A), .RA1_A(RA1_A), .RA_D(RA_D), .RA_WE(RA_WE), .RA_RD(RA_RD), .RA0_Q(RA0_Q), .RA1_Q(RA1_Q),
		.RB0_A(RB0_A), .RB1_A(RB1_A), .RB_D(RB_D), .RB_WE(RB_WE), .RB_RD(RB_RD), .RB0_Q(RB0_Q), .RB1_Q(RB1_Q),
		.R(R), .G(G), .B(B), .DCLK(DCLK), .HS_N(HS_N), .VS_N(VS_N), .HBL_N(HBL_N), .VBL_N(VBL_N),
		.FIELD(FIELD), .INTERLACE(INTERLACE), .HRES(HRES), .VRES(VRES), .SCRN_EN(8'hFF), .DBG_EXT(8'h00));
endmodule
