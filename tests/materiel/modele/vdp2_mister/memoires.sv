// Équivalents comportementaux des mémoires Altera du VDP2 du cœur MiSTer Saturn (VDP2_mem.sv), pour
// la simulation par Verilator : CRAM à deux ports (adresses registrées, sortie non registrée) et
// petite file d'écriture.
module VDP2_PAL_RAM (
	input         CLK,
	input  [ 9:0] ADDR_A,
	input  [15:0] DATA_A,
	input  [ 1:0] WREN_A,
	output [15:0] Q_A,
	input  [ 9:0] ADDR_B,
	input  [15:0] DATA_B,
	input  [ 1:0] WREN_B,
	output [15:0] Q_B
);
	reg [15:0] mem [0:1023];
	reg [ 9:0] ra, rb;
	always @(posedge CLK) begin
		if (WREN_A[1]) mem[ADDR_A][15:8] <= DATA_A[15:8];
		if (WREN_A[0]) mem[ADDR_A][ 7:0] <= DATA_A[ 7:0];
		if (WREN_B[1]) mem[ADDR_B][15:8] <= DATA_B[15:8];
		if (WREN_B[0]) mem[ADDR_B][ 7:0] <= DATA_B[ 7:0];
		ra <= ADDR_A;
		rb <= ADDR_B;
	end
	assign Q_A = mem[ra];
	assign Q_B = mem[rb];
endmodule

module VDP2_WRITE_FIFO (
	input         CLK,
	input         RST_N,
	input  [35:0] DATA,
	input         WRREQ,
	input         RDREQ,
	output [35:0] Q,
	output        EMPTY,
	output        FULL,
	output        LAST
);
	reg [ 2:0] RADDR, WADDR;
	reg [ 3:0] AMOUNT;
	reg [35:0] mem [0:7];
	always @(posedge CLK or negedge RST_N) begin
		if (!RST_N) begin
			AMOUNT <= '0; RADDR <= '0; WADDR <= '0;
		end else begin
			if (WRREQ && !AMOUNT[3]) begin mem[WADDR] <= DATA; WADDR <= WADDR + 3'd1; end
			if (RDREQ && AMOUNT) RADDR <= RADDR + 3'd1;
			if (WRREQ && !RDREQ && !AMOUNT[3]) AMOUNT <= AMOUNT + 4'd1;
			else if (!WRREQ && RDREQ && AMOUNT) AMOUNT <= AMOUNT - 4'd1;
		end
	end
	assign EMPTY = ~|AMOUNT;
	assign FULL = AMOUNT[3];
	assign LAST = (AMOUNT == 4'd1);
	assign Q = mem[RADDR];
endmodule
