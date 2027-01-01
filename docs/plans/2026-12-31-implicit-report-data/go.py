import sys,os,json,subprocess
sys.path.insert(0,'../review-edges');sys.argv=sys.argv[:1];cwd=os.getcwd();os.chdir('../review-edges');import md,worker;os.chdir(cwd)
E=os.path.abspath('measure_tool.exe')
def run(k,out):
    sp=md.T[k.split('_')[0]]['space'];h=worker.cell(sp);u={'m':1,'cm':.01,'mm':.001}[sp['unit']]
    p=subprocess.run([E,md.D+k+'.py',out,*[repr(float(x)) for x in[*sp['lo'],*sp['hi'],h,u]],'4'],capture_output=True,text=True);return p.stdout+p.stderr,h,sp
if __name__=='__main__':
    for k in sorted(os.listdir(md.D)):
        k=k[:-3];o,h,sp=run(k,k+'.bin');print('==',k,'cell',round(h,4),sp['unit']);print('\n'.join(l for l in o.splitlines() if l[:4] in('time','thic','refu','no b')))
