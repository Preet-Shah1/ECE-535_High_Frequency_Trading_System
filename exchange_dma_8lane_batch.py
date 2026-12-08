"""Bounded eight-lane DMA UDP benchmark; Windows Python 3."""
import csv
import random
import socket
import statistics
import sys
import time
from pathlib import Path

IP = '192.168.1.123'
PORT = 5005

def pct(a, p):
    s = sorted(a)
    q = (len(s)-1)*p/100
    lo = int(q)
    hi = min(lo+1,len(s)-1)
    return s[lo]*(hi-q)+s[hi]*(q-lo) if lo != hi else s[lo]

def main():
    if len(sys.argv)!=2 or not sys.argv[1].isdigit() or not 1<=int(sys.argv[1])<=1000:
        print('Usage: py -3 exchange_dma_8lane_batch.py <count 1..1000>')
        return 2
    n=int(sys.argv[1]);rng=random.Random(535);rows=[]
    with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
        sock.settimeout(3)
        for seq in range(n):
            prices = tuple(rng.randrange(0,65536) for _ in range(8))
            if seq==0: prices=(9950,10000,10125,9000,11000,10000,9999,10001)
            expected=tuple(1 if p<10000 else 2 if p>10000 else 0 for p in prices)
            request='SEQ={},PRICES={}'.format(seq,';'.join(map(str,prices)))
            t0=time.perf_counter_ns()
            sock.sendto(request.encode('ascii'),(IP,PORT))
            try: reply,peer=sock.recvfrom(1024)
            except socket.timeout:
                print('TIMEOUT at seq',seq);return 1
            rtt=(time.perf_counter_ns()-t0)/1000.0
            if peer!=(IP,PORT): print('Unexpected peer',peer);return 1
            fields=dict(part.split('=',1) for part in reply.decode('ascii').split(','))
            if 'ERROR' in fields: print('DMA ERROR at seq',seq,fields);return 1
            if int(fields['SEQ'])!=seq: print('SEQ MISMATCH',seq,fields);return 1
            actual=tuple(int(x) for x in fields['DECISIONS'].split(';'))
            if actual!=expected: print('WRONG RESULT at seq',seq,actual,expected);return 1
            proc_us=int(fields['PROC_NS'])/1000.0
            rows.append(dict(seq=seq,prices=';'.join(map(str,prices)),decisions=';'.join(map(str,actual)),proc_us=proc_us,rtt_us=rtt,correct=True))
            if n<=10 or (seq+1)%50==0: print('{}/{} PASS, PROC {:.2f} us, RTT {:.2f} us'.format(seq+1,n,proc_us,rtt))
    out=Path(__file__).with_name('benchmark_dma_8lane_{}.csv'.format(n))
    with out.open('w',newline='') as f:
        writer=csv.DictWriter(f,fieldnames=rows[0].keys());writer.writeheader();writer.writerows(rows)
    for label,vals in [('HPS+DMA us',[r['proc_us'] for r in rows]),('UDP RTT us',[r['rtt_us'] for r in rows])]:
        print('{}: mean={:.2f}, median={:.2f}, p95={:.2f}, p99={:.2f}, min={:.2f}, max={:.2f}'.format(label,statistics.mean(vals),statistics.median(vals),pct(vals,95),pct(vals,99),min(vals),max(vals)))
    print('PASS: {} requests, {} decisions; CSV {}'.format(n,n*8,out))
    return 0

if __name__=='__main__': sys.exit(main())
