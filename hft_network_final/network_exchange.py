import argparse,csv,socket,statistics,time

def main():
    p=argparse.ArgumentParser();p.add_argument('ip');p.add_argument('--pairs',type=int,default=20);p.add_argument('--cpu-only',action='store_true');p.add_argument('--output',default='network_parallel_results.csv');a=p.parse_args()
    if not 1<=a.pairs<=1000:p.error('pairs must be 1..1000')
    rows=[];seq=0
    with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as s, open(a.output,'w',newline='') as f:
        s.connect((a.ip,5006));s.settimeout(5)
        w=csv.writer(f);w.writerow(['pair','seed','mode','rtt_ms','board_ms','cycles','buy','sell','hold','verified_pair'])
        for k in range(-1,a.pairs):
            seed=(12345+7919*(k+1))%65536;results={}
            modes=['CPU'] if a.cpu_only else (['CPU','FPGA'] if k%2==0 else ['FPGA','CPU'])
            for mode in modes:
                seq+=1;start=time.perf_counter_ns();s.send(f'SEQ={seq},MODE={mode},SEED={seed}'.encode());data=s.recv(2048);rtt=(time.perf_counter_ns()-start)/1e6
                v=data.decode().split(',')
                if len(v)!=133 or v[:3]!=[str(seq),mode,str(seed)]:raise RuntimeError('Invalid response: '+data.decode())
                ns,cycles=map(int,v[3:5]);counts=list(map(int,v[5:]));b=sum(counts[::2]);ss=sum(counts[1::2]);h=64000000-b-ss
                if any(x<0 for x in counts) or any(counts[i]+counts[i+1]>1000000 for i in range(0,128,2)) or ns<=0 or cycles!=(1000000 if mode=='FPGA' else 0):raise RuntimeError('Invalid counters/timing')
                results[mode]=(counts,rtt,ns/1e6,cycles,b,ss,h)
            verified=not a.cpu_only and results['CPU'][0]==results['FPGA'][0]
            if not a.cpu_only and not verified:raise RuntimeError('Per-lane mismatch')
            if k<0:continue
            for mode,(_,rtt,board,cycles,b,ss,h) in results.items():
                row=[k,seed,mode,rtt,board,cycles,b,ss,h,verified];w.writerow(row);rows.append(row)
            f.flush();print(f'Pair {k+1}: '+ ' | '.join(f'{m} RTT={v[1]:.3f} ms' for m,v in results.items())+(' | 128 counters MATCH' if verified else ''),flush=True)
    for mode in ('CPU','FPGA'):
        rr=[r[3] for r in rows if r[2]==mode]
        if not rr:continue
        so=sorted(rr);p99=so[min(len(so)-1,int(.99*len(so)))];mean=statistics.mean(rr)
        print(f'{mode}: mean={mean:.3f} ms median={statistics.median(rr):.3f} ms p99={p99:.3f} ms stddev={statistics.pstdev(rr):.3f} ms min={min(rr):.3f} max={max(rr):.3f} effective={64000000/(mean/1000)/1e6:.3f} M decisions/s')
    if not a.cpu_only:print('Network RTT speedup: %.3fx'%(statistics.mean(r[3] for r in rows if r[2]=='CPU')/statistics.mean(r[3] for r in rows if r[2]=='FPGA')))
if __name__=='__main__':main()
