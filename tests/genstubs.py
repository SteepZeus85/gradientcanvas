import re,sys
src,cls,out,skip=sys.argv[1],sys.argv[2],sys.argv[3],set(sys.argv[4].split(','))
s=open(src).read()
i=s.index('class '+cls); body=s[i:s.index('\n};',i)]
body=re.sub(r'/\*.*?\*/','',body,flags=re.S)
lines=[]
for m in re.finditer(r'virtual\s+([^;(]*?)\s*\b(\w+)\s*\(([^)]*)\)\s*(const)?\s*=\s*0\s*;',body):
    ret,name,args,const=m.group(1).strip(),m.group(2),m.group(3),m.group(4) or ''
    if name in skip: continue
    a=', '.join(re.sub(r'=.*','',x).strip() for x in args.split(',')) if args.strip() else ''
    if ret=='void': b='{}'
    elif ret.endswith('&'): b='{ static std::remove_reference<%s>::type d{}; return d; }'%ret
    else: b='{ return {}; }'
    lines.append(f'    {ret} {name}({a}) {const} override {b}')
open(out,'w').write('\n'.join(lines)+'\n'); print(out,len(lines))
