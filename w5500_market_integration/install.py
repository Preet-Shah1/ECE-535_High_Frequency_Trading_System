import argparse, datetime, pathlib, shutil, zipfile
p=argparse.ArgumentParser();p.add_argument('root',type=pathlib.Path);p.add_argument('--mhz',choices=['5','12.5','25'],default='12.5');p.add_argument('--restore-echo',action='store_true');a=p.parse_args()
here=pathlib.Path(__file__).resolve().parent; rtl=a.root/'fpga'/'rtl'
with zipfile.ZipFile(here/'reference.zip') as z:
    ref={n:z.read(n).decode() for n in z.namelist()}
market_probe=(here/'w5500_probe.sv').read_text()
def top_variant(mhz,market):
    d={'5':5,'12.5':2,'25':1}[mhz]
    t=ref['hft_bridge_top.sv'].replace('w5500_probe u_w5500_probe (',f'w5500_probe #(.HALF_DIV({d})) u_w5500_probe (',1)
    if market:
        t=t.replace(': market_result;',f": (price_cents == 16'd204) ? 32'h4d4b5531\n        : (price_cents == 16'd205) ? 32'd{int(float(mhz)*1000)}\n        : market_result;",1)
    return t
allowed=[ref['hft_bridge_top.sv']]+[top_variant(f,m) for f in ['5','12.5','25'] for m in [False,True]]
if (rtl/'hft_bridge_top.sv').read_text() not in allowed: raise SystemExit('Unexpected top source; nothing modified')
if (rtl/'w5500_probe.sv').read_text() not in [ref['w5500_probe.sv'],market_probe]: raise SystemExit('Unexpected UDP source; nothing modified')
if (rtl/'trading_stream_mmio.sv').read_text()!=ref['trading_stream_mmio.sv']: raise SystemExit('Unexpected reference core; nothing modified')
backup=a.root/'FINAL_RESULTS'/('BEFORE_SYNTHETIC_'+datetime.datetime.now().strftime('%Y%m%d_%H%M%S_%f'));backup.mkdir(parents=True)
for n in ['rtl/hft_bridge_top.sv','rtl/w5500_probe.sv','rtl/trading_stream_mmio.sv','hft_fpga.qsf','hft_fpga.qpf','output_files/hft_fpga.sof']:
    f=a.root/'fpga'/n
    if f.exists(): shutil.copy2(f,backup/f.name)
market=not a.restore_echo
(rtl/'hft_bridge_top.sv').write_text(top_variant(a.mhz,market))
(rtl/'w5500_probe.sv').write_text(market_probe if market else ref['w5500_probe.sv'])
print('Backup:',backup); print('Configured',a.mhz,'MHz', 'synthetic application' if market else 'echo', '; compile and program before testing.')
