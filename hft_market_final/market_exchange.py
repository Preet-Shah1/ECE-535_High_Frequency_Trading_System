import argparse,csv,random,socket,struct,time,statistics,math
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('ip');p.add_argument('--samples',type=int,default=1000);p.add_argument('--arm-only',action='store_true');a=p.parse_args()
if not 1<=a.samples<=60000: p.error('samples must be 1..60000')
rng=random.Random(535)
# Each tuple is symbol,type,bid,ask,bidqty,askqty,last,quantity.
cases=[(0,1,9900,10100,50,60,9950,10),(0,2,0,0,0,0,10125,10),(0,2,0,0,0,0,10000,10),(0,2,0,0,0,0,9950,101),(0,2,0,0,0,0,9950,61),(0,1,10200,9800,50,50,9950,10),(0,2,0,0,0,0,9950,10),(9,1,9900,10100,50,50,9950,10)]
expected=[(1,0,10100,10),(2,0,9900,10),(0,0,0,0),(0,2,0,0),(0,3,0,0),(0,1,0,0),(1,0,10100,10),(0,1,0,0)]
for j in range(a.samples):
    s=j%4; cases.append((s,1,9900,10100,80,80,rng.randint(9800,10200),rng.randint(1,100)))
rows=[]; modes=[('arm',5007)] if a.arm_only else [('arm',5007),('fpga',5008)]
with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
    sock.settimeout(3)
    for seq,(sym,typ,bid,ask,bq,aq,last,qty) in enumerate(cases):
        packet=struct.pack('<8H',seq,sym|(typ<<8),bid,ask,bq,aq,last,qty)
        outputs={}
        for mode,port in (modes if seq%2==0 else modes[::-1]):
            start=time.perf_counter_ns();sock.sendto(packet,(a.ip,port));raw,peer=sock.recvfrom(128);elapsed=time.perf_counter_ns()-start
            if peer!=(a.ip,port) or len(raw)!=24: raise RuntimeError('Bad response')
            v=struct.unpack('<8HQ',raw);rs,tag,ds,price,quantity,rb,ra,rl,proc=v
            if rs!=seq or tag!=(0x8000|sym): raise RuntimeError('Sequence/tag mismatch')
            side,risk=ds&255,ds>>8
            if seq<len(expected) and (side,risk,price,quantity)!=expected[seq]: raise RuntimeError('Directed check failed: '+str(v))
            outputs[mode]=v[:8]
            rows.append(dict(seq=seq,mode=mode,symbol=sym,type=typ,bid=bid,ask=ask,last=last,quantity=qty,side=side,risk=risk,order_price=price,order_qty=quantity,book_bid=rb,book_ask=ra,book_last=rl,processing_ns=proc,rtt_us=elapsed/1000))
        if not a.arm_only and outputs['arm']!=outputs['fpga']: raise RuntimeError('CPU/FPGA mismatch at '+str(seq))
        if seq<len(expected): print('Directed case',seq,'PASS',outputs)
with Path('market_packet_results.csv').open('w',newline='') as f:
    w=csv.DictWriter(f,fieldnames=rows[0].keys());w.writeheader();w.writerows(rows)
for mode,_ in modes:
    rr=[r for r in rows if r['mode']==mode and r['seq']>=len(expected)]; vals=[r['rtt_us'] for r in rr]; proc=[r['processing_ns'] for r in rr]
    print(mode,'samples',len(rr),'RTT mean us',statistics.mean(vals),'median',statistics.median(vals),'p99',sorted(vals)[math.ceil(.99*len(vals))-1],'stddev',statistics.pstdev(vals),'min',min(vals),'max',max(vals),'processing mean ns',statistics.mean(proc),'stop-and-wait packets/s',1e6/statistics.mean(vals))
print('PASS: directed cases and all available paired payload comparisons; CSV saved')
