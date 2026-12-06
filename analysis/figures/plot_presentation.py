#!/usr/bin/env python3
"""Slide-first figures for PP Final. Read only reviewed repository results.
Generate a new output directory; never change formal or diagnostic measurements.
"""
import argparse, csv, hashlib, json, math, statistics as st
from collections import defaultdict
from pathlib import Path
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.colors import Normalize
import numpy as np

NAVY='#153854'; BLUE='#347FB6'; TEAL='#138C80'; GOLD='#D58B33'; GRAY='#657786'; LIGHT='#DCE4EB'; INK='#203447'
DTS=('fp32','w8a8'); FAMS=('q','up','down'); MS=(1,8,128)
C='results/campaigns/pp-final-v1'; A=C+'/derived'; E='results/real-model-e4/full-20261205-124310'; D='results/diagnostics/runtime-empty-v1'
plt.rcParams.update({'font.family':'DejaVu Sans','font.size':17,'text.color':INK,'axes.labelcolor':INK,'axes.edgecolor':LIGHT,'axes.spines.top':False,'axes.spines.right':False,'axes.spines.left':False,'axes.spines.bottom':False,'xtick.color':INK,'ytick.color':GRAY,'axes.facecolor':'white','figure.facecolor':'white','svg.fonttype':'path','svg.hashsalt':'pp-final-presentation-v1','savefig.dpi':200,'axes.unicode_minus':False})

def sha(p): return hashlib.sha256(p.read_bytes()).hexdigest()
def gm(xs): return math.exp(st.mean(math.log(x) for x in xs))
def need(c,m):
    if not c: raise ValueError(m)
def title_dtype(d): return d.upper()
def figbase(title,subtitle,foot,panels=1):
    f, ax=plt.subplots(1,panels,figsize=(13.333,7.5),squeeze=False)
    f.subplots_adjust(left=.105,right=.945,top=.77,bottom=.19,wspace=.35)
    f.text(.055,.955,title,ha='left',va='top',fontsize=28,fontweight='bold',color=NAVY)
    f.text(.055,.875,subtitle,ha='left',va='top',fontsize=16,color=GRAY)
    f.text(.055,.065,foot,ha='left',va='top',fontsize=11.2,color=GRAY,linespacing=1.4)
    return f,ax[0]
def panel(ax,s): ax.set_title(s,fontsize=20,fontweight='bold',color=NAVY,pad=15)
def grid(ax,axis='y'): ax.grid(axis=axis,color=LIGHT,alpha=.85,linewidth=.8);ax.set_axisbelow(True);ax.tick_params(length=0)
def base(ax,y=1): ax.axhline(y,color=GRAY,ls=(0,(4,4)),lw=1.4,zorder=2)
def labels(ax,bars,fmt='{:.2f}',pad=5,fontsize=17):
    ax.bar_label(bars,labels=[fmt.format(b.get_height()) for b in bars],padding=pad,fontsize=fontsize,fontweight='bold',color=INK)
