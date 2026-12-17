# ECE 535 — V2 synthetic complexity experiment

Purpose: measure how added stateful statistical processing changes performance and engineering effort, using only synthetic data and the existing isolated lab link. This is not a live trading implementation. V1 remains the original verified Git tag. V3 is intentionally deferred until V2 has passed the hardware experiment.

## What changes

V2 preserves the original application behavior in reply words 0–4 for ordinary packets, but replaces the three original state-echo fields in words 5–7 with window mean (integer floor), minimum and maximum. The original simulated decision is unchanged; the statistics are observable benchmark outputs, not new trading signals. There are four independent 8-sample windows. The first valid sample fills a window; subsequent valid samples shift in one new value. Invalid market data does not modify history and yields zero statistics. A reserved type-0 packet with a valid symbol clears the corresponding stream's history and original state, returning `0x8000` in word 2 and zero in words 3–7. This enables repeatable runs without power cycling. Valid market data is included in the history even when the original simulated quantity checks reject its decision, matching the original state-update convention.

Network packet sizes remain 16 bytes each. The original W5500 network module is text-identical after normalizing line endings. The new mailbox core is two-stage: first pairwise sums/min/max and state update, then final reduction and response completion. Target computation time is 2 cycles (40 ns at 50 MHz), excluding mailbox and network overhead. The standalone testbench checks this. No Platform Designer, Linux, DMA, pinout, or SPI clock changes are required.

## Files

- `arm_synthetic_v2.c`: new ARM UDP application and reusable C core.
- `w5500_probe_v2.sv`: original transport + new statistics core.
- `baseline_arm.c`, `baseline_benchmark.py`: exact original source copied from the uploaded baseline (possibly normalized line endings); used for the controlled computation comparison.
- `benchmark_v2.py`: oracle, UDP benchmark and vector generator. `compare_v2.py`: strict paired comparison.
- `tb_adapter_v2.sv`: mailbox/adapter simulation, does not model the W5500 chip or validate actual Ethernet operation.
- `profile.c`: comparable V1/V2 C computation replay, excludes network, includes replay and checksum overhead.
- `install_v2.py`: guarded replacement of working RTL on the experimental branch only. Dry run by default.
- `LOCAL_VALIDATION.txt`: completed tests and limitations.
- `engineering_log_template.csv`: blank log template; preserve any existing log.

## 1. Extract and test locally (Windows PowerShell)

From the repository root, extract the package so these files are in `COMPLEXITY_EXPERIMENT\V2`. Do not replace the original integration directory. Check `git branch --show-current` is `experiment/algorithm-complexity`. In PowerShell:

```powershell
cd .\COMPLEXITY_EXPERIMENT\V2
python benchmark_v2.py vectors --samples 10000 --output .
iverilog -g2012 -s tb_adapter_v2 -o adapter_v2_test w5500_probe_v2.sv tb_adapter_v2.sv
if ($LASTEXITCODE -ne 0) { throw 'RTL compile failed' }
vvp adapter_v2_test "+COUNT=$(Get-Content .\vector_count.txt)"
```

Expected vector counts: V1 = 10,115, V2 = 10,142 (42 directed, 100 warmup, 10,000 measured). Expected simulation output: `PASS: 10142 adapter vectors; 2 application cycles each`. **This output is expected, not yet observed.** Do not install or program the RTL until the simulation passes. If `iverilog` is not on PATH use the installation previously used for your FPGA simulations, or send the error.

## 2. Install after the RTL simulation passes

From the repository root:

```powershell
python .\COMPLEXITY_EXPERIMENT\V2\install_v2.py .
python .\COMPLEXITY_EXPERIMENT\V2\install_v2.py . --apply
git diff --stat
```

The script verifies branch, original source hashes (LF/CRLF normalized), transport text and the 12.5 MHz SPI parameter. It backs up the original RTL and existing output SOF (if present), then replaces only `fpga/rtl/w5500_probe.sv`. The original integration directory stays untouched. If any check fails, stop and inspect the message; do not bypass the checks. Preserve the final V1 tagged bitstream independently. Do not add `w5500_probe_v2.sv` as a second Quartus design source; it defines the same module names as the original.

