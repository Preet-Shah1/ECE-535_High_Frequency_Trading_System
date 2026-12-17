`timescale 1ns/1ps
// Exercise the original mailbox adapter, bypassing SPI transport.
module tb_adapter_v3;
    reg clk = 0, reset_n = 1;
    wire mosi, sclk, cs_n, rst_n, done;
    wire [7:0] version;
    wire [31:0] debug, packets, errors;
    reg [255:0] vectors [0:60999];
    integer count, i, j;
    always #10 clk = ~clk;
    w5500_probe #(.HALF_DIV(2)) dut (
        .clk(clk), .reset_n(reset_n), .miso(1'b0),
        .mosi(mosi), .sclk(sclk), .cs_n(cs_n), .rst_n(rst_n),
        .version(version), .done(done), .debug(debug),
        .packets(packets), .errors(errors)
    );
    initial begin
        if (!$value$plusargs("COUNT=%d", count) || count < 1 || count > 61000)
            $fatal(1, "Supply +COUNT=<vector count>");
        $readmemh("vectors.hex", vectors, 0, count-1);
        #1 reset_n = 0;
        repeat (3) @(negedge clk);
        reset_n = 1;
        dut.rst_n = 1;
        for (i = 0; i < count; i = i + 1) begin
            dut.state = 8'd32;
            dut.payload = vectors[i][255:128];
            for (j = 0; j < 32 && dut.state != 8'd20; j = j + 1)
                @(negedge clk);
            if (dut.state != 8'd20 || dut.payload !== vectors[i][127:0])
                $fatal(1, "Vector %0d got=%032h expected=%032h state=%0d", i,
                       dut.payload, vectors[i][127:0], dut.state);
            if (dut.u_synthetic_core.cycles !== 32'd7)
                $fatal(1, "Unexpected V3 computation cycles at %0d", i);
            if (dut.u_synthetic_core.completed !== i+1)
                $fatal(1, "Unexpected completion count at %0d", i);
        end
        $display("PASS: %0d adapter vectors; 7 application cycles each", count);
        $finish;
    end
endmodule
