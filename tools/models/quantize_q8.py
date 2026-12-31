import sys, numpy as np
from gguf import GGUFReader, GGUFWriter, GGMLQuantizationType as Q, GGUFValueType as V
from gguf.quants import quantize
r=GGUFReader(sys.argv[1]); w=GGUFWriter(sys.argv[2], "bs_roformer")
for k,f in r.fields.items():
    if k.startswith("GGUF.") or k=="general.architecture": continue
    v=f.contents(); t=f.types[0]
    if k=="general.file_type": v=7
    w.add_key_value(k,v,t,sub_type=f.types[-1] if t==V.ARRAY else None)
n=0
for t in r.tensors:
    if t.tensor_type==Q.F16 and int(t.shape[0])%32==0:
        w.add_tensor(t.name, quantize(np.array(t.data).astype(np.float32),Q.Q8_0), raw_dtype=Q.Q8_0); n+=1
    else: w.add_tensor(t.name, np.array(t.data), raw_dtype=t.tensor_type)
w.write_header_to_file(); w.write_kv_data_to_file(); w.write_tensors_to_file(); w.close(); print("quantized",n)
