module hft_local_benchmark (
    input wire clk, reset_n,
    input wire [15:0] price,
    input wire request,
    output reg completion,
    output wire [1:0] decision,
    output reg [31:0] result
);
    localparam integer LANES=64, BATCHES=1000000;
    reg busy, last_request;
    reg [31:0] elapsed;
    reg [31:0] state [0:LANES-1];
    reg [31:0] buys [0:LANES-1];
    reg [31:0] sells [0:LANES-1];
    function automatic [31:0] step(input [31:0] x);
        reg [31:0] y;
        begin
            y=x^(x<<13); y=y^(y>>17); step=y^(y<<5);
        end
    endfunction
    wire start = !busy && (request != last_request);
    assign decision = {1'b0,busy};
    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            busy<=0; last_request<=0; completion<=0; elapsed<=0;
        end else if (start) begin
            busy<=1; last_request<=request; elapsed<=0;
        end else if (busy) begin
            elapsed<=elapsed+1;
            if (elapsed==BATCHES-1) begin
                busy<=0; completion<=last_request;
            end
        end
    end
    genvar g;
    generate for(g=0;g<LANES;g=g+1) begin: lane
        localparam [31:0] SALT=32'h9e3779b9*(g+1);
        always @(posedge clk or negedge reset_n) begin
            if (!reset_n) begin
                state[g]<=0; buys[g]<=0; sells[g]<=0;
            end else if (start) begin
                state[g]<=SALT ^ {16'b0,price}; buys[g]<=0; sells[g]<=0;
            end else if (busy) begin
                state[g]<=step(state[g]);
                if (state[g][15:0]<16'd10000) buys[g]<=buys[g]+1;
                if (state[g][15:0]>16'd10000) sells[g]<=sells[g]+1;
            end
        end
    end endgenerate
    always @* begin
        result=32'hBAD00000;
        if (price<64) result=buys[price[5:0]];
        else if (price<128) result=sells[price[5:0]];
        else if (price==128) result=elapsed;
        else if (price==129) result=32'h48465464;
    end
endmodule
