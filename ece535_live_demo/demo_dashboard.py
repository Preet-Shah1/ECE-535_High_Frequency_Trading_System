#!/usr/bin/env python3
"""Local browser UI for the existing ECE535 isolated synthetic benchmark."""
import argparse, csv, json, math, os, statistics, subprocess, sys, threading, time, webbrowser
from pathlib import Path
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse

HERE = Path(__file__).resolve().parent
P = argparse.ArgumentParser()
P.add_argument('--root', type=Path, default=HERE.parent)
P.add_argument('--port', type=int, default=8765)
P.add_argument('--bind', default='192.168.1.10', help='Laptop lab Ethernet IPv4 address')
P.add_argument('--arm-ip', default='192.168.1.123')
P.add_argument('--fpga-ip', default='192.168.1.124')
P.add_argument('--no-browser', action='store_true')
A = P.parse_args()
ROOT = A.root.resolve(); TOOLS = ROOT/'w5500_market_integration'
if not (TOOLS/'benchmark.py').is_file() or not (TOOLS/'compare.py').is_file():
    P.error('Cannot find w5500_market_integration/benchmark.py and compare.py. Use --root with your project directory.')
OUT = ROOT/'DEMO_RESULTS'/time.strftime('%Y%m%d_%H%M%S'); OUT.mkdir(parents=True, exist_ok=True)
LOCK = threading.Lock(); jobs = {}; active = None
FIELDS = ['seq','phase','mode','request_hex','reply_hex','expected_hex','rtt_us','pass']

def read_rows(path):
    try:
        raw=path.read_bytes()
        # A running benchmark may still be writing its last line.
        if not raw.endswith(b'\n'): raw=raw.rsplit(b'\n',1)[0] if b'\n' in raw else b''
        return [r for r in csv.DictReader(raw.decode('utf-8-sig').splitlines()) if all(r.get(k) is not None for k in FIELDS)]
    except (OSError,UnicodeError,csv.Error): return []

def stats(rows):
    vals=[float(r['rtt_us']) for r in rows if r['phase']=='measured' and r['pass']=='1' and r['rtt_us']]
    if not vals: return None
    s=sorted(vals); n=len(s); mean=statistics.mean(s)
    step=max(1,math.ceil(n/450))
    return dict(n=n,mean=mean,median=statistics.median(s),p99=s[math.ceil(.99*n)-1],jitter=statistics.pstdev(s),minimum=s[0],maximum=s[-1],rate=1e6/mean if mean else 0,
                trace=[[i+1,round(vals[i],2)] for i in range(0,n,step)],
                cdf=[[s[round(i*(n-1)/100)],round((round(i*(n-1)/100)+1)*100/n,4)] for i in range(101)])

def detail(rows):
    if not rows: return None
    r=rows[-1]
    return {k:r[k] for k in FIELDS}

def optimization():
    stages=[]
    for name,file in [('ARM echo','arm_echo_10000.csv'),('FPGA · 5 MHz','w5500_echo_10000.csv'),('FPGA · 12.5 MHz','w5500_12p5mhz_10000.csv'),('FPGA · 25 MHz','w5500_25mhz_10000.csv')]:
        try:
            with (ROOT/'FINAL_RESULTS'/file).open(newline='') as f:
                vals=[float(r['rtt_us']) for r in csv.DictReader(f)]
            if len(vals)==10000 and all(math.isfinite(x) and x>0 for x in vals):
                stages.append({'name':name,'mean':statistics.mean(vals),'n':len(vals)})
        except (OSError,ValueError,KeyError,csv.Error):pass
    return stages

OPTIMIZATION=optimization()

