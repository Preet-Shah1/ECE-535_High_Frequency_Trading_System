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

 // Network byte order in payload is first wire byte at bit 127.
 // Existing application uses little-endian 16-bit words / 32-bit mailbox.
 function automatic [31:0] reverse_bytes(input [31:0] x);
 begin reverse_bytes={x[7:0],x[15:8],x[23:16],x[31:24]}; end
 endfunction
 wire core_reset_n=reset_n & rst_n;
 reg [2:0] core_address;
 reg core_write, core_read;
 reg [31:0] core_wdata;
 wire [31:0] core_rdata;
 wire core_wait;
 always @* begin
   core_address=0; core_write=0; core_read=0; core_wdata=0;
   case(state)
     32: begin core_address=0; core_write=1; core_wdata=reverse_bytes(payload[127:96]); end
     33: begin core_address=1; core_write=1; core_wdata=reverse_bytes(payload[95:64]); end
     34: begin core_address=2; core_write=1; core_wdata=reverse_bytes(payload[63:32]); end
     35: begin core_address=3; core_write=1; core_wdata=reverse_bytes(payload[31:0]); end
     36: begin core_address=4; core_read=1; end
     37: begin core_address=0; core_read=1; end
     38: begin core_address=1; core_read=1; end
     39: begin core_address=2; core_read=1; end
     40: begin core_address=3; core_read=1; end
     default: begin end
   endcase
 end
 w5500_synthetic_packet_core u_synthetic_core (
   .clk(clk), .reset_n(core_reset_n), .avs_address(core_address),
   .avs_read(core_read), .avs_write(core_write), .avs_writedata(core_wdata),
   .avs_readdata(core_rdata), .avs_waitrequest(core_wait)
 );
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
 19: if(rx[7:0]!=0) state<=18; else if(length!=16) state<=10; else state<=32;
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
 // Feed the same local mailbox logic used by the previous HPS benchmark.
 32,33,34,35: if(!core_wait) state<=state+1'b1;
 36: if(!core_wait && !core_rdata[0]) begin
       if(core_rdata[1]) begin errors<=errors+1; state<=0; timer<=0; end
       else state<=37;
     end
 37: if(!core_wait) begin payload[127:96]<=reverse_bytes(core_rdata); state<=38; end
 38: if(!core_wait) begin payload[95:64]<=reverse_bytes(core_rdata); state<=39; end
 39: if(!core_wait) begin payload[63:32]<=reverse_bytes(core_rdata); state<=40; end
 40: if(!core_wait) begin payload[31:0]<=reverse_bytes(core_rdata); state<=20; end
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

