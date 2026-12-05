// Mémoires du SCU pour la simulation (RAM.sv de MiSTer veut des primitives Altera ou, en SIM,
// un fichier d'initialisation) : lecture immédiate, écriture au front.
module DSP_PRG_RAM #(parameter addr_width = 8, parameter data_width = 8,
                     parameter mem_init_file = " ", parameter mem_sim_file = " ")
 (input CLK, input [addr_width-1:0] ADDR, input [data_width-1:0] DATA, input WREN, output [data_width-1:0] Q);
	reg [data_width-1:0] MEM [2**addr_width] /*verilator public*/;
	always @(posedge CLK) if (WREN) MEM[ADDR] <= DATA;
	assign Q = MEM[ADDR];
endmodule
module DSP_DATA_RAM #(parameter addr_width = 8, parameter data_width = 8,
                      parameter mem_init_file = " ", parameter mem_sim_file = " ")
 (input CLK, input [addr_width-1:0] ADDR, input [data_width-1:0] DATA, input WREN, output [data_width-1:0] Q);
	reg [data_width-1:0] MEM [2**addr_width] /*verilator public*/;
	always @(posedge CLK) if (WREN) MEM[ADDR] <= DATA;
	assign Q = MEM[ADDR];
endmodule
// tampon des accès du processeur (variante SIM de RAM.sv)
module SCU_CBUS_CACHE (input CLK, input [2:0] WADDR, input [31:0] DATA, input WREN, input [2:0] RADDR, output [31:0] Q);
	reg [31:0] MEM [8];
	always @(posedge CLK) if (WREN) MEM[WADDR] <= DATA;
	assign Q = MEM[RADDR];
endmodule
