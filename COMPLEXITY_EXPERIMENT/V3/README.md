# ECE535 V3 synthetic statistical complexity experiment

V3 uses the verified V2 network module unchanged. This is an isolated academic synthetic data benchmark, not a live trading implementation. Requests and responses remain 16 bytes, little-endian uint16 words. Four independent histories, 32 samples each; first valid sample fills a window, then newest sample is inserted at index zero. Invalid data does not update history. Type-zero reset clears one stream. Validation/status word remains V2-compatible, but words 3–7 are now statistics, not the old simulated order fields. No orders are executed.

Reply words: 0 sequence; 1 tag; 2 existing validation/status (0x8000 on reset); 3 floor mean; 4 min; 5 max; 6 floor weighted mean (newest 16 weighted 3, oldest 16 weighted 1, divide by 64); 7 floor population variance divided by 65536. Invalid/reset statistics are zero. Variance uses (32*sum(x*x)-sum(x)^2)>>26 with wide intermediates. Python independently evaluates centered squared deviations. Quantized variance is intentional to preserve 16-byte packets. RTL targets seven cycles (140 ns at 50 MHz), not yet verified. It uses a parallel square stage and registered reduction tree; DSP use and timing are not guaranteed until compilation.

## 1. Windows simulation (from repository root)

```powershell
cd .\COMPLEXITY_EXPERIMENT\V3
python benchmark_v3.py vectors --samples 10000 --output .
iverilog -g2012 -s tb_adapter_v3 -o adapter_v3_test w5500_probe_v3.sv tb_adapter_v3.sv
if ($LASTEXITCODE -ne 0) { throw 'RTL compile failed' }
vvp adapter_v3_test "+COUNT=$(Get-Content .\vector_count.txt)"
if ($LASTEXITCODE -ne 0) { throw 'RTL simulation failed' }
```

Expected (not yet observed): PASS: 10248 adapter vectors; 7 application cycles each. Testbench bypasses physical SPI. Do not install until it passes.

## 2. Install and compile

```powershell
cd ..\..
python .\COMPLEXITY_EXPERIMENT\V3\install_v3.py .
if ($LASTEXITCODE -ne 0) { throw 'Dry run failed' }
python .\COMPLEXITY_EXPERIMENT\V3\install_v3.py . --apply
if ($LASTEXITCODE -ne 0) { throw 'Install failed' }
git diff --stat
```

Installer checks experimental branch, normalized V2 hash, unchanged transport, and SPI HALF_DIV=2. It backs up existing RTL and SOF and replaces only fpga/rtl/w5500_probe.sv. Compile existing fpga/hft_fpga.qpf in Quartus 18.1. Do not add duplicate sources. Verify setup/hold constraints and resource use. Preserve reports and V3 SOF separately. No HPS/Platform Designer changes. If timing fails, do not program; inspect timing paths. Keep V2 artifacts unchanged.

## 3. ARM compute and UDP benchmark

With laptop Ethernet 192.168.1.10/24 connected directly to ARM port, verify ping to 192.168.1.123. On board mkdir -p /home/root/535/complexity_v3. Transfer arm_synthetic_v3.c, profile.c, profile_v3.bin using SCP from V3 directory (baseline_arm.c only needed to build optional V1 profiler). On board:

```sh
cd /home/root/535/complexity_v3
gcc -O2 -Wall -Wextra -std=c99 arm_synthetic_v3.c -o arm_synthetic_v3
gcc -O2 -Wall -Wextra -std=c99 -fno-inline profile.c -o profile_v3 -lrt
./profile_v3 profile_v3.bin 100
for i in 1 2 3 4 5; do echo "RUN $i"; ./profile_v3 profile_v3.bin 100; done | tee compute_v3.txt
./arm_synthetic_v3 192.168.1.123
```

Stop any old UDP server first. From Windows V3 directory:

```powershell
python benchmark_v3.py arm --samples 100 --output .\results\arm_v3_100.csv
python benchmark_v3.py arm --samples 10000 --output .\results\arm_v3_10000.csv
```

Stop ARM server. Copy compute_v3.txt to results before moving cable. Program the new V3 SOF only after successful compilation and timing review. Move cable to W5500, ping 192.168.1.124, then:

```powershell
python benchmark_v3.py fpga --samples 100 --output .\results\fpga_v3_100.csv
python benchmark_v3.py fpga --samples 10000 --output .\results\fpga_v3_10000.csv
python compare_v3.py .\results\arm_v3_10000.csv .\results\fpga_v3_10000.csv --samples 10000
```

Expected full run count 10,248 matched replies including 148 directed, 100 warmup and 10,000 measured. V2/V1 network oracles are not compatible with V3. Do not use outside the isolated synthetic lab network.

## 4. Evaluation

Record actual active human minutes by platform and task in existing engineering_log.csv, separately from unattended compilation. V3 computation replay includes checksum and replay overhead as in V2. FPGA cycles measure a narrower boundary and are initially simulation-only. V3 changes response fields and uses extra directed tests; measured input contents match V1/V2 except sequence. Repeat all versions under comparable conditions to avoid mistaking network variability for compute cost. Preserve failed attempts and report actual results, not targets. No hardware costs assumed beyond existing equipment unless purchases occur.
