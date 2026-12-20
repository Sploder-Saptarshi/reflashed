# irscan.py <bc> <out.json>: count direct call targets, indirect calls, struct-typed GEP source types
import sys,re,json,subprocess,collections
txt=subprocess.run(['llvm-dis-18',sys.argv[1],'-o','-'],capture_output=True,text=True).stdout
calls=collections.Counter(); geps=collections.Counter(); ind=0
callre=re.compile(r'\b(?:call|invoke)\b[^@%\n]*?(?:@("[^"]+"|[\w$.]+)|(%[\w.]+))\(')
gepre=re.compile(r'getelementptr (?:inbounds )?(%"[^"]+"|%[\w.:]+),')
for line in txt.split('\n'):
    if 'call' in line or 'invoke' in line:
        m=callre.search(line)
        if m:
            if m.group(1): calls[m.group(1).strip('"')]+=1
            elif 'llvm.' not in line: ind+=1
    if 'getelementptr' in line:
        for g in gepre.findall(line): geps[g]+=1
json.dump({'calls':calls,'ind':ind,'geps':geps},open(sys.argv[2],'w'))
