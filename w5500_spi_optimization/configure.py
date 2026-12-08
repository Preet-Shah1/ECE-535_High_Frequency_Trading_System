import argparse, pathlib, shutil, zipfile, hashlib, datetime
p=argparse.ArgumentParser(); p.add_argument('root',type=pathlib.Path); p.add_argument('--mhz',choices=['5','12.5','25'],default='12.5'); a=p.parse_args()
rtl=a.root/'fpga'/'rtl'; here=pathlib.Path(__file__).resolve().parent
with zipfile.ZipFile(here/'reference.zip') as z:
 originals={n:z.read(n).decode().replace('\r\n','\n') for n in ['hft_bridge_top.sv','w5500_probe.sv']}
variants={}
for freq,div in [('5',5),('12.5',2),('25',1)]:
 for mode in ['echo']:
  top=originals['hft_bridge_top.sv'].replace('w5500_probe u_w5500_probe (',f'w5500_probe #(.HALF_DIV({div})) u_w5500_probe (',1)
  probe=originals['w5500_probe.sv']
  variants[(freq,mode)]={'hft_bridge_top.sv':top,'w5500_probe.sv':probe}
for n in originals:
 current=(rtl/n).read_text()
 if current not in [originals[n]]+[v[n] for v in variants.values()]: raise SystemExit(f'Refusing to overwrite unexpected source: {n}')
backup=a.root/'FINAL_RESULTS'/('W5500_BEFORE_'+datetime.datetime.now().strftime('%Y%m%d_%H%M%S_%f')); backup.mkdir(parents=True)
for n in originals: shutil.copy2(rtl/n,backup/n)
for n in ['hft_fpga.qsf','hft_fpga.qpf','output_files/hft_fpga.sof']:
 f=a.root/'fpga'/n
 if f.exists(): shutil.copy2(f,backup/f.name)
for n,s in variants[(a.mhz,'echo')].items(): (rtl/n).write_text(s)
print('Backup:',backup); print('Configured',a.mhz,'MHz','echo','; compile before programming.')