def snapshot(view):
    with LOCK: copy={k:dict(v) for k,v in jobs.items()}; running=active
    result={}; raw={}
    for mode in ('arm','fpga'):
        if view=='saved':
            file=ROOT/'FINAL_RESULTS'/('arm_market_final_10000.csv' if mode=='arm' else 'fpga_market_w5500_10000.csv')
            job={'path':file,'samples':10000,'status':'saved' if file.exists() else 'missing','log':[]}
        else: job=copy.get(mode,{'path':OUT/(mode+'.csv'),'samples':0,'status':'ready','log':[]})
        rows=read_rows(job['path']) if job['status']!='ready' else []; raw[mode]=rows
        good=sum(r['pass']=='1' and r['reply_hex']==r['expected_hex'] for r in rows)
        measured=sum(r['phase']=='measured' for r in rows)
        complete=(len(rows)==job['samples']+115 and good==len(rows) and measured==job['samples'] and job['samples']>0 and [r['seq'] for r in rows]==[str(i) for i in range(len(rows))] and all(r['mode']==mode for r in rows) and sum(r['phase']=='directed' for r in rows)==15 and sum(r['phase']=='warmup' for r in rows)==100)
        result[mode]={**{k:v for k,v in job.items() if k!='path'},'path':str(job['path']),'count':len(rows),'good':good,'measured':measured,'complete':complete,'stats':stats(rows),'last':detail(rows)}
    both=all(result[m]['complete'] and result[m]['status'] in ('passed','saved') for m in result)
    matched=both and len(raw['arm'])==len(raw['fpga']) and all(all(x[k]==y[k] for k in ('seq','phase','request_hex','reply_hex','expected_hex')) for x,y in zip(raw['arm'],raw['fpga']))
    return {'view':view,'active':running,'runs':result,'matched':matched,'paired_count':len(raw['arm']) if matched else 0,'output':str(OUT),'optimization':OPTIMIZATION}

def start(mode,n):
    global active
    with LOCK:
        if active: raise ValueError('A benchmark is already running.')
        path=OUT/(mode+'.csv'); path.unlink(missing_ok=True)
        jobs[mode]={'path':path,'samples':n,'status':'running','log':[]}; active=mode
    def worker():
        global active
        cmd=[sys.executable,'-u',str(TOOLS/'benchmark.py'),mode,'--samples',str(n),'--bind',A.bind,'--ip',A.arm_ip if mode=='arm' else A.fpga_ip,'--output',str(path)]
        try:
            with subprocess.Popen(cmd,cwd=ROOT,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,encoding='utf-8',errors='replace') as proc:
                for line in proc.stdout:
                    with LOCK: jobs[mode]['log']=(jobs[mode]['log']+[line.rstrip()])[-25:]
                rc=proc.wait()
            with LOCK: jobs[mode]['status']='passed' if rc==0 else 'failed'
        except Exception as exc:
            with LOCK: jobs[mode]['status']='failed';jobs[mode]['log'].append(str(exc))
        finally:
            with LOCK: active=None
    threading.Thread(target=worker,daemon=True).start()

class Handler(BaseHTTPRequestHandler):
    def log_message(self,*args): pass
    def send(self,code,body,kind='application/json; charset=utf-8'):
        data=body if isinstance(body,bytes) else json.dumps(body).encode();self.send_response(code);self.send_header('Content-Type',kind);self.send_header('Content-Length',str(len(data)));self.send_header('Cache-Control','no-store');self.end_headers();self.wfile.write(data)
    def do_GET(self):
        try:
            u=urlparse(self.path)
            if u.path=='/': self.send(200,(HERE/'dashboard.html').read_bytes(),'text/html; charset=utf-8')
            elif u.path=='/api/live': self.send(200,snapshot('live'))
            elif u.path=='/api/saved': self.send(200,snapshot('saved'))
            else:self.send(404,{'error':'Not found'})
        except Exception as exc:self.send(500,{'error':str(exc)})
    def do_POST(self):
        try:
            if self.path!='/api/run':return self.send(404,{'error':'Not found'})
            if self.headers.get('Origin') not in (None,f'http://127.0.0.1:{A.port}'):return self.send(403,{'error':'Invalid origin'})
            if self.headers.get('Content-Type','').split(';')[0]!='application/json':return self.send(415,{'error':'JSON required'})
            size=int(self.headers.get('Content-Length','0'))
            if not 0<size<=1024:raise ValueError('Invalid request size')
            x=json.loads(self.rfile.read(size)); mode=x['mode']; n=int(x['samples'])
            if mode not in ('arm','fpga') or n not in (100,1000,10000):raise ValueError('Invalid benchmark selection')
            start(mode,n);self.send(200,{'ok':True})
        except Exception as exc:self.send(400,{'error':str(exc)})

if __name__=='__main__':
    server=ThreadingHTTPServer(('127.0.0.1',A.port),Handler)
    url=f'http://127.0.0.1:{A.port}'
    print(f'ECE535 visual demo | {url}\nCSV output: {OUT}\nKeep this window open. Ctrl+C to stop. No FPGA changes.',flush=True)
    if not A.no_browser: threading.Timer(.4,lambda:webbrowser.open(url)).start()
    try: server.serve_forever()
    except KeyboardInterrupt:pass
    finally:server.server_close()
