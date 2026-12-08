import argparse,csv
from benchmark import summary
p=argparse.ArgumentParser();p.add_argument('arm');p.add_argument('fpga');p.add_argument('--samples',type=int,default=10000);args=p.parse_args()
a,b=[list(csv.DictReader(open(p,newline=''))) for p in [args.arm,args.fpga]]
if len(a)!=args.samples+115 or len(b)!=args.samples+115: raise SystemExit('FAIL: unequal or empty runs')
for i,(x,y) in enumerate(zip(a,b)):
    if x['mode']!='arm' or y['mode']!='fpga' or x['pass']!='1' or y['pass']!='1' or any(x[k]!=y[k] for k in ['seq','phase','request_hex','reply_hex','expected_hex']) or x['reply_hex']!=x['expected_hex']: raise SystemExit(f'FAIL: paired mismatch at row {i}')
for rows in [a,b]:
    if [int(r['seq']) for r in rows]!=list(range(len(rows))): raise SystemExit('FAIL: missing sequences')
    if sum(r['phase']=='directed' for r in rows)!=15 or sum(r['phase']=='warmup' for r in rows)!=100: raise SystemExit('FAIL: missing directed or warmup rows')
x,y=[summary([float(r['rtt_us']) for r in rows if r['phase']=='measured']) for rows in [a,b]]
print('PASS: identical requests and replies:',len(a));print('ARM:',x);print('FPGA:',y);print('Mean speedup:',x['mean']/y['mean']);print('Latency reduction %:',100*(1-y['mean']/x['mean']))
