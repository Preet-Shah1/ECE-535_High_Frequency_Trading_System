ECE535 LIVE VISUAL DEMO — SIMPLE WHITE UI
======================
Requires Python 3.8+ and a normal modern browser. No pip, API, internet, or
FPGA changes required. Extract ece535_live_demo into the project root, beside
w5500_market_integration and FINAL_RESULTS.

Windows PowerShell, project root:
  python .\ece535_live_demo\demo_dashboard.py

If the browser does not open, visit http://127.0.0.1:8765 manually.
Keep the Python terminal open. Click Full screen for presentation mode.

LIVE DEMO (same 1,000 measured messages on each endpoint recommended):
1. Power on the board. If necessary, program artifacts/hft_fpga_final_12p5mhz.sof
   using your existing Quartus Programmer procedure. No compilation required.
2. Verify ./w5500_market_status (build 0x4d4b5531, SPI 12500 kHz).
3. Ensure laptop Ethernet IPv4 192.168.1.10/24; attach cable to onboard RJ45.
4. Board serial terminal: cd /home/root/535 && ./arm_synthetic
5. In the dashboard choose 1000 and click Run ARM. Wait for PASS.
6. Stop ARM server using Ctrl+C. Move Ethernet cable to W5500. Wait for link
   and verify ping 192.168.1.124 from PowerShell. Click Run FPGA. Wait for PASS.
7. The speedup and paired correctness appear only when both runs are complete
   and the requests/replies match exactly. Compare measured bars and graphs.
8. Check ./w5500_market_status again over serial; expect 1115 additional
   transmissions for a 1000-sample run, if no reset or other UDP traffic.

Saved final results tab uses the actual local 10,000-measurement CSVs:
  FINAL_RESULTS/arm_market_final_10000.csv
  FINAL_RESULTS/fpga_market_w5500_10000.csv
The simplified UI shows headline results, endpoint summaries, a latency trace and a reply-rate comparison.
No simulated results or substitute measurements are bundled. If missing,
copy those files from the verified repository snapshot. Live CSVs are saved
in DEMO_RESULTS/<timestamp>/ and never replace FINAL_RESULTS.

The GUI invokes the original benchmark.py with its original timing loop and
oracle. It reads CSVs periodically; progress may update in chunks because the
original benchmark buffers file writes. Fast runs may finish between updates.
Figures use measured rows only, excluding directed tests and warmup. Plots
sample the displayed points for legibility; numerical metrics use all rows.
Reply rate is reciprocal mean RTT, not a saturated throughput measurement.
The dashboard does not run ARM and FPGA simultaneously; each is measured
sequentially over the isolated lab link. No actual trades or market connectivity.

Troubleshooting:
- If port 8765 is occupied, use --port 8766 and open the matching localhost URL.
- If another folder was used, pass --root "C:\path\to\project".
- If a run fails, check cable, ping, correct FPGA build, ARM server and Ethernet
  adapter. Expand Benchmark error details to see the original failure; do not report it as a pass.
- The saved-results tab is the fallback if live hardware fails.
- Keep the same sample count for both runs. Each endpoint can be rerun.
- Ctrl+C in the dashboard terminal shuts down the local web server. Do not
  close it while a benchmark is in progress.

Validation: local HTTP API ran both endpoints against independent instances of
the existing C reference server, with 10,115 matching replies and saved-CSV
mode verified. Browser rendering tested with the returned local-test JSON
because the sandbox browser blocks localhost network navigation. Windows and
physical FPGA operation of this new wrapper still require your rehearsal.