Open the existing `fpga/hft_fpga.qpf` in Quartus 18.1, run **Start Compilation**, and verify compilation success and setup/hold timing. Record ALMs, registers, memory bits, timing slack, and compilation duration. Save the new `.sof` under a distinct V2 name before any additional compilation. Program the new bitstream using your established JTAG procedure only after simulation and timing checks pass. The old top-level build marker may remain unchanged; the extra statistics and reset reply are the definitive V2 protocol checks.

## 3. ARM application and computation replay

Connect the laptop to the existing onboard ARM Ethernet lab interface. Copy `arm_synthetic_v2.c`, `baseline_arm.c`, `profile.c`, `profile_v1.bin`, `profile_v2.bin` into a **new** board directory, e.g. `/home/root/535/complexity_v2/`, using your existing file-transfer method. The `.bin` files are generated by the vectors command above. Do not overwrite your original ARM executable.

On the board:

```sh
cd /home/root/535/complexity_v2
gcc -O2 -Wall -Wextra -std=c99 arm_synthetic_v2.c -o arm_synthetic_v2
gcc -O2 -Wall -Wextra -std=c99 -fno-inline -DPROFILE_V1 profile.c -o profile_v1 -lrt
gcc -O2 -Wall -Wextra -std=c99 -fno-inline profile.c -o profile_v2 -lrt
./profile_v1 profile_v1.bin 100
./profile_v2 profile_v2.bin 100
```

Record the outputs. Each profile verifies all reference vectors before timing; prefix records are replayed outside the timer for each repetition. Timed work includes replay, the processing function and output checksum overhead, so it is not a pure instruction count. Run several times with identical CPU settings and report repeat-to-repeat variation. V1 and V2 have identical measured packet contents except sequence numbers; both use 100 warmup packets. The V2 protocol has 27 extra directed tests/resets outside the measured phase. The baseline and V2 profile results should not be compared as exact one-to-one cycle counts with FPGA core cycles; clearly label measurement boundaries.

Stop the old ARM UDP server if it is running, then start the new one:

```sh
./arm_synthetic_v2 192.168.1.123
```

From Windows PowerShell in the V2 directory, while connected to the ARM port:

```powershell
python benchmark_v2.py arm --samples 10000 --output .\results\arm_v2_10000.csv
```

Expected: all 10,142 replies match the oracle. Record actual results. Stop the V2 ARM server after collecting its results. Move the Ethernet cable to the W5500, check the existing lab link, and use the new V2 FPGA bitstream. First run a short test, then the measured experiment:

```powershell
python benchmark_v2.py fpga --samples 100 --output .\results\fpga_v2_100.csv
python benchmark_v2.py fpga --samples 10000 --output .\results\fpga_v2_10000.csv
python compare_v2.py .\results\arm_v2_10000.csv .\results\fpga_v2_10000.csv --samples 10000
```

V2 is a changed response protocol; the old benchmark/dashboard is not compatible with V2. Do not use old dashboard or compare scripts to test V2. Do not connect to any live exchange or non-lab target.

## 4. Record engineering effort

Use the existing `COMPLEXITY_EXPERIMENT/engineering_log.csv`, or copy the blank template if none exists. Record actual active minutes separately for Shared specification/Python, ARM implementation, FPGA implementation, simulation, integration, debugging, verification and reporting. Record unattended compilation minutes separately; don't count them as active labor. Track human engineering hours, including time spent reviewing and integrating AI-assisted code, but do not invent AI or human time. An illustrative labor rate can be applied after collecting real time; distinguish marginal V2 effort from historical V1 effort. This is an incremental comparison with infrastructure reuse, not a from-scratch cost estimate. Preserve all unsuccessful tests too.

## 5. Report metrics

For each version, record repeated mean/median/P99/jitter RTT, measured transaction count and errors, effective sequential reply rate, C computation replay timing, FPGA application cycle count, FPGA resource usage, compilation time, active engineering hours by platform and additional components purchased. Compare equal measured workloads and fixed transport settings. Repeat V1 on the same equipment if conditions have changed. Keep the prior V1 historical results separate from a new controlled comparison. The added statistical computations may change compute-only latency without producing a detectable RTT difference; that is a valid finding, not a failed experiment.

The old V1 bitstream and source are preserved by the original tag. Restore the appropriate V1 bitstream and server for baseline measurements; do not run the V2 oracle against V1 hardware or vice versa.