// V2 synthetic application core. Network and mailbox interface unchanged.
// Two processing cycles: pairwise reduction, then final reduction.
module w5500_synthetic_packet_core (
    input wire clk, reset_n,
    input wire [2:0] avs_address,
    input wire avs_read, avs_write,
    input wire [31:0] avs_writedata,
    output reg [31:0] avs_readdata,
    output wire avs_waitrequest
);
    reg busy, stage, stats_valid;
    reg [3:0] loaded;
    reg error_flag;
    reg [31:0] completed, cycles;
    reg [15:0] words [0:7];
    reg [15:0] reply [0:7];
    reg [15:0] bid [0:3], ask [0:3], bqty [0:3], aqty [0:3];
    reg [3:0] valid_book;
    // Only seven previous samples are needed; the eighth is the new input.
    reg [15:0] history [0:3][0:6];
    reg [16:0] pair_sum [0:3];
    reg [15:0] pair_min [0:3], pair_max [0:3];

    wire [7:0] symbol = words[1][7:0];
    wire [7:0] typ = words[1][15:8];
    wire [1:0] slot = symbol[1:0];
    wire snapshot = typ == 1;
    wire reset_stream = typ == 0 && symbol < 4;
    wire [15:0] bp = snapshot ? words[2] : bid[slot];
    wire [15:0] ap = snapshot ? words[3] : ask[slot];
    wire [15:0] bq = snapshot ? words[4] : bqty[slot];
    wire [15:0] aq = snapshot ? words[5] : aqty[slot];
    wire [15:0] lp = words[6];
    wire [15:0] qty = words[7];
    wire [7:0] side = lp < 10000 ? 8'd1 : lp > 10000 ? 8'd2 : 8'd0;
    wire market_ok = symbol < 4 &&
        (snapshot || (typ == 2 && valid_book[slot])) &&
        bp != 0 && ap >= bp && lp != 0;
    wire [7:0] risk = !market_ok ? 8'd1 :
        (qty == 0 || qty > 100) ? 8'd2 :
        ((side == 1 && qty > aq) || (side == 2 && qty > bq)) ? 8'd3 : 8'd0;

    wire [15:0] sample [0:7];
    assign sample[0] = lp;
    genvar g;
    generate
        for (g = 1; g < 8; g = g + 1) begin : samples
            assign sample[g] = valid_book[slot] ? history[slot][g-1] : lp;
        end
    endgenerate

    function automatic [15:0] min16(input [15:0] a, input [15:0] b);
        begin min16 = a < b ? a : b; end
    endfunction
    function automatic [15:0] max16(input [15:0] a, input [15:0] b);
        begin max16 = a > b ? a : b; end
    endfunction

    wire [18:0] sum8 = {2'b0,pair_sum[0]} + {2'b0,pair_sum[1]} +
                       {2'b0,pair_sum[2]} + {2'b0,pair_sum[3]};
    wire [15:0] minimum = min16(min16(pair_min[0], pair_min[1]),
                               min16(pair_min[2], pair_min[3]));
    wire [15:0] maximum = max16(max16(pair_max[0], pair_max[1]),
                               max16(pair_max[2], pair_max[3]));
    integer i, j;

    assign avs_waitrequest = 1'b0;
    always @* begin
        avs_readdata = 0;
        case (avs_address)
            0: avs_readdata = {reply[1], reply[0]};
            1: avs_readdata = {reply[3], reply[2]};
            2: avs_readdata = {reply[5], reply[4]};
            3: avs_readdata = {reply[7], reply[6]};
            4: avs_readdata = {30'b0, error_flag, busy};
            5: avs_readdata = cycles;
            6: avs_readdata = 32'h53544132; // STA2
            7: avs_readdata = completed;
        endcase
    end

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            busy <= 0; stage <= 0; stats_valid <= 0;
            loaded <= 0; error_flag <= 0; completed <= 0; cycles <= 0;
            valid_book <= 0;
            for (i = 0; i < 8; i = i + 1) begin
                words[i] <= 0; reply[i] <= 0;
            end
            for (i = 0; i < 4; i = i + 1) begin
                bid[i] <= 0; ask[i] <= 0; bqty[i] <= 0; aqty[i] <= 0;
                pair_sum[i] <= 0; pair_min[i] <= 0; pair_max[i] <= 0;
                for (j = 0; j < 7; j = j + 1) history[i][j] <= 0;
            end
        end else begin
            if (busy && !stage) begin
                reply[0] <= words[0];
                reply[1] <= {8'd128, symbol};
                reply[2] <= reset_stream ? 16'h8000 : {risk, (risk == 0 ? side : 8'd0)};
                reply[3] <= !reset_stream && risk == 0 ?
                            (side == 1 ? ap : side == 2 ? bp : 16'd0) : 16'd0;
                reply[4] <= !reset_stream && risk == 0 && side != 0 ? qty : 16'd0;
                stats_valid <= market_ok;

                if (reset_stream) begin
                    valid_book[slot] <= 0;
                    bid[slot] <= 0; ask[slot] <= 0;
                    bqty[slot] <= 0; aqty[slot] <= 0;
                    for (j = 0; j < 7; j = j + 1) history[slot][j] <= 0;
                end else if (market_ok) begin
                    bid[slot] <= bp; ask[slot] <= ap;
                    bqty[slot] <= bq; aqty[slot] <= aq;
                    valid_book[slot] <= 1;
                    // Each pair is reduced concurrently.
                    for (i = 0; i < 4; i = i + 1) begin
                        pair_sum[i] <= {1'b0,sample[2*i]} + {1'b0,sample[2*i+1]};
                        pair_min[i] <= min16(sample[2*i], sample[2*i+1]);
                        pair_max[i] <= max16(sample[2*i], sample[2*i+1]);
                    end
                    history[slot][0] <= lp;
                    for (j = 1; j < 7; j = j + 1) begin
                        history[slot][j] <= valid_book[slot] ? history[slot][j-1] : lp;
                    end
                end
                stage <= 1;
                cycles <= 1;
            end else if (busy && stage) begin
                reply[5] <= stats_valid ? sum8[18:3] : 16'd0;
                reply[6] <= stats_valid ? minimum : 16'd0;
                reply[7] <= stats_valid ? maximum : 16'd0;
                busy <= 0;
                stage <= 0;
                cycles <= cycles + 1;
                completed <= completed + 1;
            end

            if (avs_write && !avs_read) begin
                if (busy) error_flag <= 1;
                else if (avs_address < 4) begin
                    if (avs_address == 0) begin
                        loaded <= 4'b0001;
                        error_flag <= 0;
                    end else if (avs_address == 1 && loaded == 4'b0001)
                        loaded <= 4'b0011;
                    else if (avs_address == 2 && loaded == 4'b0011)
                        loaded <= 4'b0111;
                    else if (avs_address == 3 && loaded == 4'b0111) begin
                        loaded <= 0; busy <= 1; stage <= 0; cycles <= 0;
                    end else begin
                        loaded <= 0; error_flag <= 1;
                    end
                    words[{avs_address[1:0],1'b0}] <= avs_writedata[15:0];
                    words[{avs_address[1:0],1'b1}] <= avs_writedata[31:16];
                end
            end
        end
    end
endmodule
