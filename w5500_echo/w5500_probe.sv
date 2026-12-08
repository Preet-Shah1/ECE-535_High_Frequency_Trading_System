module w5500_probe # (parameter integer HALF_DIV=5) (
 input wire clk, reset_n, miso,
 output reg mosi, sclk, cs_n, rst_n,
 output reg [7:0] version, output reg done,
 output wire [31:0] debug, output reg [31:0] packets, errors
);
 reg [7:0] state, next_state;
 reg [31:0] timer;
 reg [215:0] tx;
 reg [191:0] rx;
 reg [8:0] bits_left;
 integer divider;
 reg [15:0] avail, ptr, txptr, length;
 reg [47:0] peer;
 reg [127:0] payload;
 reg [7:0] status;
 reg [31:0] watchdog;
 assign debug={state,status,avail};
 // Data left-aligned for writes, right-aligned for reads.
 task automatic transfer(input [15:0] addr,input [7:0] ctl,input [5:0] n,input [191:0] data,input [7:0] dest);
 begin
 tx <= {addr,ctl,data}; rx<=0; bits_left <= (9'd3+{3'b0,n})*8;
 mosi<=addr[15]; cs_n<=0; sclk<=0; divider<=0; next_state<=dest; state<=8'd250;
 end endtask
 task automatic rd(input [15:0] addr,input [7:0] ctl,input [5:0] n,input [7:0] dest);
 begin transfer(addr,ctl,n,192'b0,dest); end endtask
 task automatic wr(input [15:0] addr,input [7:0] ctl,input [5:0] n,input [191:0] data,input [7:0] dest);
 begin transfer(addr,ctl,n,data,dest); end endtask
 always @(posedge clk or negedge reset_n) begin
 if(!reset_n) begin
 state<=0; next_state<=0; timer<=0; watchdog<=0; tx<=0; rx<=0; bits_left<=0; divider<=0;
 mosi<=0; sclk<=0; cs_n<=1; rst_n<=0; version<=0; done<=0; packets<=0; errors<=0;
 avail<=0; ptr<=0; txptr<=0; length<=0; peer<=0; payload<=0; status<=0;
 end else begin
 // Watchdog recovers stalled initialization or transmission, not idle polling.
 if(state==0 || state==1 || state==10 || state==11 || state==12) watchdog<=0;
 else watchdog<=watchdog+1;
 if(watchdog>=32'd250000000) begin
 state<=0; timer<=0; watchdog<=0; cs_n<=1; sclk<=0; rst_n<=0; done<=0; errors<=errors+1;
 end else case(state)
 0: begin rst_n<=0; done<=0; if(timer==499999) begin timer<=0; rst_n<=1; state<=1; end else timer<=timer+1; end
 1: if(timer==4999999) begin timer<=0; rd(16'h0039,8'h00,1,2); end else timer<=timer+1;
 2: begin version<=rx[7:0]; if(rx[7:0]==8'h04) wr(16'h0001,8'h04,18,{32'h00000000,32'hffffff00,48'h020000000124,32'hc0a8017c,48'b0},3); else begin errors<=errors+1; state<=0; end end
 3: wr(16'h0000,8'h0c,1,{8'h02,184'b0},4);
 4: wr(16'h0004,8'h0c,2,{16'd5008,176'b0},5);
 5: wr(16'h001e,8'h0c,2,{16'h0202,176'b0},6);
 6: wr(16'h0001,8'h0c,1,{8'h01,184'b0},7);
 7: rd(16'h0001,8'h08,1,8);
 8: if(rx[7:0]!=0) state<=7; else rd(16'h0003,8'h08,1,9);
 9: begin status<=rx[7:0]; if(rx[7:0]==8'h22) begin done<=1; state<=10; end else begin errors<=errors+1; state<=0; end end
 10: rd(16'h0026,8'h08,2,11);
 11: begin avail<=rx[15:0]; rd(16'h0026,8'h08,2,12); end
 12: if(rx[15:0]!=avail || avail<8) state<=10; else rd(16'h0028,8'h08,2,13);
 13: begin ptr<=rx[15:0]; rd(rx[15:0],8'h18,8,14); end
 14: begin peer<=rx[63:16]; length<=rx[15:0];
 if({1'b0,rx[15:0]}+17'd8>{1'b0,avail}) state<=10;
 else if(rx[15:0]==16) rd(ptr+16'd8,8'h18,16,15);
 else begin errors<=errors+1; state<=16; end end
 15: begin payload<=rx[127:0]; state<=16; end
 16: wr(16'h0028,8'h0c,2,{(ptr+length+16'd8),176'b0},17);
 17: wr(16'h0001,8'h0c,1,{8'h40,184'b0},18);
 18: rd(16'h0001,8'h08,1,19);
 19: if(rx[7:0]!=0) state<=18; else if(length!=16) state<=10; else state<=20;
 20: wr(16'h000c,8'h0c,6,{peer,144'b0},21);
 21: rd(16'h0020,8'h08,2,22);
 22: begin avail<=rx[15:0]; rd(16'h0020,8'h08,2,23); end
 23: if(rx[15:0]!=avail || avail<16) state<=21; else rd(16'h0024,8'h08,2,24);
 24: begin txptr<=rx[15:0]; wr(rx[15:0],8'h14,16,{payload,64'b0},25); end
 25: wr(16'h0024,8'h0c,2,{(txptr+16'd16),176'b0},26);
 26: wr(16'h0002,8'h0c,1,{8'h18,184'b0},27);
 27: wr(16'h0001,8'h0c,1,{8'h20,184'b0},28);
 28: rd(16'h0001,8'h08,1,29);
 29: if(rx[7:0]!=0) state<=28; else state<=30;
 30: rd(16'h0002,8'h08,1,31);
 31: if(rx[3]) begin errors<=errors+1; wr(16'h0002,8'h0c,1,{8'h18,184'b0},10); end
     else if(rx[4]) begin packets<=packets+1; wr(16'h0002,8'h0c,1,{8'h10,184'b0},10); end else state<=30;
 250: if(divider==HALF_DIV-1) begin divider<=0;
 if(!sclk) begin sclk<=1; rx<={rx[190:0],miso}; end
 else begin sclk<=0; if(bits_left==1) state<=251;
 else begin bits_left<=bits_left-1; tx<={tx[214:0],1'b0}; mosi<=tx[214]; end end
 end else divider<=divider+1;
 251: begin cs_n<=1; state<=252; divider<=0; end
 252: if(divider==HALF_DIV-1) state<=next_state; else divider<=divider+1;
 default: begin state<=0; timer<=0; end
 endcase end end
endmodule
