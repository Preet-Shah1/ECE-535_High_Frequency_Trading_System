from pathlib import Path
import shutil, datetime, argparse
p=argparse.ArgumentParser(); p.add_argument('root',nargs='?',default='.'); a=p.parse_args()
root=Path(a.root).resolve(); rtl=root/'fpga'/'rtl'; top=rtl/'hft_bridge_top.sv'; probe=rtl/'w5500_probe.sv'
s=top.read_text(); old='''    assign last_cycles = (price_cents == 16'd200)
        ? {23'd0, w5500_done, w5500_version}
        : market_result;'''
new='''    wire [31:0] w5500_debug, w5500_packets, w5500_errors;
    assign last_cycles = (price_cents == 16'd200)
        ? {23'd0, w5500_done, w5500_version}
        : (price_cents == 16'd201) ? w5500_debug
        : (price_cents == 16'd202) ? w5500_packets
        : (price_cents == 16'd203) ? w5500_errors
        : market_result;'''
assert s.count(old)==1 and s.count('.done(w5500_done)')==1, 'Unexpected top-level source; no changes made'
assert 'module w5500_probe' in probe.read_text()
b=root/('W5500_BEFORE_ECHO_'+datetime.datetime.now().strftime('%Y%m%d_%H%M%S')); b.mkdir()
for f in (top,probe): shutil.copy2(f,b/f.name)
for f in (root/'fpga/hft_fpga.qsf',root/'fpga/output_files/hft_fpga.sof'):
    if f.exists(): shutil.copy2(f,b/f.name)
s=s.replace(old,new).replace('.done(w5500_done)', '.done(w5500_done),\n        .debug(w5500_debug), .packets(w5500_packets), .errors(w5500_errors)')
top.write_text(s); shutil.copy2(Path(__file__).with_name('w5500_probe.sv'),probe)
print('Installed. Backup:',b)
