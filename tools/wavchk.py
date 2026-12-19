import sys,wave,array,math
w=wave.open(sys.argv[1]);n=w.getnframes();r=w.getframerate();ch=w.getnchannels()
a=array.array('h');a.frombytes(w.readframes(n))
L=a[0::ch]
rms=math.sqrt(sum(x*x for x in L)/len(L))
nz=sum(1 for x in L if abs(x)>100)
# zero crossings on nonzero part
idx=[i for i,x in enumerate(L) if abs(x)>100]
seg=L[idx[0]:idx[-1]] if idx else []
zc=sum(1 for i in range(1,len(seg)) if seg[i-1]<0<=seg[i])
print("frames",n,"rate",r,"rms %.1f"%rms,"peak",max(map(abs,L)),"nonsilent frames",nz,"freq %.1f Hz"%(zc/(len(seg)/r) if seg else 0))
