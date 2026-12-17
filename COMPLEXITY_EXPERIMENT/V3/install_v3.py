"""Guarded experimental RTL replacement; original transport is preserved."""
import argparse
import datetime
import hashlib
from pathlib import Path
import re
import shutil
import subprocess

BASELINE = 'e34630a5ed0c3a927204e59815701b6144ece228c6cb4972bd3768e6ca56d756'
MARKER = '// V3 synthetic application core.'


def digest(path):
    # Permit the equivalent Windows CRLF and Unix LF forms.
    return hashlib.sha256(path.read_text(encoding='utf-8').encode('utf-8')).hexdigest()


def main():
    p = argparse.ArgumentParser()
    p.add_argument('root', type=Path, help='Git repository root')
    p.add_argument('--apply', action='store_true', help='Actually replace RTL; default is dry run')
    args = p.parse_args()
    root = args.root.resolve()
    here = Path(__file__).resolve().parent
    branch = subprocess.check_output(['git', '-C', str(root), 'branch', '--show-current'], text=True).strip()
    if branch != 'experiment/algorithm-complexity':
        raise SystemExit(f'STOP: expected experiment/algorithm-complexity; found {branch!r}')
    target = root / 'fpga' / 'rtl' / 'w5500_probe.sv'
    original = root / 'COMPLEXITY_EXPERIMENT' / 'V2' / 'w5500_probe_v2.sv'
    top = root / 'fpga' / 'rtl' / 'hft_bridge_top.sv'
    new = here / 'w5500_probe_v3.sv'
    for file in (target, original, top, new):
        if not file.is_file():
            raise SystemExit(f'STOP: missing {file}')
    if digest(original) != BASELINE:
        raise SystemExit('STOP: archived integration file does not match the verified baseline')
    old_text = original.read_text(encoding='utf-8')
    new_text = new.read_text(encoding='utf-8')
    if MARKER not in new_text or new_text.split(MARKER, 1)[0] != old_text.split('// V2 synthetic application core.', 1)[0]:
        raise SystemExit('STOP: V3 transport module differs from the baseline')
    if not re.search(r'\bw5500_probe\s*#\s*\(\s*\.HALF_DIV\s*\(\s*2\s*\)\s*\)', top.read_text()):
        raise SystemExit('STOP: top-level 12.5 MHz SPI parameter could not be verified')
    if digest(target) == digest(new):
        print('V3 is already installed; no changes made.')
        return
    if digest(target) != BASELINE:
        raise SystemExit('STOP: working RTL differs from verified V2 source')
    print('PASS: experimental branch, source hashes, unchanged transport, 12.5 MHz SPI')
    if not args.apply:
        print('Dry run only. Run again with --apply after the RTL test passes.')
        return
    backup = root / 'COMPLEXITY_EXPERIMENT' / 'backups' / datetime.datetime.now().strftime('%Y%m%d_%H%M%S_%f')
    backup.mkdir(parents=True)
    shutil.copy2(target, backup / 'w5500_probe.sv')
    sof = root / 'fpga' / 'output_files' / 'hft_fpga.sof'
    if sof.is_file():
        shutil.copy2(sof, backup / 'hft_fpga.sof')
    shutil.copy2(new, target)
    if digest(target) != digest(new):
        raise SystemExit('STOP: installed hash mismatch; restore the backup')
    print('Backup:', backup)
    print('Installed:', target)
    print('Only fpga/rtl/w5500_probe.sv was replaced. Compile before programming.')


if __name__ == '__main__':
    main()
