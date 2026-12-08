`timescale 1ns/1ps
module tb_trading_8lane_stream_adapter;
    reg clk=0;
    always #10 clk=~clk;  // 50 MHz
    reg reset_n=0;
    reg [127:0] sink_data=0;
    reg sink_valid=0;
    wire sink_ready;
    wire [127:0] source_data;
    wire source_valid;
    reg source_ready=0;
    localparam WORDS=128;
    reg [127:0] stimuli [0:WORDS-1];
    reg [127:0] expected [0:WORDS-1];
    integer sent=0, received=0, cycles=0, stalls=0;
    integer i,j;
    reg [15:0] p;
    reg [1:0] d;

    trading_8lane_stream_adapter dut(
        .clk(clk), .reset_n(reset_n),
        .sink_data(sink_data), .sink_valid(sink_valid), .sink_ready(sink_ready),
        .source_data(source_data), .source_valid(source_valid), .source_ready(source_ready)
    );

    initial begin
        for (i=0; i<WORDS; i=i+1) begin
            stimuli[i]=128'b0;
            expected[i]=128'b0;
            for (j=0; j<8; j=j+1) begin
                // covers threshold, below, above, and broad 16-bit values
                case ((i+j)%5)
                    0: p=16'd9950;
                    1: p=16'd10000;
                    2: p=16'd10125;
                    3: p=16'd0;
                    default: p=16'hffff;
                endcase
                stimuli[i][j*16 +: 16]=p;
                if (p<16'd10000) d=2'b01;
                else if (p>16'd10000) d=2'b10;
                else d=2'b00;
                expected[i][j*16 +: 16]={14'b0,d};
            end
        end
        repeat (4) @(negedge clk);
        reset_n=1;
        sink_valid=1;
        sink_data=stimuli[0];
        source_ready=1;
        while (received<WORDS && cycles<10000) begin
            reg accepted;
            @(posedge clk);
            cycles=cycles+1;
            accepted = sink_valid && sink_ready;
            if (source_valid && !source_ready) stalls=stalls+1;
            if (source_valid && source_ready) begin
                if (source_data !== expected[received]) begin
                    $display("FAIL word=%0d got=%h exp=%h",received,source_data,expected[received]);
                    $finish;
                end
                received=received+1;
            end
            if (accepted) sent=sent+1;
            @(negedge clk);
            if (accepted) sink_valid=0;
            if (!sink_valid && sent<WORDS) begin
                sink_data=stimuli[sent];
                sink_valid=1;
            end
            // Randomized downstream backpressure, including multi-cycle stalls.
            source_ready=(($random & 32'h7fffffff)%5 != 0) && (cycles%17<11);
        end
        if (received!=WORDS || sent!=WORDS) begin
            $display("FAIL timeout/word count sent=%0d received=%0d",sent,received);
            $finish;
        end
        $display("ALL ADAPTER TESTS PASSED: %0d words (%0d prices), %0d stalled output cycles",received,received*8,stalls);
        $finish;
    end
endmodule
