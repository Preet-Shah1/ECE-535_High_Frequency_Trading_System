module trading_stream_mmio (
    input  wire        clk,
    input  wire        reset_n,

    // Avalon-MM slave interface
    input  wire [2:0]  avs_address,
    input  wire        avs_read,
    input  wire        avs_write,
    input  wire [31:0] avs_writedata,

    output reg  [31:0] avs_readdata,
    output wire        avs_waitrequest
);

    localparam [2:0] REG_INPUT_DATA   = 3'd0;
    localparam [2:0] REG_OUTPUT_DATA  = 3'd1;
    localparam [2:0] REG_STATUS       = 3'd2;
    localparam [2:0] REG_INPUT_COUNT  = 3'd3;
    localparam [2:0] REG_OUTPUT_COUNT = 3'd4;

    wire        price_ready;
    wire        decision_valid;
    wire [1:0]  decision_data;

    wire [4:0] input_count;
    wire [4:0] output_count;

    wire blocked_write =
        avs_write &&
        (avs_address == REG_INPUT_DATA) &&
        !price_ready;

    wire blocked_read =
        avs_read &&
        (avs_address == REG_OUTPUT_DATA) &&
        !decision_valid;

    // Avalon transaction is accepted only when
    // waitrequest is low at the sampling edge.
    assign avs_waitrequest =
        blocked_write || blocked_read;

    wire push_price =
        avs_write &&
        !avs_read &&
        !avs_waitrequest &&
        (avs_address == REG_INPUT_DATA);

    wire pop_decision =
        avs_read &&
        !avs_write &&
        !avs_waitrequest &&
        (avs_address == REG_OUTPUT_DATA);

    trading_stream_pipeline pipeline (
        .clk(clk),
        .reset_n(reset_n),

        .price_valid(push_price),
        .price_ready(price_ready),
        .price_data(avs_writedata[15:0]),

        .decision_valid(decision_valid),
        .decision_ready(pop_decision),
        .decision_data(decision_data),

        .input_count(input_count),
        .output_count(output_count)
    );

    // Combinational read data, available before
    // the clock edge that accepts the read.
    always @(*) begin
        avs_readdata = 32'd0;

        case (avs_address)
            REG_OUTPUT_DATA: begin
                avs_readdata = {30'd0, decision_data};
            end

            REG_STATUS: begin
                avs_readdata = {
                    28'd0,
                    (output_count == 5'd16),
                    (input_count == 5'd16),
                    decision_valid,
                    price_ready
                };
            end

            REG_INPUT_COUNT: begin
                avs_readdata = {27'd0, input_count};
            end

            REG_OUTPUT_COUNT: begin
                avs_readdata = {27'd0, output_count};
            end

            default: begin
                avs_readdata = 32'd0;
            end
        endcase
    end

endmodule