// Équivalents comportementaux des mémoires Altera (altdpram, altsyncram) utilisées par
// SCSP.sv du cœur MiSTer, pour la simulation par Verilator. Seul le sous-ensemble employé
// est rendu : écriture sur front d'horloge avec masque d'octets ; lecture non registrée
// (altdpram, rdaddress_reg = "UNREGISTERED") ou à adresse registrée (altsyncram,
// address_reg_b = "CLOCK0", outdata_reg_b = "UNREGISTERED"), comme sur le FPGA.
module altdpram #(
	parameter width = 8, widthad = 5, width_byteena = 1, byte_size = 8,
	parameter indata_aclr = "OFF", indata_reg = "INCLOCK", intended_device_family = "", lpm_type = "",
	parameter outdata_aclr = "OFF", outdata_reg = "UNREGISTERED", ram_block_type = "",
	parameter rdaddress_aclr = "OFF", rdaddress_reg = "UNREGISTERED", rdcontrol_aclr = "OFF", rdcontrol_reg = "UNREGISTERED",
	parameter read_during_write_mode_mixed_ports = "", wraddress_aclr = "OFF", wraddress_reg = "INCLOCK",
	parameter wrcontrol_aclr = "OFF", wrcontrol_reg = "INCLOCK", power_up_uninitialized = "FALSE"
) (
	input  [width-1:0] data,
	input              inclock,
	input  [widthad-1:0] rdaddress,
	input  [widthad-1:0] wraddress,
	input              wren,
	input  [width_byteena-1:0] byteena,
	output [width-1:0] q,
	input              aclr, inclocken, rdaddressstall, rden, wraddressstall, sclr
);
	reg [width-1:0] mem [0:(1<<widthad)-1];
	integer i;
	always @(posedge inclock) begin
		if (wren) begin
			if (width_byteena == 1) mem[wraddress] <= data;
			else for (i = 0; i < width_byteena; i = i + 1) if (byteena[i]) mem[wraddress][i*byte_size +: byte_size] <= data[i*byte_size +: byte_size];
		end
	end
	assign q = mem[rdaddress];
endmodule

module altsyncram #(
	parameter address_aclr_b = "NONE", address_reg_b = "CLOCK0", byte_size = 8,
	parameter clock_enable_input_a = "BYPASS", clock_enable_input_b = "BYPASS", clock_enable_output_b = "BYPASS",
	parameter intended_device_family = "", lpm_type = "", numwords_a = 32, numwords_b = 32,
	parameter operation_mode = "DUAL_PORT", outdata_aclr_b = "NONE", outdata_reg_b = "UNREGISTERED",
	parameter power_up_uninitialized = "FALSE", ram_block_type = "", read_during_write_mode_mixed_ports = "DONT_CARE",
	parameter widthad_a = 5, widthad_b = 5, width_a = 16, width_b = 16, width_byteena_a = 2, width_byteena_b = 1
) (
	input  [widthad_a-1:0] address_a,
	input  [width_byteena_a-1:0] byteena_a,
	input                  clock0,
	input  [width_a-1:0]   data_a,
	input                  wren_a,
	input  [widthad_b-1:0] address_b,
	output [width_b-1:0]   q_b,
	input                  aclr0, aclr1, addressstall_a, addressstall_b,
	input  [width_byteena_b-1:0] byteena_b,
	input                  clock1, clocken0, clocken1, clocken2, clocken3,
	input  [width_b-1:0]   data_b,
	output                 eccstatus,
	output [width_a-1:0]   q_a,
	input                  rden_a, rden_b, wren_b
);
	reg [width_a-1:0] mem [0:numwords_a-1];
	reg [widthad_b-1:0] adr_b;
	integer i;
	always @(posedge clock0) begin
		if (wren_a) begin
			if (width_byteena_a == 1) mem[address_a] <= data_a;
			else for (i = 0; i < width_byteena_a; i = i + 1) if (byteena_a[i]) mem[address_a][i*byte_size +: byte_size] <= data_a[i*byte_size +: byte_size];
		end
		adr_b <= address_b;
	end
	assign q_b = mem[adr_b];
	assign q_a = '0;
	assign eccstatus = 1'b0;
endmodule
