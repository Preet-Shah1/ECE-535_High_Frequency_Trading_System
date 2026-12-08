ECE 535 isolated synthetic UDP packet-processing integration

This package uses the uploaded w5500_probe.sv and trading_stream_mmio.sv.
The previously verified UDP controller calls a renamed copy of the original
mailbox logic internally after the receive command completes. States 32-40
write/read the mailbox and reverse byte order. The original HPS/MMIO path
is unchanged. The new core has separate state and is reset when W5500 resets.
The response is 16 bytes (no ARM processing-time footer), matching the new
ARM reference and Python oracle. Do not use the old 24-byte benchmark here.
Only synthetic packets on the isolated lab link; no exchange connectivity.

Install: python install.py PROJECT_ROOT --mhz 12.5
Rollback: python install.py PROJECT_ROOT --restore-echo --mhz 12.5
Installer verifies source against known revisions and backs up files first.
Always compile and program after changing source. Qsys and QSF unchanged.

Optional adapter simulation (from package directory):
  iverilog -g2012 -s tb_adapter -o adapter_test w5500_probe.sv tb_adapter.sv
  vvp adapter_test
This unit test injects payloads into the actual adapter, not the SPI layer.
Simulation was not run in creation environment (no HDL simulator installed).

Diagnostics: selector 204 = 0x4d4b5531; selector 205 = 12500 at 12.5 MHz.
These identify the configured integrated build, not an oscilloscope measurement.
Selectors 200-203 remain unchanged. All four order books are initialized
by valid snapshots at the beginning of every benchmark.

ARM: gcc -std=gnu99 -O3 -Wall -o arm_synthetic arm_synthetic.c
     ./arm_synthetic
Laptop: python benchmark.py arm --samples 10000 --output arm.csv
FPGA:   python benchmark.py fpga --samples 10000 --output fpga.csv
Compare: python compare.py arm.csv fpga.csv --samples 10000
If using a single cable, run ARM with onboard RJ45 connected, then move cable
to W5500 and run FPGA after programming. Check route and ping each time.

Validation performed during package creation: installer/rollback on source
copies, Python syntax, C compilation and 10,000 measured transactions plus
15 directed/100 warmup on local loopback against independent Python oracle.
Local loopback timing is NOT a DE1-SoC performance measurement. Quartus,
HDL simulation and board-level integrated testing remain to be performed.