def paired(ax,groups,series,colors,fmt='{:.2f}×',ylim=None,ylabel='',legend=True,ci=None,label_size=16):
    x=np.arange(len(groups)); n=len(series); w=.72/n
    for i,(name,vs) in enumerate(series):
        off=(i-(n-1)/2)*w; b=ax.bar(x+off,vs,width=w*.88,color=colors[i],label=name,zorder=3)
        if ci is not None:
            lo,hi=ci[i];ax.errorbar(x+off,vs,yerr=[np.maximum(0,np.array(vs)-lo),np.maximum(0,np.array(hi)-vs)],fmt='none',ecolor=INK,elinewidth=1.15,capsize=3,zorder=4)
            # place above whiskers rather than on top of them
            for xx,v,h in zip(x+off,vs,hi):ax.annotate(fmt.format(v),(xx,max(v,h)),xytext=(0,5),textcoords='offset points',ha='center',fontsize=label_size,fontweight='bold',color=INK)
        else: labels(ax,b,fmt,fontsize=label_size)
    ax.set_xticks(x,groups,fontsize=16);ax.set_ylabel(ylabel,fontsize=15);grid(ax)
    if ylim: ax.set_ylim(*ylim)
    if legend: ax.legend(frameon=False,loc='upper left',ncol=min(n,3),fontsize=15)

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--repo',type=Path,default=Path('.'));p.add_argument('--out-dir',type=Path,required=True);p.add_argument('--reviewed-hashes',type=Path,default=Path(__file__).with_name('presentation_input_hashes.json'));a=p.parse_args()
    root=a.repo.resolve();out=a.out_dir.resolve();need(not out.exists(),'Output already exists; choose a new directory')
    expected=json.loads(a.reviewed_hashes.read_text());inputs={};index={}; plotted=[]
    def verified(rel):
        rel=str(rel);f=root/rel;h=sha(f);need(expected.get(rel)==h,'Missing or mismatched reviewed hash: '+rel);inputs[rel]=h;return f
    def js(rel):return json.loads(verified(rel).read_text())
    def rows(rel):
        with verified(rel).open(newline='') as f:return list(csv.DictReader(f))
    def entry(name,**kw):plotted.append(dict(figure=name,**kw))
    def save(name,f,section,priority,caption):
        folder=out/section;folder.mkdir(parents=True,exist_ok=True)
        for ext in ('png','svg'):
            target=folder/(name+'.'+ext)
            f.savefig(target,metadata={'Date':None} if ext=='svg' else None)
            if ext=='svg':
                # Normalize generator-only line-end spaces before hashing; never touch raw evidence.
                target.write_text('\n'.join(line.rstrip() for line in target.read_text(encoding='utf-8').splitlines())+'\n',encoding='utf-8')
        plt.close(f);index[name]={'section':section,'priority':priority,'caption':caption,'files':[f'{section}/{name}.png',f'{section}/{name}.svg']}
    camp=js(C+'/campaign.json');need(camp['campaign_id']=='pp-final-v1','Wrong campaign')
    s=js(A+'/rq1/summary.json');need(s['campaign_id']==camp['campaign_id'],'RQ1 campaign')
    # verify every underlying imported artifact referenced by RQ1 (no normalization)
    for rel,h in s['source_artifacts'].items(): need(sha(root/C/rel)==h,'Formal source hash mismatch '+rel)
    speed=rows(A+'/rq1/speedup.csv');pri=rows(A+'/rq1/primary_contrasts.csv');need(len(speed)==90 and len(pri)==6 and all(r['n_sessions']=='6' for r in speed+pri),'E1 coverage')
    rq2=js(A+'/rq2/summary.json');rq3=js(A+'/rq3/summary.json');met=rows(A+'/rq3/metrics.csv')
    for z in ('e2','e2a'):
        for k in ('campaign_id','source_rev','binary_sha256'):need(rq2[z]['identity']['values'][k]==camp[k],'RQ2 identity mismatch')
    need(rq3['campaign']['campaign_id']==camp['campaign_id'],'RQ3 campaign')
    out.mkdir(parents=True)
    best={}
    for d in DTS:
        for m in MS:
            for f in FAMS:
                r=max([r for r in speed if (r['dtype'],r['family'],int(r['m']))==(d,f,m)],key=lambda r:float(r['gm']))
                v=float(r['gm']);best[d,m,f]=(v,r)
    # 01 — heatmap: compact best tested strategy (include Direct if it wins).
    name='RQ1_01_Best_Speedup_and_Strategy_Heatmap'
    f,axs=figbase('Larger workloads benefit most from parallelism','Best tested operator strategy vs. Direct 1T — speedup and partition', 'Six paired sessions; geometric mean. Best by point estimate among Direct and tested Pool strategies.\n* Best Pool result does not clear the 5% interval criterion; selection is descriptive.',2)
    for ax,d in zip(axs,DTS):
        mat=np.array([[max(1,best[d,m,k][0]) for k in FAMS] for m in MS]);ax.imshow(mat,cmap='Blues',norm=Normalize(0,8),aspect='auto');panel(ax,title_dtype(d));ax.set_xticks(range(3),['Q','Up','Down'],fontsize=19);ax.set_yticks(range(3),[f'M = {m}' for m in MS],fontsize=18);ax.tick_params(length=0)
        for i,m in enumerate(MS):
            for j,k in enumerate(FAMS):
                v,r=best[d,m,k]; strategy='Direct 1T' if v<1 else f"{r['partition'].upper()}-{r['requested_p']}T";v=max(v,1);star='*' if v>1 and r['classification']!='gain' else '';col='white' if v>=4.5 else NAVY
                ax.text(j,i-.10,f'{v:.2f}×{star}',ha='center',va='center',fontsize=26,fontweight='bold',color=col);ax.text(j,i+.22,strategy,ha='center',va='center',fontsize=16,color=col)
                entry(name,dtype=d,m=m,family=k,value=v,unit='speedup',strategy=strategy,ci_low=r['ci_low'] if strategy!='Direct 1T' else 1,ci_high=r['ci_high'] if strategy!='Direct 1T' else 1,classification=r['classification'] if strategy!='Direct 1T' else 'baseline')
        ax.set_xticks(np.arange(-.5,3,1),minor=True);ax.set_yticks(np.arange(-.5,3,1),minor=True);ax.grid(which='minor',color='white',lw=4);ax.tick_params(which='minor',length=0)
    save(name,f,'formal','main','Compact best-strategy overview; no inference that winners differ significantly.')
    # 02 — alternative grouped bars for the same data, large numeric labels.
    name='RQ1_02_Best_Speedup_by_Workload_Bars';f,axs=figbase('Batch size changes the payoff of parallelism','Best tested speedup relative to Direct 1T, by projection and batch size','Six paired sessions; geometric mean. Dashed line = Direct 1T. Best by point estimate; see RQ1_01 for strategies\nand the unresolved small-workload result. Rounded to one decimal for readability.',2)
    for ax,d in zip(axs,DTS):
        panel(ax,title_dtype(d));series=[(f'M={m}',[max(1,best[d,m,k][0]) for k in FAMS]) for m in MS];paired(ax,['Q','Up','Down'],series,['#B5CADB',BLUE,NAVY],fmt='{:.1f}',ylim=(0,8.9),ylabel='Speedup (×)',legend=False,label_size=15);base(ax)
        ax.legend(frameon=False,loc='upper left',ncol=3,fontsize=13)
        for m in MS:
            for k in FAMS:entry(name,dtype=d,m=m,family=k,value=max(1,best[d,m,k][0]),unit='speedup')
    save(name,f,'formal','alternative','Same best-strategy point estimates as RQ1_01, grouped by workload.')
    # 03 — prespecified partition contrast, original T_M/T_N direction.
    name='RQ1_03_M_vs_N_Partition_Primary_Contrast';f,axs=figbase('Partition choice depends on matrix geometry','Prespecified E1 contrast — Pool 4T, M=8; lower T(M)/T(N) favors M partition','Six paired sessions; geometric means and 95% session-bootstrap intervals. Up/Down ratio-of-ratios is paired by replicate.\nMatrix access patterns are plausible mechanisms, not measured cache-counter evidence.')
    ax=axs[0];series=[];ci=[]
    for d in DTS:
        rr=[next(r for r in pri if r['dtype']==d and r['contrast']==k) for k in ('Q_up','Q_down')];series.append((title_dtype(d),[float(r['gm']) for r in rr]));ci.append(([float(r['ci_low']) for r in rr],[float(r['ci_high']) for r in rr]));
        for r in rr:entry(name,dtype=d,family=r['contrast'],value=r['gm'],unit='T(M)/T(N)',ci_low=r['ci_low'],ci_high=r['ci_high'])
    paired(ax,['Up projection','Down projection'],series,[BLUE,TEAL],fmt='{:.2f}',ylim=(0,1.25),ylabel='Latency ratio: T(M) / T(N)',ci=ci);base(ax)
    rr=[next(r for r in pri if r['dtype']==d and r['contrast']=='Q_up/Q_down') for d in DTS]
    f.text(.60,.805,f"Up / Down ratio:  FP32 {float(rr[0]['gm']):.2f}×  |  W8A8 {float(rr[1]['gm']):.2f}×",fontsize=15,fontweight='bold',color=NAVY)
    for r in rr:entry(name,dtype=r['dtype'],family=r['contrast'],value=r['gm'],unit='ratio of ratios',ci_low=r['ci_low'],ci_high=r['ci_high'])
    save(name,f,'formal','main','All prespecified RQ1 primary contrasts; original ratio direction retained.')
    # 04 — sequence amortization, both baselines retained.
    name='RQ2_01_Sequence_Amortization_Spawn_and_Direct_vs_Pool';f,axs=figbase('Reusing threads pays off over longer sequences','Measured sequence totals — Q-like M=1, Pool/Spawn 4T, Direct 1T','Six paired sequence blocks; geometric means and 95% session-bootstrap intervals. Above 1× favors Pool.\nOnly measured R values are shown; no interpolation or crossover estimate.',2)
    for ax,comp,ttl in zip(axs,['L_spawn/L_pool','L_direct/L_pool'],['Spawn / Pool','Direct / Pool']):
        panel(ax,ttl);series=[];ci=[]
        for d in DTS:
            rr=[next(r for r in rq2['e2a']['contrasts'] if (r['dtype'],r['comparison'],r['r'])==(d,comp,R)) for R in (1,16,256)];series.append((title_dtype(d),[r['geometric_mean_ratio'] for r in rr]));ci.append(([r['summary']['interval']['lower'] for r in rr],[r['summary']['interval']['upper'] for r in rr]));
            for r in rr:entry(name,dtype=d,comparison=comp,R=r['r'],value=r['geometric_mean_ratio'],unit='latency ratio',ci_low=r['summary']['interval']['lower'],ci_high=r['summary']['interval']['upper'])
        paired(ax,['R=1','R=16','R=256'],series,[BLUE,TEAL],fmt='{:.2f}',label_size=15,ylim=(0,2.8),ylabel='Latency ratio' if comp.startswith('L_spawn') else '',ci=ci,legend=False);base(ax);ax.legend(frameon=False,loc='upper left',ncol=2,fontsize=14)
    save(name,f,'formal','main','Both E2a primary contrasts across all measured sequence lengths.')
    # 05 — empty job, separately identified as diagnostic.
    name='RQ2_02_Thread_Management_Overhead_Bars';diag=js(D+'/manifest.json');need(diag['status']=='complete' and diag['source_rev']==camp['source_rev'],'Diagnostic identity');dd=defaultdict(list)
    for rel,h in diag['files'].items():need(sha(root/D/rel)==h,'Diagnostic artifact hash '+rel)
    for n in range(1,7):
        for r in rows(f'{D}/r{n}.csv'):
            if r['sample_kind']=='timed':need(r['status']=='valid','Invalid diagnostic row');dd[r['executor'],int(r['threads']),int(r['replicate'])].append(int(r['elapsed_ns']))
    need(len(dd)==42 and all(len(v)==10 for v in dd.values()),'Diagnostic coverage')
    f,axs=figbase('Persistent pools reduce thread-management overhead','Empty-job dispatch, synchronization and per-run thread lifecycle — WSL2 diagnostic','Separate post-campaign diagnostic; six process medians, geometric mean (no confidence interval shown).\nPool start/stop excluded. Not a subtractable correction to formal operator latency.')
    ax=axs[0];series=[];rates={}
    for ex in ('spawn','pool'):
        vals=[]
        for n in (2,4,8):
            vs=[st.median(dd[ex,n,r])/1000 for r in range(1,7)];v=gm(vs);vals.append(v);rates[ex,n]=v;entry(name,executor=ex,threads=n,value=v,unit='us',min_session_median=min(vs),max_session_median=max(vs))
        series.append((ex.title(),vals))
    paired(ax,['2 threads','4 threads','8 threads'],series,[BLUE,TEAL],fmt='{:,.0f}',ylim=(0,2380),ylabel='Empty-job latency (µs)',legend=False)
    ax.legend(frameon=False,loc='upper center',bbox_to_anchor=(.5,1.10),ncol=2,fontsize=15)
    for i,n in enumerate((2,4,8)):
        v=rates['spawn',n]/rates['pool',n];ax.text(i,2260,f'{v:.2f}× Spawn/Pool',ha='center',fontsize=16,fontweight='bold',color=TEAL);entry(name,threads=n,value=v,unit='Spawn/Pool ratio')
    save(name,f,'formal','support','Independent diagnostic; lower latency is better. Direct omitted from chart because its near-timer-scale measurement is not comparable on a linear scale.')
    # 06 — RQ3 pre-specified absolute benefits; keep signed quantities and intervals.
    def metric(m,d,s,k,c):
        rr=[r for r in met if (int(r['m']),r['dtype'],r['strategy'],r['metric'],r['cohort'])==(m,d,s,k,c)];need(len(rr)==1 and rr[0]['status']=='ok' and rr[0]['n_sessions']=='6','Metric coverage');return rr[0]
    name='RQ3_01_Parallel_Benefit_Compute_vs_Operator';f,axs=figbase('Parallelism gains survive the full operator','Prespecified RQ3 — Q projection, M=8, Pool 4T; time saved relative to Direct 1T','Six paired sessions; signed arithmetic means and 95% session-bootstrap intervals. Positive = time saved.\nCompute and full-operator benefits are within-dtype comparisons, not FP32/W8A8 speedup.',2)
    for ax,d in zip(axs,DTS):
        panel(ax,title_dtype(d));series=[];ci=[]
        for k,l in [('bc_ns','Compute'),('bo_ns','Operator')]:
            rr=[metric(8,d,s,k,'contrasts') for s in ('pool-m-p4','pool-n-p4')];series.append((l,[float(r['estimate'])/1e6 for r in rr]));ci.append(([float(r['lower'])/1e6 for r in rr],[float(r['upper'])/1e6 for r in rr]));
            for r in rr:entry(name,dtype=d,strategy=r['strategy'],metric=k,value=float(r['estimate'])/1e6,unit='ms',ci_low=float(r['lower'])/1e6,ci_high=float(r['upper'])/1e6)
        paired(ax,['M-partition','N-partition'],series,[BLUE,GOLD],fmt='{:.2f}',ylim=(0,4.3),ylabel='Time saved (ms)' if d=='fp32' else '',ci=ci,legend=False);ax.legend(frameon=False,loc='upper left',ncol=2,fontsize=14)
    save(name,f,'formal','main','All four primary dtype/partition absolute benefit pairs; fixed common scale.')
    # 07 — cross-dtype secondary view, fixed rule not cherry-picked maximum.
    name='RQ3_02_INT8_Acceleration_Compute_vs_Full_Operator';f,axs=figbase('INT8 compute acceleration is not the whole story','Q projection — illustrative fixed 8T Pool strategies, N for M=1 and M for M≥8','Six paired sessions; GM FP32/W8A8 latency ratios and 95% session-bootstrap intervals.\nThis is cross-dtype acceleration, not parallel speedup. Compute-scope comparison is diagnostic; 8T slice is exploratory.')
    ax=axs[0];series=[];ci=[]
    for k,l in [('compute_fp32_over_w8a8_diagnostic','Compute'),('operator_fp32_over_w8a8','Full operator')]:
        rr=[metric(m,'fp32/w8a8','pool-n-p8' if m==1 else 'pool-m-p8',k,'cross_dtype') for m in MS];series.append((l,[float(r['estimate']) for r in rr]));ci.append(([float(r['lower']) for r in rr],[float(r['upper']) for r in rr]));
        for r in rr:entry(name,m=r['m'],strategy=r['strategy'],metric=k,value=r['estimate'],unit='FP32/W8A8',ci_low=r['lower'],ci_high=r['upper'])
    paired(ax,['M=1','M=8','M=128'],series,[BLUE,GOLD],ylim=(0,2.15),ylabel='FP32 / W8A8 latency',ci=ci);base(ax)
    save(name,f,'formal','support','Fixed 8T comparison; not the RQ3 primary contrast.')
    # E4 — verify all fixed-tensor errors and timings.
    er=defaultdict(list);t=defaultdict(list)
    for path in sorted((root/E).glob('*-error.csv')):
        for r in rows(str(path.relative_to(root))):er[r['dataset'],r['family'],int(r['m'])].append(float(r['relative_l2']))
    for path in sorted((root/E).glob('*-raw.csv')):
        for r in rows(str(path.relative_to(root))):
            if r['sample_kind']=='timed':need(r['status']=='valid','Invalid E4 sample');t[r['campaign_id'].removeprefix('e4-'),r['family'],int(r['m']),r['dtype'],r['executor'],int(r['requested_p']),r['replicate_id']].append(int(r['elapsed_ns']))
    need(len(er)==18 and all(len(v)==3 and max(v)-min(v)<1e-12 for v in er.values()),'E4 fixed-tensor coverage');need(len(t)==324 and all(len(v)==10 for v in t.values()),'E4 timing coverage')
    name='E4_01_Quantization_Error_Real_vs_Synthetic_Heatmap';f,axs=figbase('Real-model tensors reveal larger quantization error','W8A8 relative L2 error (%) — identical scale for both tensor sets','Llama-3.2-1B-Instruct, layer index 8, one fixed prompt; each cell is a fixed tensor error, not three independent samples.\nRelative L2 vs. FP64 reference is a layer-level numerical metric, not model accuracy.',2)
    for ax,d in zip(axs,('synthetic','real')):
        mat=np.array([[100*er[d,k,m][0] for k in FAMS] for m in MS]);ax.imshow(mat,cmap='YlOrRd',vmin=0,vmax=16,aspect='auto');panel(ax,'Synthetic tensors' if d=='synthetic' else 'Real model tensors');ax.set_xticks(range(3),['Q','Up','Down'],fontsize=19);ax.set_yticks(range(3),[f'M = {m}' for m in MS],fontsize=18);ax.tick_params(length=0)
        for i,m in enumerate(MS):
            for j,k in enumerate(FAMS):
                v=mat[i,j];ax.text(j,i,f'{v:.2f}%',ha='center',va='center',fontsize=25,fontweight='bold',color='white' if v>=10 else NAVY);entry(name,dataset=d,m=m,family=k,value=v,unit='relative L2 %')
        ax.set_xticks(np.arange(-.5,3,1),minor=True);ax.set_yticks(np.arange(-.5,3,1),minor=True);ax.grid(which='minor',color='white',lw=4);ax.tick_params(which='minor',length=0)
    save(name,f,'e4','main','Fixed-input numerical error for all nine shapes; common heatmap scale.')
    name='E4_02_Real_Model_W8A8_Speedup_and_Error';f,axs=figbase('Quantization is a projection-dependent trade-off','Real-model operator, M=128, Pool-M 8T — same fixed strategy across projections','Three paired timing repetitions, GM latency ratios; one fixed tensor error per projection. No cross-input uncertainty.\nThe error is relative L2 vs. FP64 reference, not LLM accuracy.',2)
    v=[gm([st.median(t['real',k,128,'fp32','pool',8,r])/st.median(t['real',k,128,'w8a8','pool',8,r]) for r in ('r1','r2','r3')]) for k in FAMS];e=[100*er['real',k,128][0] for k in FAMS]
    for ax,vals,fmt,ymax,lab,color in [(axs[0],v,'{:.2f}×',4.8,'FP32 / W8A8 latency',TEAL),(axs[1],e,'{:.2f}%',18.5,'Relative L2 error',GOLD)]:
        panel(ax,'Speedup' if ax is axs[0] else 'Numerical error');bars=ax.bar(range(3),vals,.58,color=color,zorder=3);labels(ax,bars,fmt);ax.set_xticks(range(3),['Q','Up','Down'],fontsize=18);ax.set_ylim(0,ymax);ax.set_ylabel(lab,fontsize=15);grid(ax)
    base(axs[0]);
    for k,ratio,error in zip(FAMS,v,e):entry(name,family=k,m=128,speedup=ratio,relative_l2_percent=error)
    save(name,f,'e4','support','Real model fixed 8T slice; two aligned panels, no dual axis or implied causal correlation.')
    # Machine-readable plotted values and source/output hashes, relative to repo/output.
    keys=list(dict.fromkeys(k for r in plotted for k in r))
    with (out/'PLOTTED_VALUES.csv').open('w',newline='') as file:
        w=csv.DictWriter(file,fieldnames=keys,lineterminator='\n');w.writeheader();w.writerows(plotted)
    (out/'FIGURE_INDEX.md').write_text('# Slide-ready figure library\n\nMain = recommended core narrative; alternative/support = optional.\n\n'+'\n'.join(f"- **{n}** ({x['priority']}): {x['caption']}" for n,x in index.items())+'\n',encoding='utf-8')
    provenance={'schema_version':'pp_presentation_figures_v1','campaign_id':camp['campaign_id'],'source_rev':camp['source_rev'],'script_sha256':sha(Path(__file__)),'reviewed_hashes_sha256':sha(a.reviewed_hashes),'matplotlib':matplotlib.__version__,'numpy':np.__version__,'input_hashes_repo_relative':inputs,'verified_formal_artifacts':s['source_artifacts'],'figures':index,'output_hashes_relative_to_library':{str(x.relative_to(out)):sha(x) for x in sorted(out.rglob('*')) if x.is_file()},'limitations':'Six formal sessions on one date; bootstrap descriptive, cross-day robustness untested. Runtime-empty and E4 supplemental. No raw modifications.'}
    (out/'PROVENANCE.json').write_text(json.dumps(provenance,indent=2)+'\n');print(f'PRESENTATION FIGURES COMPLETE: {len(index)} figures (PNG + SVG)')
if __name__=='__main__':main()
