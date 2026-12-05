// Modèles de simulation des mémoires d'Altera employées par le SH7604 de MiSTer
// (rtl/SH7604_mem.sv) : même comportement vu de la logique, sans primitive du fabricant.

// altsyncram, adresse de lecture registrée, sortie non registrée : lecture synchrone.
module CACHE_RAM (
  input  [7:0] data,
  input  [9:0] rdaddress,
  input        rdclock,
  input  [9:0] wraddress,
  input        wrclock,
  input        wren,
  output [7:0] q);
  reg [7:0] mem [0:1023];
  reg [9:0] ra;
  always @(posedge wrclock) if (wren) mem[wraddress] <= data;
  always @(posedge rdclock) ra <= rdaddress;
  assign q = mem[ra];
  initial for (int i = 0; i < 1024; i++) mem[i] = 0;
endmodule

// altdpram (MLAB) : écriture synchrone, lecture asynchrone.
module CACHE_TAG (
  input         clock,
  input  [19:0] data,
  input  [5:0]  rdaddress,
  input  [5:0]  wraddress,
  input         wren,
  output [19:0] q);
  reg [19:0] mem [0:63];
  always @(posedge clock) if (wren) mem[wraddress] <= data;
  assign q = mem[rdaddress];
  initial for (int i = 0; i < 64; i++) mem[i] = 0;
endmodule

module CACHE_VALID (
  input        clock,
  input  [0:0] data,
  input  [5:0] rdaddress,
  input  [5:0] wraddress,
  input        wren,
  output [0:0] q);
  reg [0:0] mem [0:63];
  always @(posedge clock) if (wren) mem[wraddress] <= data;
  assign q = mem[rdaddress];
  initial for (int i = 0; i < 64; i++) mem[i] = 0;
endmodule

module CACHE_LRU (
  input        clock,
  input  [5:0] data,
  input  [5:0] rdaddress,
  input  [5:0] wraddress,
  input        wren,
  output [5:0] q);
  reg [5:0] mem [0:63];
  always @(posedge clock) if (wren) mem[wraddress] <= data;
  assign q = mem[rdaddress];
  initial for (int i = 0; i < 64; i++) mem[i] = 0;
endmodule
