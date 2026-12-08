from pathlib import Path
import shutil, re
root=Path.cwd()
p=root/'fpga/rtl/hft_bridge_top.sv'
q=root/'fpga/hft_fpga.qsf'
b=root/'benchmark_backup'
b.mkdir(exist_ok=True)
for src in (p,q,root/'fpga/output_files/hft_fpga.sof'):
    dst=b/src.name
    if not dst.exists(): shutil.copy2(src,dst)
s=p.read_text()
a=s.index('    // All four PIOs')
z=s.index('    hft_hps_system u_hps_system',a)
s=s[:a]+'''    wire [15:0] price_cents;
    wire request_toggle;
    wire [1:0] decision_latched;
    wire completion_toggle;
    wire [31:0] last_cycles;
    hft_local_benchmark u_local (
        .clk(CLOCK_50), .reset_n(KEY0_N), .price(price_cents),
        .request(request_toggle), .completion(completion_toggle),
        .decision(decision_latched), .result(last_cycles)
    );

'''+s[z:]
p.write_text(s+'\n'+(Path(__file__).resolve().parent/'parallel_core.sv').read_text())
t=q.read_text()
t=re.sub(r'(?m)^set_global_assignment -name ENABLE_SIGNALTAP .*$', 'set_global_assignment -name ENABLE_SIGNALTAP OFF',t)
q.write_text(t)
print('Installed benchmark RTL; originals preserved in benchmark_backup. Compile hft_fpga.')
