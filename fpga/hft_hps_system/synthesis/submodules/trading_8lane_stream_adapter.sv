// Avalon-ST 128-bit input -> 8 parallel comparisons -> Avalon-ST 128-bit output.
// Each 16-bit input lane maps to a 16-bit output lane containing {14'b0,decision}.
// 01 = BUY (<10000); 00 = HOLD (==10000); 10 = SELL (>10000).
// Single-register elastic stage: holds data/valid under output backpressure.
module trading_8lane_stream_adapter (
    input  wire         clk,
    input  wire         reset_n,
    input  wire [127:0] sink_data,
    input  wire         sink_valid,
    output wire         sink_ready,
    output reg  [127:0] source_data,
    output reg          source_valid,
    input  wire         source_ready
);
    assign sink_ready = !source_valid || source_ready;

    function [127:0] classify_eight;
        input [127:0] prices;
        reg [127:0] results;
        reg [15:0] price;
        reg [1:0] decision;
        integer lane;
        begin
            results = 128'b0;
            for (lane = 0; lane < 8; lane = lane + 1) begin
                price = prices[lane*16 +: 16];
                if (price < 16'd10000) decision = 2'b01;
                else if (price > 16'd10000) decision = 2'b10;
                else decision = 2'b00;
                results[lane*16 +: 16] = {14'b0,decision};
            end
            classify_eight = results;
        end
    endfunction

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            source_valid <= 1'b0;
            source_data <= 128'b0;
        end else if (sink_ready) begin
            source_valid <= sink_valid;
            if (sink_valid)
                source_data <= classify_eight(sink_data);
        end
    end
endmodule
