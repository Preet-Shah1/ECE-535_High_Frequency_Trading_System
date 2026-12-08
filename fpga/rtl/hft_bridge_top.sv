// ECE 535 DE1-SoC HPS/FPGA top-level wrapper
// Needs official DE1-SoC HPS pin assignments and suitable boot handoff.

module hft_bridge_top (
    input  wire CLOCK_50,
    output wire W5500_SCLK,
    output wire W5500_MOSI,
    input  wire W5500_MISO,
    output wire W5500_CS_N,
    output wire W5500_RST_N,
    input  wire W5500_INT_N,
    input  wire KEY0_N,
    output wire [14:0] memory_mem_a,
    output wire [2:0] memory_mem_ba,
    output wire memory_mem_ck,
    output wire memory_mem_ck_n,
    output wire memory_mem_cke,
    output wire memory_mem_cs_n,
    output wire memory_mem_ras_n,
    output wire memory_mem_cas_n,
    output wire memory_mem_we_n,
    output wire memory_mem_reset_n,
    inout  wire [31:0] memory_mem_dq,
    inout  wire [3:0] memory_mem_dqs,
    inout  wire [3:0] memory_mem_dqs_n,
    output wire memory_mem_odt,
    output wire [3:0] memory_mem_dm,
    input  wire memory_oct_rzqin,
    output wire peripheral_hps_io_emac1_inst_TX_CLK,
    output wire peripheral_hps_io_emac1_inst_TXD0,
    output wire peripheral_hps_io_emac1_inst_TXD1,
    output wire peripheral_hps_io_emac1_inst_TXD2,
    output wire peripheral_hps_io_emac1_inst_TXD3,
    input  wire peripheral_hps_io_emac1_inst_RXD0,
    inout  wire peripheral_hps_io_emac1_inst_MDIO,
    output wire peripheral_hps_io_emac1_inst_MDC,
    input  wire peripheral_hps_io_emac1_inst_RX_CTL,
    output wire peripheral_hps_io_emac1_inst_TX_CTL,
    input  wire peripheral_hps_io_emac1_inst_RX_CLK,
    input  wire peripheral_hps_io_emac1_inst_RXD1,
    input  wire peripheral_hps_io_emac1_inst_RXD2,
    input  wire peripheral_hps_io_emac1_inst_RXD3,
    inout  wire peripheral_hps_io_sdio_inst_CMD,
    inout  wire peripheral_hps_io_sdio_inst_D0,
    inout  wire peripheral_hps_io_sdio_inst_D1,
    output wire peripheral_hps_io_sdio_inst_CLK,
    inout  wire peripheral_hps_io_sdio_inst_D2,
    inout  wire peripheral_hps_io_sdio_inst_D3,
    inout  wire peripheral_hps_io_usb1_inst_D0,
    inout  wire peripheral_hps_io_usb1_inst_D1,
    inout  wire peripheral_hps_io_usb1_inst_D2,
    inout  wire peripheral_hps_io_usb1_inst_D3,
    inout  wire peripheral_hps_io_usb1_inst_D4,
    inout  wire peripheral_hps_io_usb1_inst_D5,
    inout  wire peripheral_hps_io_usb1_inst_D6,
    inout  wire peripheral_hps_io_usb1_inst_D7,
    input  wire peripheral_hps_io_usb1_inst_CLK,
    output wire peripheral_hps_io_usb1_inst_STP,
    input  wire peripheral_hps_io_usb1_inst_DIR,
    input  wire peripheral_hps_io_usb1_inst_NXT,
    input  wire peripheral_hps_io_uart0_inst_RX,
    output wire peripheral_hps_io_uart0_inst_TX,
    inout  wire peripheral_hps_io_i2c0_inst_SDA,
    inout  wire peripheral_hps_io_i2c0_inst_SCL,
    inout  wire peripheral_hps_io_gpio_inst_GPIO53
);

    wire [15:0] price_cents;
    wire request_toggle;
    wire [1:0] decision_latched;
    wire completion_toggle;
    wire [31:0] last_cycles;
    wire [31:0] market_result;
    wire [7:0] w5500_version;
    wire w5500_done;

    wire [31:0] w5500_debug, w5500_packets, w5500_errors;
    assign last_cycles = (price_cents == 16'd200)
        ? {23'd0, w5500_done, w5500_version}
        : (price_cents == 16'd201) ? w5500_debug
        : (price_cents == 16'd202) ? w5500_packets
        : (price_cents == 16'd203) ? w5500_errors
        : (price_cents == 16'd204) ? 32'h4d4b5531
        : (price_cents == 16'd205) ? 32'd12500
        : market_result;

    w5500_probe #(.HALF_DIV(2)) u_w5500_probe (
        .clk(CLOCK_50),
        .reset_n(KEY0_N),
        .miso(W5500_MISO),
        .mosi(W5500_MOSI),
        .sclk(W5500_SCLK),
        .cs_n(W5500_CS_N),
        .rst_n(W5500_RST_N),
        .version(w5500_version),
        .done(w5500_done),
        .debug(w5500_debug), .packets(w5500_packets), .errors(w5500_errors)
    );
    hft_market_wrapper u_local (
        .clk(CLOCK_50), .reset_n(KEY0_N), .price(price_cents),
        .request(request_toggle), .completion(completion_toggle),
        .decision(decision_latched), .result(market_result)
    );

    hft_hps_system u_hps_system (
        .config_clk_clk        (CLOCK_50),
        .reset_n               (KEY0_N),
        .price_export_export   (price_cents),
        .control_export_export (request_toggle),
        .decision_export_export(decision_latched),
        .status_export_export  (completion_toggle),
		  .cycles_export_export  (last_cycles),
        .memory_mem_a(memory_mem_a),
        .memory_mem_ba(memory_mem_ba),
        .memory_mem_ck(memory_mem_ck),
        .memory_mem_ck_n(memory_mem_ck_n),
        .memory_mem_cke(memory_mem_cke),
        .memory_mem_cs_n(memory_mem_cs_n),
        .memory_mem_ras_n(memory_mem_ras_n),
        .memory_mem_cas_n(memory_mem_cas_n),
        .memory_mem_we_n(memory_mem_we_n),
        .memory_mem_reset_n(memory_mem_reset_n),
        .memory_mem_dq(memory_mem_dq),
        .memory_mem_dqs(memory_mem_dqs),
        .memory_mem_dqs_n(memory_mem_dqs_n),
        .memory_mem_odt(memory_mem_odt),
        .memory_mem_dm(memory_mem_dm),
        .memory_oct_rzqin(memory_oct_rzqin),
        .peripheral_hps_io_emac1_inst_TX_CLK(peripheral_hps_io_emac1_inst_TX_CLK),
        .peripheral_hps_io_emac1_inst_TXD0(peripheral_hps_io_emac1_inst_TXD0),
        .peripheral_hps_io_emac1_inst_TXD1(peripheral_hps_io_emac1_inst_TXD1),
        .peripheral_hps_io_emac1_inst_TXD2(peripheral_hps_io_emac1_inst_TXD2),
        .peripheral_hps_io_emac1_inst_TXD3(peripheral_hps_io_emac1_inst_TXD3),
        .peripheral_hps_io_emac1_inst_RXD0(peripheral_hps_io_emac1_inst_RXD0),
        .peripheral_hps_io_emac1_inst_MDIO(peripheral_hps_io_emac1_inst_MDIO),
        .peripheral_hps_io_emac1_inst_MDC(peripheral_hps_io_emac1_inst_MDC),
        .peripheral_hps_io_emac1_inst_RX_CTL(peripheral_hps_io_emac1_inst_RX_CTL),
        .peripheral_hps_io_emac1_inst_TX_CTL(peripheral_hps_io_emac1_inst_TX_CTL),
        .peripheral_hps_io_emac1_inst_RX_CLK(peripheral_hps_io_emac1_inst_RX_CLK),
        .peripheral_hps_io_emac1_inst_RXD1(peripheral_hps_io_emac1_inst_RXD1),
        .peripheral_hps_io_emac1_inst_RXD2(peripheral_hps_io_emac1_inst_RXD2),
        .peripheral_hps_io_emac1_inst_RXD3(peripheral_hps_io_emac1_inst_RXD3),
        .peripheral_hps_io_sdio_inst_CMD(peripheral_hps_io_sdio_inst_CMD),
        .peripheral_hps_io_sdio_inst_D0(peripheral_hps_io_sdio_inst_D0),
        .peripheral_hps_io_sdio_inst_D1(peripheral_hps_io_sdio_inst_D1),
        .peripheral_hps_io_sdio_inst_CLK(peripheral_hps_io_sdio_inst_CLK),
        .peripheral_hps_io_sdio_inst_D2(peripheral_hps_io_sdio_inst_D2),
        .peripheral_hps_io_sdio_inst_D3(peripheral_hps_io_sdio_inst_D3),
        .peripheral_hps_io_usb1_inst_D0(peripheral_hps_io_usb1_inst_D0),
        .peripheral_hps_io_usb1_inst_D1(peripheral_hps_io_usb1_inst_D1),
        .peripheral_hps_io_usb1_inst_D2(peripheral_hps_io_usb1_inst_D2),
        .peripheral_hps_io_usb1_inst_D3(peripheral_hps_io_usb1_inst_D3),
        .peripheral_hps_io_usb1_inst_D4(peripheral_hps_io_usb1_inst_D4),
        .peripheral_hps_io_usb1_inst_D5(peripheral_hps_io_usb1_inst_D5),
        .peripheral_hps_io_usb1_inst_D6(peripheral_hps_io_usb1_inst_D6),
        .peripheral_hps_io_usb1_inst_D7(peripheral_hps_io_usb1_inst_D7),
        .peripheral_hps_io_usb1_inst_CLK(peripheral_hps_io_usb1_inst_CLK),
        .peripheral_hps_io_usb1_inst_STP(peripheral_hps_io_usb1_inst_STP),
        .peripheral_hps_io_usb1_inst_DIR(peripheral_hps_io_usb1_inst_DIR),
        .peripheral_hps_io_usb1_inst_NXT(peripheral_hps_io_usb1_inst_NXT),
        .peripheral_hps_io_uart0_inst_RX(peripheral_hps_io_uart0_inst_RX),
        .peripheral_hps_io_uart0_inst_TX(peripheral_hps_io_uart0_inst_TX),
        .peripheral_hps_io_i2c0_inst_SDA(peripheral_hps_io_i2c0_inst_SDA),
        .peripheral_hps_io_i2c0_inst_SCL(peripheral_hps_io_i2c0_inst_SCL),
        .peripheral_hps_io_gpio_inst_GPIO53(peripheral_hps_io_gpio_inst_GPIO53)
    );
endmodule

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
