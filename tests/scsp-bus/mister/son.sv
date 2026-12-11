// Le son de la Saturn du cœur MiSTer réduit au SCSP et à son 68000, branchés comme dans
// Saturn.sv (rtl/Saturn) : horloges du 68000 données par le SCSP (SCCE_R, SCCE_F), DTACK, VPA
// (SCAVEC_N) et IPL du SCSP. La mémoire du son est fournie par le programme de simulation.
module son (
	input              CLK,
	input              RST_N,
	input              CE,
	input              RES_N,
	input              M68K_RES,
	// interface de la SCU (bus B), au repos dans ces essais
	input      [15: 0] DI,
	output     [15: 0] DO,
	input              CS_N, AD_N, DTEN_N, REQ_N,
	output             RDY_N, INT_N,
	// mémoire du son
	output     [18: 1] RAM_A,
	output     [15: 0] RAM_D,
	input      [15: 0] RAM_Q,
	output     [ 1: 0] RAM_WE,
	output             RAM_RD, RAM_CS, RAM_RFS,
	// vus par le programme de simulation
	output             SCCE_R, SCCE_F,
	output     [23: 1] SCA,
	output             SCAS_N, SCRW_N, SCLDS_N, SCUDS_N, SCDTACK_N, SCAVEC_N,
	output     [ 2: 0] SCFC, SCIPL_N
);
	wire [15:0] SCDI, SCDO;
	SCSP SCSP (
		.CLK(CLK), .RST_N(RST_N), .CE(CE), .RES_N(RES_N),
		.CE_R(1'b0), .CE_F(1'b0), .DI(DI), .DO(DO), .CS_N(CS_N), .AD_N(AD_N), .DTEN_N(DTEN_N), .REQ_N(REQ_N),
		.RDY_N(RDY_N), .INT_N(INT_N),
		.SCCE_R(SCCE_R), .SCCE_F(SCCE_F), .SCA(SCA), .SCDI(SCDI), .SCDO(SCDO), .SCRW_N(SCRW_N), .SCAS_N(SCAS_N),
		.SCLDS_N(SCLDS_N), .SCUDS_N(SCUDS_N), .SCDTACK_N(SCDTACK_N), .SCFC(SCFC), .SCAVEC_N(SCAVEC_N), .SCIPL_N(SCIPL_N),
		.RAM_A(RAM_A), .RAM_D(RAM_D), .RAM_Q(RAM_Q), .RAM_WE(RAM_WE), .RAM_RD(RAM_RD), .RAM_CS(RAM_CS),
		.RAM_RFS(RAM_RFS), .RAM_RDY(1'b1),
		.ESL(16'h0000), .ESR(16'h0000), .SND_EN(3'b111)
	);
	fx68k M68K (
		.clk(CLK), .extReset(M68K_RES), .pwrUp(~RST_N), .enPhi1(SCCE_R), .enPhi2(SCCE_F),
		.eab(SCA), .iEdb(SCDO), .oEdb(SCDI), .eRWn(SCRW_N), .ASn(SCAS_N), .LDSn(SCLDS_N), .UDSn(SCUDS_N),
		.DTACKn(SCDTACK_N), .IPL0n(SCIPL_N[0]), .IPL1n(SCIPL_N[1]), .IPL2n(SCIPL_N[2]), .VPAn(SCAVEC_N),
		.FC0(SCFC[0]), .FC1(SCFC[1]), .FC2(SCFC[2]), .BGn(), .BRn(1'b1), .BGACKn(1'b1), .BERRn(1'b1), .HALTn(1'b1),
		.oRESETn(), .E(), .VMAn(), .oHALTEDn()
	);
endmodule
