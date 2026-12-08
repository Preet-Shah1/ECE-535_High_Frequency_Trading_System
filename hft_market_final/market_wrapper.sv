// Packet interface: toggle with 0xffff to enter, then eight 16-bit words.
// All other seeds retain the original benchmark protocol.
module hft_market_wrapper(input wire clk, reset_n,
    input wire [15:0] price, input wire request,
    output reg completion, output wire [1:0] decision, output reg [31:0] result);
    reg bench_req, bench_wait, collecting, execute;
    reg [2:0] index;
    wire bench_done;
    wire [1:0] bench_decision;
    wire [31:0] bench_result;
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
    hft_local_benchmark u_bench(.clk(clk),.reset_n(reset_n),.price(price),.request(bench_req),.completion(bench_done),.decision(bench_decision),.result(bench_result));
    assign decision={1'b0,(bench_wait || collecting || execute)};
    always @* begin
        result=bench_result;
        case(price)
            16'd130: result={reply[1],reply[0]};
            16'd131: result={reply[3],reply[2]};
            16'd132: result={reply[5],reply[4]};
            16'd133: result={reply[7],reply[6]};
            16'd134: result=32'h4d4b5431;
            default: result=bench_result;
        endcase
    end
    always @(posedge clk or negedge reset_n) begin
        if(!reset_n) begin
            completion<=0; bench_req<=0; bench_wait<=0; collecting<=0; execute<=0; index<=0; valid_book<=0;
            for(i=0;i<8;i=i+1) begin words[i]<=0; reply[i]<=0; end
            for(i=0;i<4;i=i+1) begin bid[i]<=0; ask[i]<=0; bqty[i]<=0; aqty[i]<=0; last[i]<=0; end
        end else if(bench_wait) begin
            if(bench_done==bench_req) begin bench_wait<=0; completion<=request; end
        end else if(execute) begin
            if(market_ok) begin
                bid[slot]<=bp; ask[slot]<=ap; bqty[slot]<=bq; aqty[slot]<=aq; last[slot]<=lp; valid_book[slot]<=1;
            end
            reply[0]<=words[0]; reply[1]<={8'd128,symbol};
            reply[2]<={risk,(risk==0?side:8'd0)};
            reply[3]<=risk==0?(side==1?ap:side==2?bp:16'd0):16'd0;
            reply[4]<=risk==0 && side!=0?qty:16'd0;
            reply[5]<=market_ok?bp:16'd0; reply[6]<=market_ok?ap:16'd0; reply[7]<=market_ok?lp:16'd0;
            execute<=0; completion<=request;
        end else if(request!=completion) begin
            if(collecting) begin
                words[index]<=price;
                if(index==7) begin collecting<=0; execute<=1; end
                else begin index<=index+1'b1; completion<=request; end
            end else if(price==16'hffff) begin collecting<=1; index<=0; completion<=request; end
            else begin bench_req<=~bench_req; bench_wait<=1; end
        end
    end
endmodule
