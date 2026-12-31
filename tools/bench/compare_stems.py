import wave,numpy as np,sys
def rd(p):
    # float32 or pcm16 wav, minimal parser
    b=open(p,'rb').read(); i=12; fmt=None
    while i<len(b):
        c=b[i:i+4]; n=int.from_bytes(b[i+4:i+8],'little')
        if c==b'fmt ': fmt=(int.from_bytes(b[i+8:i+10],'little'),int.from_bytes(b[i+22:i+24],'little'))
        if c==b'data': d=b[i+8:i+8+n]; break
        i+=8+n+(n&1)
    return (np.frombuffer(d,'<f4') if fmt[1]==32 else np.frombuffer(d,'<i2')/32768).astype(np.float64)
db=lambda x:10*np.log10(np.mean(x**2)+1e-12)
names=["bass","drums","other","vocals","guitar","piano"]; ref=sys.argv[1]
for t in sys.argv[2:]:
    print(t)
    for i,n in enumerate(names):
        a,b=rd(f"{ref}_stem_{i}.wav"),rd(f"{t}_stem_{i}.wav"); m=min(len(a),len(b)); a,b=a[:m],b[:m]
        print(f"  {n:7} level {db(a):6.1f} dB  SNR vs ref {db(a)-db(a-b):6.1f} dB")
