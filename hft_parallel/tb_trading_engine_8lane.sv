`timescale 1ns/1ps
module tb_trading_engine_8lane;
    reg clk = 0;
    always #10 clk = ~clk; // 50 MHz
    reg reset_n = 0;
    reg input_valid = 0;
    reg [127:0] prices = 0;
    wire output_valid;
    wire [15:0] decisions;
    integer errors = 0;
    integer cycles = 0;
    integer lane;

    trading_engine_8lane #(.LANES(8)) dut (
        .clk(clk), .reset_n(reset_n), .input_valid(input_valid),
        .prices(prices), .output_valid(output_valid), .decisions(decisions)
    );

    function [1:0] golden;
        input [15:0] price;
        begin
            if (price < 16'd10000) golden = 2'b01;
            else if (price > 16'd10000) golden = 2'b10;
            else golden = 2'b00;
        end
    endfunction

    // Driven on falling edges; sampled/checked after rising edge.
    task apply_and_check;
        input valid;
        input [127:0] p;
        begin
            @(negedge clk);
            input_valid = valid;
            prices = p;
            @(posedge clk);
            #1;
            cycles = cycles + 1;
            if (output_valid !== valid) begin
                $display("FAIL cycle %0d: output_valid=%b expected=%b", cycles,output_valid,valid);
                errors = errors + 1;
            end
            if (valid) begin
                for (lane=0; lane<8; lane=lane+1) begin
                    if (decisions[lane*2 +: 2] !== golden(p[lane*16 +: 16])) begin
                        $display("FAIL cycle %0d lane %0d price %0d got %b expected %b", cycles,lane,p[lane*16 +: 16],decisions[lane*2 +: 2],golden(p[lane*16 +: 16]));
                        errors = errors + 1;
                    end
                end
            end
        end
    endtask

    integer n;
    reg [127:0] batch;
    initial begin
        repeat(3) @(negedge clk);
        reset_n=1;
        // Basic boundary cases, all lanes exercised.
        batch = {16'd65535,16'd10001,16'd10000,16'd9999,
                 16'd0,16'd10125,16'd10000,16'd9950};
        apply_and_check(1'b1,batch);
        apply_and_check(1'b0,128'd0);
        // 100 consecutive valid cycles = 800 tested decisions.
        for(n=0;n<100;n=n+1) begin
            for(integer j=0;j<8;j=j+1)
                batch[j*16 +: 16] = ((n*397 + j*73) % 65536);
            apply_and_check(1'b1,batch);
        end
        apply_and_check(1'b0,128'd0);
        if (errors==0) $display("ALL 8-LANE TESTS PASSED: 808 decisions checked");
        else $display("8-LANE TESTS FAILED: %0d errors",errors);
        $finish;
    end
endmodule
