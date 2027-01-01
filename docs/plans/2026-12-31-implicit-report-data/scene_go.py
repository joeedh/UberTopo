import json,subprocess,sys
S='C:/Users/joeed/AppData/Local/Temp/claude/s/709819595055/scratchpad/'
P='C:/dev/UberTopo-implicit-meshers/docs/plans/2026-12-31-implicit-language-trial-data/programs/'
T={t['id']:t['space'] for t in json.load(open(S+'review-edges/tasks.json',encoding='utf8'))}
for name in sys.argv[1:]:
    s=T[name.split('_')[0]]; v=1
    for a,b in zip(s['lo'],s['hi']): v*=b-a
    cell=min(s['detail']/3,(v/2e6)**(1/3)); m={'m':1,'cm':.01,'mm':.001}[s['unit']]
    r=subprocess.run([S+'scene_design/measure_tool.exe',P+name+'.py',*map(str,s['lo']+s['hi']),repr(cell),str(m),'4'],capture_output=True,text=True,timeout=220)
    print('==',name,'cell',cell,'mpu',m,'rc',r.returncode); print(r.stdout,r.stderr[:500],flush=True)
