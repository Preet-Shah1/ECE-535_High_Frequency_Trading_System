// Eight independent 16-bit trading prices per valid cycle.
// Prices and decisions are packed little-lane-first:
// lane 0: prices[15:0] -> decisions[1:0].
// Threshold semantics match the existing engine: BUY (<10000),
// HOLD (==10000), SELL (>10000).
module trading_engine_8lane #(
    parameter integer LANES = 8,
    parameter [15:0] THRESHOLD = 16'd10000
)(
    input  wire clk,
    input  wire reset_n,
    input  wire input_valid,
    input  wire [LANES*16-1:0] prices,
    output reg  output_valid,
    output reg  [LANES*2-1:0] decisions
);
    integer i;
    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            output_valid <= 1'b0;
            decisions <= {(LANES*2){1'b0}};
        end else begin
            output_valid <= input_valid;
            if (input_valid) begin
                for (i = 0; i < LANES; i = i + 1) begin
                    if (prices[i*16 +: 16] < THRESHOLD)
                        decisions[i*2 +: 2] <= 2'b01;
                    else if (prices[i*16 +: 16] > THRESHOLD)
                        decisions[i*2 +: 2] <= 2'b10;
                    else
                        decisions[i*2 +: 2] <= 2'b00;
                end
            end
        end
    end
endmodule
