#!/usr/bin/env python3
"""Render PP Final figures from audited analysis outputs and independent diagnostics.
No formal samples are modified. E4 and empty-job outputs stay separate.
"""
import argparse, csv, hashlib, json, math, statistics as st
from collections import defaultdict
from pathlib import Path
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
import numpy as np

BLUE='#3679ae'; TEAL='#198578'; GOLD='#c28a3a'; GRAY='#64748b'
DTS=('fp32','w8a8'); FAMS=('q','up','down'); MS=(1,8,128)
plt.rcParams.update({'font.family':'DejaVu Sans','font.size':11,'axes.spines.top':False,'axes.spines.right':False,'axes.titleweight':'bold','figure.facecolor':'white','axes.facecolor':'white','svg.fonttype':'none','savefig.dpi':200})

def sha(p): return hashlib.sha256(p.read_bytes()).hexdigest()
def rows(p):
    with p.open(newline='') as f: return list(csv.DictReader(f))
def js(p): return json.loads(p.read_text())
def gm(v): return math.exp(st.mean(math.log(x) for x in v))
def need(c,msg):
    if not c: raise ValueError(msg)
def err(ax,x,v,l,h,**kw):
    ax.errorbar(x,v,yerr=[[a-b for a,b in zip(v,l)],[b-a for a,b in zip(v,h)]],capsize=3,**kw)
