#!/usr/bin/env python3
# Analisa o prof.bin (medição do processador). Uso: prof.py prof.bin prof.bin.maps libmain.so [marca: 1 = corrida, -1 = tudo]
# Com o formato novo (3 palavras), amostras fora do código do jogo mostram quem chamou.
import struct,sys,subprocess,bisect,collections
prof,maps,lib=sys.argv[1:4]
out=subprocess.run([__import__('os').environ.get('NDK','/tmp/android/android-ndk-r27c')+'/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-nm','-n','--defined-only',lib],capture_output=True,text=True).stdout
A=[];N=[]
for l in out.split('\n'):
    p=l.split()
    if len(p)==3 and p[1] in 'tTwW': A.append(int(p[0],16)); N.append(p[2])
M=[]
for l in open(maps):
    p=l.split()
    if len(p)<6: continue
    lo,hi=[int(x,16) for x in p[0].split('-')]; M.append((lo,hi,int(p[2],16),p[5].split('/')[-1]))
M.sort(); LO=[m[0] for m in M]
def name(pc):
    j=bisect.bisect_right(LO,pc)-1
    if j<0 or pc>=M[j][1]: return '?'
    lo,hi,off,nm=M[j]
    if nm=='libmain.so':
        v=pc-lo+off; k=bisect.bisect_right(A,v)-1; return N[k] if k>=0 else hex(v)
    return nm
d=open(prof,'rb').read()
h0=struct.unpack_from('<Q',d,0)[0]; rs=24 if h0==(2**64-2) else 16
n=(len(d)-16)//rs
per=collections.defaultdict(collections.Counter); thr=collections.Counter()
via=collections.defaultdict(collections.Counter)
only=int(sys.argv[4]) if len(sys.argv)>4 else 1
for i in range(n):
    tid,pc=struct.unpack_from('<QQ',d,16+rs*i)
    lr=struct.unpack_from('<Q',d,16+rs*i+16)[0] if rs==24 else 0
    tag=tid>>32; t=tid&0xffffffff
    if only>=0 and tag!=only: continue
    k=name(pc); per[t][k]+=1; thr[t]+=1
    if rs==24 and not k.startswith(('F_','_Z')) : via[(t,k)][name(lr)]+=1
tot=sum(thr.values()); print('amostras',tot,'formato',rs)
for t,v in thr.most_common(6):
    print('--- tid',t,v)
    for k,c in per[t].most_common(16):
        extra=''
        if via[(t,k)]: extra='  <- '+', '.join('%s %d'%(a,b) for a,b in via[(t,k)].most_common(4))
        print('  %5d %5.1f%% %s%s'%(c,100*c/v,k,extra))
