#!/usr/bin/env python3
"""Comparaciones pareadas de horizonte y paso; no altera datos base."""
import csv
import json
import subprocess
import tempfile
from pathlib import Path
from experimentos import run, summary, ROOT, write_csv

def main():
    # Observation ending inside a CPU step must close exactly, without a miss.
    for h in (500_101, 550_000, 625_000):
        jobs=run('S1',duration_us=h)
        assert jobs[-1]['status']=='fuera_horizonte', (h,jobs[-1])
        assert not summary(jobs)['misses']
    # Exercise the structured viewer trace beyond the old capacity, in isolation.
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run([str(ROOT/'entornoRTOS'),'--scenario','s1','--duration-us','8000000',
                        '--out',str(Path(tmp)/'trace.txt')],
                       cwd=tmp,check=True,stdout=subprocess.DEVNULL)
        js=(Path(tmp)/'out/s1_data.js').read_text()
        data=json.loads(js.split(' = ',2)[2].rstrip().removesuffix(';'))
        assert len(data['events'])>2048
        assert data['events'][-1]['t']==8000000, data['events'][-1]
        print('PASS: traza larga completa:',len(data['events']),'eventos; final 8000000 us',flush=True)
    result=[]
    for s in ('S0','S1','S2','S3'):
        base=run(s)
        for h in (2_000_000,4_000_000,8_000_000):
            jobs=run(s,duration_us=h)
            assert jobs[:len(base)]==base
            result.append(dict(scenario=s,duration_us=h,**summary(jobs)))
    write_csv('robustez_horizonte.csv',result)
    params=('phase_us','med3_us','select_us','med1_period_us','med2_period_us')
    with (ROOT/'resultados/sensibilidad.csv').open() as f: rows=list(csv.DictReader(f))
    unique={tuple(int(r[k]) for k in params):r for r in rows if r['scenario']=='S1'}
    results=[]
    for i,key in enumerate(unique):
        for s in ('S1','S2'):
            p=dict(zip(params,key));short=run(s,**p);long=run(s,duration_us=8_000_000,**p)
            assert short==long[:len(short)]
            results.append(dict(scenario=s,**p,misses_2s=summary(short)['misses'],misses_8s=summary(long)['misses'],changed=int(bool(summary(short)['misses'])!=bool(summary(long)['misses']))))
        if i%8==0: print('sensibilidad',i+1,'/52',flush=True)
    write_csv('robustez_sensibilidad.csv',results)
    results=[]
    for phase,loads in ((499000,(79899,79900,79901)),(498999,(79900,)),(499001,(79900,))):
        for m in loads:
            for s in ('S1','S2'):
                for step in (50,10,1):
                    job=run(s,phase_us=phase,med3_us=m,step_us=step)[3]
                    results.append(dict(phase_us=phase,med3_us=m,step_us=step,**job))
    write_csv('robustez_paso.csv',results)
    print('PASS: horizontes, 104 pares de sensibilidad, 30 corridas de paso')
if __name__=='__main__':main()
