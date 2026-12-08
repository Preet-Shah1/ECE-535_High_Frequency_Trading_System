from pathlib import Path
import shutil, datetime
root=Path.cwd(); here=Path(__file__).resolve().parent
paths=[root/'fpga/rtl/trading_stream_mmio.sv',root/'fpga/hft_hps_system/synthesis/submodules/trading_stream_mmio.sv']
for f in paths:
    if not f.is_file() or 'module trading_stream_mmio' not in f.read_text(): raise SystemExit('Missing expected source: '+str(f))
b=root/('market_fast_backup_'+datetime.datetime.now().strftime('%Y%m%d_%H%M%S')); b.mkdir()
for f in paths:
    dst=b/f.relative_to(root); dst.parent.mkdir(parents=True,exist_ok=True); shutil.copy2(f,dst)
for f in paths: shutil.copy2(here/'trading_stream_mmio.sv',f)
print('Installed both original and generated source copies. Backup:',b)
print('Compile Quartus without regenerating Qsys; old streaming tests no longer apply.')
