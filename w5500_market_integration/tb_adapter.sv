`timescale 1ns/1ps
// Unit test of actual adapter states, bypassing SPI and UDP transport.
// Not a model of the W5500 chip or an end-to-end hardware test.
module tb_adapter;
 reg clk=0, reset_n=1;
 wire mosi,sclk,cs_n,rst_n,done;
 wire [7:0] version;
 wire [31:0] debug,packets,errors;
 reg [255:0] vectors[0:1114];
 integer i,j;
 always #10 clk=~clk;
 w5500_probe #(.HALF_DIV(2)) dut(.clk(clk),.reset_n(reset_n),.miso(1'b0),.mosi(mosi),.sclk(sclk),.cs_n(cs_n),.rst_n(rst_n),.version(version),.done(done),.debug(debug),.packets(packets),.errors(errors));
 initial begin
  $readmemh("vectors.hex",vectors);
  #1 reset_n=0;
  repeat(3) @(negedge clk);
  reset_n=1;
  // Inject application state directly; keep core book state across packets.
  dut.rst_n=1;
  for(i=0;i<1115;i=i+1) begin
    dut.state=8'd32;
    dut.payload=vectors[i][255:128];
    for(j=0;j<20 && dut.state!=8'd20;j=j+1) @(negedge clk);
    if(dut.state!=8'd20 || dut.payload!==vectors[i][127:0]) begin
      $display("FAIL vector %0d state=%0d got=%032h expected=%032h",i,dut.state,dut.payload,vectors[i][127:0]);
      $fatal(1,"adapter mismatch or timeout");
    end
  end
  $display("PASS: all %0d packet adapter vectors",i);
  $finish;
 end
endmodule
