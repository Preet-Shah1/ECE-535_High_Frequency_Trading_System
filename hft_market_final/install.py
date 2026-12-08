from pathlib import Path
import shutil
p=Path('fpga/rtl/hft_bridge_top.sv')
s=p.read_text()
old='hft_local_benchmark u_local ('
assert s.count(old)==1, 'Expected original 64-lane top; already patched or wrong file'
assert 'module hft_market_wrapper' not in s
backup=p.with_name('hft_bridge_top.sv.pre_market')
if backup.exists(): raise SystemExit('Backup exists; refusing overwrite')
shutil.copy2(p,backup)
p.write_text(s.replace(old,'hft_market_wrapper u_local (',1)+'\n'+Path(__file__).with_name('market_wrapper.sv').read_text())
print('Patched:',p,'Backup:',backup)
