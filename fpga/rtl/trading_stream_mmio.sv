// Dedicated 128-bit market packet mailbox, same Avalon interface.
module trading_stream_mmio (
 input wire clk, reset_n,
 input wire [2:0] avs_address,
 input wire avs_read, avs_write,
 input wire [31:0] avs_writedata,
 output reg [31:0] avs_readdata,
 output wire avs_waitrequest
);
 reg busy;
 reg [3:0] loaded;
 reg error_flag;
 reg [31:0] completed;
 reg [31:0] cycles;
    reg [15:0] words[0:7];
    reg [15:0] bid[0:3], ask[0:3], bqty[0:3], aqty[0:3], last[0:3];
    reg [3:0] valid_book;
    reg [15:0] reply[0:7];
    wire [7:0] symbol=words[1][7:0], typ=words[1][15:8];
    wire [1:0] slot=symbol[1:0];
    wire snapshot=typ==1;
    wire [15:0] bp=snapshot?words[2]:bid[slot];
    wire [15:0] ap=snapshot?words[3]:ask[slot];
    wire [15:0] bq=snapshot?words[4]:bqty[slot];
    wire [15:0] aq=snapshot?words[5]:aqty[slot];
    wire [15:0] lp=words[6], qty=words[7];
    wire [7:0] side=lp<10000?8'd1:lp>10000?8'd2:8'd0;
    wire market_ok=symbol<4 && (snapshot || (typ==2 && valid_book[slot])) && bp!=0 && ap>=bp && lp!=0;
    wire [7:0] risk=!market_ok?8'd1:(qty==0 || qty>100)?8'd2:
        ((side==1 && qty>aq)||(side==2 && qty>bq))?8'd3:8'd0;
    integer i;
    assign avs_waitrequest = 1'b0;
    always @* begin
        avs_readdata = 0;
        case (avs_address)
          0: avs_readdata={reply[1],reply[0]};
          1: avs_readdata={reply[3],reply[2]};
          2: avs_readdata={reply[5],reply[4]};
          3: avs_readdata={reply[7],reply[6]};
          4: avs_readdata={30'b0,error_flag,busy};
          5: avs_readdata=cycles;
          6: avs_readdata=32'h4d4b5432;
          7: avs_readdata=completed;
        endcase
    end
    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            busy<=0; loaded<=0; error_flag<=0; completed<=0; cycles<=0; valid_book<=0;
            for(i=0;i<8;i=i+1) begin words[i]<=0; reply[i]<=0; end
            for(i=0;i<4;i=i+1) begin bid[i]<=0; ask[i]<=0; bqty[i]<=0; aqty[i]<=0; last[i]<=0; end
        end else begin
            if (busy) begin
            if(market_ok) begin
                bid[slot]<=bp; ask[slot]<=ap; bqty[slot]<=bq; aqty[slot]<=aq; last[slot]<=lp; valid_book[slot]<=1;
            end
            reply[0]<=words[0]; reply[1]<={8'd128,symbol};
            reply[2]<={risk,(risk==0?side:8'd0)};
            reply[3]<=risk==0?(side==1?ap:side==2?bp:16'd0):16'd0;
            reply[4]<=risk==0 && side!=0?qty:16'd0;
            reply[5]<=market_ok?bp:16'd0; reply[6]<=market_ok?ap:16'd0; reply[7]<=market_ok?lp:16'd0;
                busy<=0; cycles<=1; completed<=completed+1;
            end
            if (avs_write && !avs_read) begin
                if (busy) error_flag<=1;
                else if (avs_address<4) begin
                    if (avs_address==0) begin loaded<=4'b0001; error_flag<=0; end
                    else if (avs_address==1 && loaded==4'b0001) loaded<=4'b0011;
                    else if (avs_address==2 && loaded==4'b0011) loaded<=4'b0111;
                    else if (avs_address==3 && loaded==4'b0111) begin loaded<=0; busy<=1; cycles<=0; end
                    else begin loaded<=0; error_flag<=1; end
                    words[{avs_address[1:0],1'b0}]<=avs_writedata[15:0];
                    words[{avs_address[1:0],1'b1}]<=avs_writedata[31:16];
                end
            end
        end
    end
endmodule
