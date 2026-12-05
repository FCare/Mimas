// RAM du DSP pour la simulation : lecture immédiate, écriture au front, comme la variante
// SIM de RAM.sv du cœur MiSTer (qui, elle, veut un fichier d'initialisation).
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