def nums(rs,keys): return [[float(r[k]) for r in rs] for k in keys]
def fmt(s): return s.upper() if s!='w8a8' else 'W8A8'
def strategy(s): return s.replace('pool-','Pool-').replace('-p',' ').replace('direct-none-p1','Direct 1').replace('-none','')

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--analysis-dir',type=Path,required=True)
    p.add_argument('--campaign-dir',type=Path,required=True)
    p.add_argument('--e4-dir',type=Path,required=True)
    p.add_argument('--diagnostic-dir',type=Path,required=True)
    p.add_argument('--out-dir',type=Path,required=True)
    a=p.parse_args(); A=a.analysis_dir; C=a.campaign_dir; E=a.e4_dir; D=a.diagnostic_dir; O=a.out_dir
    need(not O.exists(),'Output already exists; use a new directory')
    sources={}; figures={}
    def record(path):
        sources[str(path)]=sha(path); return path
    rq1=js(record(A/'rq1/summary.json')); rq2=js(record(A/'rq2/summary.json')); rq3=js(record(A/'rq3/summary.json'))
    camp=js(record(C/'campaign.json'))
    need(camp['campaign_id']=='pp-final-v1' and rq1['campaign_id']==camp['campaign_id'],'Campaign mismatch')
    for rel,h in rq1['source_artifacts'].items():
        need(sha(C/rel)==h,'Source hash mismatch: '+rel)
    for sub in (rq2['e2'],rq2['e2a']):
        for k in ('campaign_id','source_rev','binary_sha256'):
            need(sub['identity']['values'][k]==camp[k],'RQ2 identity mismatch: '+k)
    need(rq3['campaign']['campaign_id']==camp['campaign_id'],'RQ3 campaign mismatch')
    pri=rows(record(A/'rq1/primary_contrasts.csv')); speed=rows(record(A/'rq1/speedup.csv'))
    pts=rows(record(A/'rq1/paired_points.csv')); loo=rows(record(A/'rq1/leave_one_replicate_out.csv'))
    met=rows(record(A/'rq3/metrics.csv')); num=rows(record(A/'rq3/numerical.csv'))
    need(len(pri)==6 and len(speed)==90 and len(pts)==576 and len(loo)==576 and len(num)==18,'Incomplete formal outputs')
    need(all(r['n_sessions']=='6' for r in pri+speed),'Incomplete E1 pairs')
    O.mkdir(parents=True)
    def save(name,fig,caption,category='core',folder='formal'):
        target=O/folder; target.mkdir(exist_ok=True)
        fig.tight_layout(pad=1.4)
        for ext in ('svg','png'):
            fig.savefig(target/f'{name}.{ext}',bbox_inches='tight')
        plt.close(fig)
        figures[name]={'category':category,'caption':caption,'files':[f'{folder}/{name}.svg',f'{folder}/{name}.png']}
    def ratio_axis(ax):
        ax.axhspan(.95,1.05,color=GRAY,alpha=.13); ax.axhline(1,color=GRAY,linestyle='--',linewidth=1); ax.grid(axis='y',alpha=.18)
    # RQ1 primary contrasts, all six points with formal intervals.
    fig,ax=plt.subplots(figsize=(8,4.8)); x=np.arange(3)
    for j,d in enumerate(DTS):
        rr=[next(r for r in pri if r['dtype']==d and r['contrast']==k) for k in ('Q_up','Q_down','Q_up/Q_down')]
        v,l,h=nums(rr,('gm','ci_low','ci_high')); xx=x+(.12 if j else -.12)
        err(ax,xx,v,l,h,fmt='o',color=(BLUE,TEAL)[j],label=fmt(d),markersize=7)
    ratio_axis(ax);ax.set_xticks(x,['Up: T(M)/T(N)','Down: T(M)/T(N)','Up / Down']);ax.set_ylabel('Paired ratio (geometric mean)');ax.set_title('RQ1 | Prespecified partition contrasts');ax.legend(frameon=False);ax.set_ylim(.35,1.85)
    save('rq1_01_primary_partition',fig,'E1 primary contrasts, M=8, Pool P=4; six paired replicates, 95% bootstrap intervals. For T(M)/T(N), below 1 favors M partition.')
    # Full E1 strategy grid; no invented M partition for M=1.
    keys=[(d,f,m) for d in DTS for f in FAMS for m in MS]; cols=[(part,n) for part in ('m','n') for n in (2,4,8)]
    for field,name,title,lab in [('gm','rq1_02_speedup_grid','Pool speedup vs. Direct 1T','Speedup'),('efficiency_active','rq1_03_efficiency_grid','Active-participant efficiency','Speedup / active P')]:
        grid=np.full((len(keys),6),np.nan)
        for i,(d,f,m) in enumerate(keys):
            for j,(part,n) in enumerate(cols):
                rr=[r for r in speed if (r['dtype'],r['family'],int(r['m']),r['partition'],int(r['requested_p']))==(d,f,m,part,n)]
                if rr: grid[i,j]=float(rr[0][field])
        fig,ax=plt.subplots(figsize=(8,8)); im=ax.imshow(grid,aspect='auto',cmap='Blues',vmin=0,vmax=np.nanmax(grid)); ax.set_xticks(range(6),[f'{p.upper()}-{n}T' for p,n in cols]);ax.set_yticks(range(len(keys)),[f'{fmt(d)} | {f.upper()} M={m}' for d,f,m in keys]);ax.axhline(8.5,color='black',lw=1.3)
        for i in range(len(keys)):
            for j in range(6):
                v=grid[i,j];ax.text(j,i,'—' if np.isnan(v) else f'{v:.2f}',ha='center',va='center',fontsize=9,color='white' if np.isfinite(v) and v>np.nanmax(grid)*.56 else '#172b42')
        fig.colorbar(im,ax=ax,label=lab,shrink=.85);ax.set_title('RQ1 | '+title);save(name,fig,'Exploratory E1 grid, six paired replicates. Blank cells not in design. See speedup.csv for intervals.','detail')
    # RQ2 E2 primary three ratios.
    fig,ax=plt.subplots(figsize=(8,4.8)); primary=[r for r in rq2['e2']['contrasts'] if r['primary']]; comps=['T_spawn/T_pool','T_direct/T_pool','T_direct/T_spawn'];need(len(primary)==6,'E2 primary count')
    for j,d in enumerate(DTS):
        rr=[next(r for r in primary if r['dtype']==d and r['comparison']==k) for k in comps];v=[r['geometric_mean_ratio'] for r in rr];l=[r['summary']['interval']['lower'] for r in rr];h=[r['summary']['interval']['upper'] for r in rr];err(ax,np.arange(3)+(.12 if j else -.12),v,l,h,fmt='o',color=(BLUE,TEAL)[j],label=fmt(d),markersize=7)
    ratio_axis(ax);ax.set_xticks(range(3),['Spawn / Pool','Direct / Pool','Direct / Spawn']);ax.set_ylabel('Paired latency ratio');ax.set_title('RQ2 | Prespecified single-operator contrasts');ax.legend(frameon=False);save('rq2_01_primary_e2',fig,'Q M=1, N partition, P=4 (Direct 1T); six paired replicates. Only equal-P Spawn/Pool isolates lifecycle overhead.')
    for comp,name in [('L_spawn/L_pool','spawn_pool'),('L_direct/L_pool','direct_pool')]:
        fig,ax=plt.subplots(figsize=(7.8,4.7));xx=np.arange(3)
        for j,d in enumerate(DTS):
            rr=[next(r for r in rq2['e2a']['contrasts'] if r['comparison']==comp and r['dtype']==d and r['r']==R) for R in (1,16,256)];v=[r['geometric_mean_ratio'] for r in rr];l=[r['summary']['interval']['lower'] for r in rr];h=[r['summary']['interval']['upper'] for r in rr];err(ax,xx,v,l,h,fmt='o-',color=(BLUE,TEAL)[j],label=fmt(d),markersize=6)
        ratio_axis(ax);ax.set_xticks(xx,['1','16','256']);ax.set_xlabel('Measured sequence length R (categorical)');ax.set_ylabel('Paired latency ratio');ax.set_title('RQ2 | '+('Spawn / Pool' if name=='spawn_pool' else 'Direct / Pool'));ax.legend(frameon=False);save('rq2_02_'+name,fig,'E2a measured R only; six sequence blocks, 95% bootstrap interval. No interpolated crossover.')
    fig,ax=plt.subplots(figsize=(7,5));match=rq2['e2a']['counterpart_matches'];need(len(match)==108 and all(r['status']=='paired' for r in match),'Incomplete counterpart matches')
    for j,d in enumerate(DTS):
        rr=[r for r in match if r['dtype']==d];ax.scatter([r['l_hat_ns']/1e6 for r in rr],[r['measured_l_ns']/1e6 for r in rr],s=25,alpha=.65,label=fmt(d),color=(BLUE,TEAL)[j])
    vv=[r[k]/1e6 for r in match for k in ('l_hat_ns','measured_l_ns')];ax.plot([min(vv),max(vv)],[min(vv),max(vv)],'--',color=GRAY);ax.set(xscale='log',yscale='log',xlabel='Estimated S + R t + F (ms)',ylabel='Measured sequence total (ms)',title='RQ2 | Descriptive counterpart model');ax.legend(frameon=False);save('rq2_03_counterpart',fig,'108 paired-by-replicate counterpart estimates; descriptive only, different processes. No interval.','detail')
    # RQ3 pre-specified M8/P4 absolute benefits and residuals.
    def metric(m,d,s,k,c):
        z=[r for r in met if (int(r['m']),r['dtype'],r['strategy'],r['metric'],r['cohort'])==(m,d,s,k,c)]
        need(len(z)==1 and z[0]['status']=='ok','Metric missing: '+str((m,d,s,k,c)));return z[0]
    labels=[(d,s) for d in DTS for s in ('pool-m-p4','pool-n-p4')];x=np.arange(4)
    for metrics,coh,scale,name,title,ylabel in [(('bc_ns','bo_ns'),('contrasts','contrasts'),1e6,'rq3_01_primary_benefit','Absolute parallelism benefit','Mean benefit (ms)'),(('d_minus_d1_ns','residual_ns'),('contrasts','complete_fit_metrics'),1e3,'rq3_02_primary_residual','Scope difference and model residual','Mean difference (µs)')]:
        fig,ax=plt.subplots(figsize=(8.3,4.8))
        for j,(k,c) in enumerate(zip(metrics,coh)):
            rr=[metric(8,d,s,k,c) for d,s in labels];v,l,h=nums(rr,('estimate','lower','upper'));v,l,h=([y/scale for y in z] for z in (v,l,h));err(ax,x+(.13 if j else -.13),v,l,h,fmt='o',color=(BLUE,GOLD)[j],label=({'bc_ns':'Compute benefit B_C','bo_ns':'Operator benefit B_O','d_minus_d1_ns':'D_p - D_1','residual_ns':'Constrained residual'}[k]),markersize=7)
        ax.axhline(0,color=GRAY,ls='--');ax.set_xticks(x,[f'{fmt(d)} {"M" if "-m-" in s else "N"}-4T' for d,s in labels]);ax.set_ylabel(ylabel);ax.set_title('RQ3 | '+title);ax.legend(frameon=False);ax.grid(axis='y',alpha=.18);save(name,fig,'Prespecified Q M=8 P=4 contrasts, six sessions; signed arithmetic means and session bootstrap intervals. Scope differences are not pure quantization cost.')
    fig,ax=plt.subplots(figsize=(10,5.2)); pairs=[(int(r['m']),r['strategy']) for r in met if r['metric']=='operator_fp32_over_w8a8']; x=np.arange(len(pairs));need(len(pairs)==13,'Cross-dtype coverage')
    for j,k in enumerate(('compute_fp32_over_w8a8_diagnostic','operator_fp32_over_w8a8')):
        rr=[metric(m,'fp32/w8a8',s,k,'cross_dtype') for m,s in pairs];v,l,h=nums(rr,('estimate','lower','upper'));err(ax,x+(.13 if j else -.13),v,l,h,fmt='o',color=(BLUE,GOLD)[j],label=('Compute (diagnostic)' if j==0 else 'Operator'),markersize=5)
    ratio_axis(ax);ax.set_xticks(x,[f'M{m} {strategy(s)}' for m,s in pairs],rotation=55,ha='right');ax.set_ylabel('FP32 / W8A8 latency ratio');ax.set_title('RQ3 | Cross-dtype acceleration across scopes');ax.legend(frameon=False);save('rq3_03_cross_dtype',fig,'Cross-dtype comparisons, not same-dtype parallel speedup. Six paired replicates; compute comparison diagnostic.','detail')
    fig,ax=plt.subplots(figsize=(6.7,4.5));
    for i,m in enumerate(MS):
        vv=[100*float(r['relative_l2']) for r in num if int(r['m'])==m];need(len(vv)==6,'Numerical coverage');ax.scatter([i+(j-2.5)*.035 for j in range(6)],vv,color=BLUE,alpha=.7);ax.plot([i-.2,i+.2],[st.mean(vv)]*2,color=GOLD,lw=3)
    ax.set_xticks(range(3),[f'M={m}' for m in MS]);ax.set_ylabel('Relative L2 error (%)');ax.set_title('RQ3 | Synthetic numerical replay');ax.grid(axis='y',alpha=.18);save('rq3_04_numerical',fig,'18 validated input sessions; dots are sessions, orange line is arithmetic mean. Not model quality.')
    # Runtime-empty independent diagnostic, no subtraction.
    diag=js(record(D/'manifest.json'));need(diag['status']=='complete','Diagnostic incomplete'); need(diag['source_rev']==camp['source_rev'],'Diagnostic source mismatch')
    for rel,h in diag['files'].items(): need(sha(D/rel)==h,'Diagnostic hash mismatch: '+rel)
    dd=defaultdict(list)
    for f in sorted(D.glob('r*.csv')):
        for r in rows(record(f)):
            if r['sample_kind']=='timed':
                need(r['status']=='valid','Invalid diagnostic timing');dd[r['executor'],int(r['threads']),int(r['replicate'])].append(int(r['elapsed_ns']))
    need(len(dd)==42 and all(len(v)==10 for v in dd.values()),'Diagnostic coverage')
    fig,ax=plt.subplots(figsize=(7.5,4.8));x=np.arange(3)
    for j,e in enumerate(('spawn','pool')):
        vv=[[st.median(dd[e,n,r])/1000 for r in range(1,7)] for n in (2,4,8)];v=[gm(z) for z in vv];err(ax,x+(.10 if j else -.10),v,[min(z) for z in vv],[max(z) for z in vv],fmt='o-',color=(BLUE,TEAL)[j],label=e.title(),markersize=6)
    direct=gm([st.median(dd['direct',1,r])/1000 for r in range(1,7)]);ax.set_xticks(x,['2','4','8']);ax.set_xlabel('Participants');ax.set_ylabel('Empty-job run (µs)');ax.set_title('Diagnostic | Executor overhead');ax.legend(frameon=False);ax.text(.02,.97,f'Direct 1T: {direct*1000:.1f} ns (timer-sensitive)',transform=ax.transAxes,va='top',fontsize=10);ax.grid(axis='y',alpha=.18);save('rq2_04_runtime_empty',fig,'Independent diagnostic, GM of six process medians; whiskers min/max medians, not confidence intervals. Do not subtract from formal latency.')
    # E4 actual and synthetic tensors; three timing repeats on fixed tensors.
    er=defaultdict(list); timings=defaultdict(list)
    for f in sorted(E.glob('*-error.csv')):
        for r in rows(record(f)): er[r['dataset'],r['family'],int(r['m'])].append(float(r['relative_l2']))
    for f in sorted(E.glob('*-raw.csv')):
        for r in rows(record(f)):
            if r['sample_kind']=='timed':
                need(r['status']=='valid','Invalid E4 timed row'); dataset=r['campaign_id'].removeprefix('e4-');timings[dataset,r['family'],int(r['m']),r['dtype'],r['executor'],int(r['requested_p']),r['replicate_id']].append(int(r['elapsed_ns']))
    need(len(er)==18 and all(len(v)==3 for v in er.values()),'E4 error coverage');need(len(timings)==324 and all(len(v)==10 for v in timings.values()),'E4 timing coverage')
    # repeated identical error values are not independent observations.
    need(all(max(v)-min(v)<1e-12 for v in er.values()),'Unexpected changing fixed-tensor errors')
    fig,ax=plt.subplots(figsize=(9,4.8));keys=[(f,m) for f in FAMS for m in MS];x=np.arange(9)
    for j,d in enumerate(('synthetic','real')): ax.bar(x+(-.19 if j==0 else .19),[100*er[d,f,m][0] for f,m in keys],.37,color=(GRAY,BLUE)[j],label=d.title())
    ax.set_xticks(x,[f'{f.upper()}\nM={m}' for f,m in keys]);ax.set_ylabel('Relative L2 error (%)');ax.set_title('E4 | Fixed real vs. synthetic tensor error');ax.legend(frameon=False);ax.grid(axis='y',alpha=.18);save('e4_01_error',fig,'Single fixed tensor set per shape and dataset, three timing repeats do not create numerical independence. Layer-level error, not LLM accuracy.',folder='e4')
    fig,ax=plt.subplots(figsize=(7.4,5));
    for d,mark,col in [('real','o',BLUE),('synthetic','s',GRAY)]:
        for f in FAMS:
            ratio=gm([st.median(timings[d,f,128,'fp32','pool',8,r])/st.median(timings[d,f,128,'w8a8','pool',8,r]) for r in ('r1','r2','r3')]);v=100*er[d,f,128][0];ax.scatter(v,ratio,marker=mark,color=col,s=65,label=d.title() if f=='q' else None);ax.annotate(f.upper(),(v,ratio),xytext=(7,(-9 if f=='down' else 5)),textcoords='offset points')
    ax.axhline(1,color=GRAY,ls='--');ax.set(xlabel='Relative L2 error (%)',ylabel='FP32 / W8A8 operator latency',title='E4 | Fixed-tensor precision / latency trade-off');ax.legend(frameon=False);ax.grid(alpha=.18);save('e4_02_tradeoff',fig,'M=128, Pool-M 8T; ratio GM over three timing repetitions; one fixed error value per tensor set.',folder='e4')
    # Same E4 candidate strategies in both datasets; best by GM, not per-repeat minima.
    fig,ax=plt.subplots(figsize=(9.5,7)); keys=[(d,f,m) for d in DTS for f in FAMS for m in MS];x=np.arange(len(keys))
    for j,data in enumerate(('synthetic','real')):
        best=[]
        for d,f,m in keys:
            ratios=[1.0]+[gm([st.median(timings[data,f,m,d,'direct',1,r])/st.median(timings[data,f,m,d,'pool',n,r]) for r in ('r1','r2','r3')]) for n in (4,8)]
            best.append(max(ratios))
        ax.barh(x+(-.18 if j==0 else .18),best,.34,color=(GRAY,BLUE)[j],label=data.title())
    ax.set_yticks(x,[f'{fmt(d)} | {f.upper()} M={m}' for d,f,m in keys]);ax.invert_yaxis();ax.axvline(1,color=GRAY,ls='--');ax.set_xlabel('Direct / best tested strategy latency');ax.set_title('E4 | Best tested strategy speedup');ax.legend(frameon=False);ax.grid(axis='x',alpha=.18);save('e4_03_best_speedup',fig,'Descriptive GM of three paired timing repeats; select best GM among Direct 1T, Pool 4T, Pool 8T, separately by dataset. Fixed tensors, not independent input samples.','detail',folder='e4')
    # Quality: paired ratios' sensitivity, not absolute latency noise.
    orig={r['comparison']:float(r['gm']) for r in pri+speed};dev=defaultdict(list)
    for r in loo: dev[r['comparison']].append(abs(float(r['gm'])/orig[r['comparison']]-1)*100)
    fig,ax=plt.subplots(figsize=(7.5,4.4));vals=sorted(max(v) for v in dev.values());ax.plot(np.arange(1,len(vals)+1),vals,color=BLUE,lw=2);ax.set(xlabel='Contrast rank',ylabel='Max absolute GM change (%)',title='Quality | Leave-one-replicate-out sensitivity');ax.grid(alpha=.18);save('quality_01_rq1_loro',fig,'RQ1 96 contrasts; largest deviation from full six-replicate GM when one replicate is omitted. No data deleted.','appendix')
    manifest={'schema_version':'pp_final_figures_v1','campaign_id':camp['campaign_id'],'source_rev':camp['source_rev'],'plot_script_sha256':sha(Path(__file__)),'matplotlib':matplotlib.__version__,'numpy':np.__version__,'inputs':sources,'figures':figures,'output_hashes':{str(f.relative_to(O)):sha(f) for f in sorted(O.rglob('*')) if f.is_file()},'limitations':'Formal intervals descriptive; cross-day robustness not evaluated. E4 and runtime-empty are independent supplemental diagnostics.'}
    (O/'PROVENANCE.json').write_text(json.dumps(manifest,indent=2)+'\n');(O/'FIGURE_INDEX.md').write_text('# Figure index\n\n'+'\n'.join(f"- **{n}** ({v['category']}): {v['caption']}" for n,v in figures.items())+'\n');print(f'FIGURES COMPLETE: {len(figures)} figures (SVG + PNG)')
if __name__=='__main__': main()
