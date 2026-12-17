"""Deterministic synthetic packet experiment on the isolated lab link."""
import argparse,csv,math,random,socket,statistics,struct,time
from pathlib import Path

def workload(n):
    # Each run overwrites all four books first; no dependency on previous run.
    directed=[(s,1,9900,10100,50,60,9950,10) for s in range(4)]
    directed += [(0,2,0,0,0,0,10125,10),(0,2,0,0,0,0,10000,10),
                 (0,2,0,0,0,0,9950,101),(0,2,0,0,0,0,9950,61),
                 (0,1,10200,9800,50,50,9950,10),(0,2,0,0,0,0,9950,10),
                 (9,1,9900,10100,50,50,9950,10),(1,3,0,0,0,0,9950,10),
                 (2,2,0,0,0,0,10125,51),(3,2,0,0,0,0,9950,0),
                 (3,2,0,0,0,0,0,10)]
    for c in directed: yield 'directed',c
    rng=random.Random(535)
    for i in range(n+100):
        s=i%4; t=1 if i%3==0 else 2
        bp=rng.randint(9700,9950); ap=rng.randint(10050,10300)
        c=(s,t,bp,ap,rng.randint(1,100),rng.randint(1,100),rng.randint(9800,10200),rng.randint(0,110))
        if i%19==0: c=(s,1,10200,9800,50,50,9950,10)
        if i%31==0: c=(9,1,9900,10100,50,50,9950,10)
        yield ('warmup' if i<100 else 'measured'),c

class Oracle:
    def __init__(self): self.books={}
    def reply(self,w):
        seq,tag,bp,ap,bq,aq,lp,q=w; s=tag&255;t=tag>>8
        if t!=1: bp,ap,bq,aq=self.books.get(s&3,(0,0,0,0))
        ok=s<4 and (t==1 or (t==2 and s in self.books)) and bp!=0 and ap>=bp and lp!=0
        if ok: self.books[s]=(bp,ap,bq,aq)
        side=1 if lp<10000 else 2 if lp>10000 else 0
        risk=1 if not ok else 2 if not 1<=q<=100 else 3 if (side==1 and q>aq) or (side==2 and q>bq) else 0
        return (seq,0x8000|s,(risk<<8)|(0 if risk else side),0 if risk else ap if side==1 else bp if side==2 else 0,0 if risk or not side else q,bp if ok else 0,ap if ok else 0,lp if ok else 0)

def summary(vals):
    return dict(n=len(vals),mean=statistics.mean(vals),median=statistics.median(vals),p99=sorted(vals)[math.ceil(.99*len(vals))-1],jitter=statistics.pstdev(vals),minimum=min(vals),maximum=max(vals),rate=1e6/statistics.mean(vals))

def main():
    p=argparse.ArgumentParser();p.add_argument('mode',choices=['arm','fpga']);p.add_argument('--samples',type=int,default=10000);p.add_argument('--bind',default='192.168.1.10');p.add_argument('--ip');p.add_argument('--output',type=Path,required=True);a=p.parse_args()
    if not 1<=a.samples<=60000: p.error('samples must be 1..60000')
    target=(a.ip or ('192.168.1.123' if a.mode=='arm' else '192.168.1.124'),5007 if a.mode=='arm' else 5008)
    oracle=Oracle();vals=[]; a.output.parent.mkdir(parents=True,exist_ok=True)
    with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock,a.output.open('w',newline='') as f:
        sock.bind((a.bind,0));sock.settimeout(2);writer=csv.writer(f);writer.writerow(['seq','phase','mode','request_hex','reply_hex','expected_hex','rtt_us','pass'])
        for seq,(phase,c) in enumerate(workload(a.samples)):
            s,t,*rest=c; words=(seq,s|(t<<8),*rest); data=struct.pack('<8H',*words); expected=struct.pack('<8H',*oracle.reply(words)); raw=b''; peer=None
            start=time.perf_counter_ns()
            try: sock.sendto(data,target);raw,peer=sock.recvfrom(128)
            except OSError as exc:
                writer.writerow([seq,phase,a.mode,data.hex(),raw.hex(),expected.hex(),'','0']);raise SystemExit(f'FAIL at {seq}: {exc}; partial CSV saved')
            elapsed=(time.perf_counter_ns()-start)/1000
            ok=raw==expected and peer==target
            writer.writerow([seq,phase,a.mode,data.hex(),raw.hex(),expected.hex(),elapsed,int(ok)])
            if not ok: raise SystemExit(f'FAIL at {seq}: source={peer}, expected={expected.hex()}, got={raw.hex()}; partial CSV saved')
            if phase=='directed': print('Directed',seq,'PASS',flush=True)
            if phase=='measured':
                vals.append(elapsed)
                if len(vals)%1000==0: print('Completed',len(vals),flush=True)
    print('PASS: all directed, warmup and measured replies matched oracle')
    for k,v in summary(vals).items(): print(k,':',v)
    print('Saved:',a.output)
if __name__=='__main__': main()
