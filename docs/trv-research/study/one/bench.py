# Run from the directory containing the models. See README.md.
import numpy as np, onnxruntime as ort, json, time, sys, wave, pathlib, csv, resource
root=pathlib.Path(__file__).resolve().parent
prompts=[
("I found the problem.","I fˈWnd ðə pɹˈɑbləm."),
("Do you want me to run the tests again?","dʊ ju wˈɑnt mi tə ɹˈʌn ðə tˈɛsts əɡˈɛn?"),
("The first build failed, but the second one passed.","ðə fˈɜɹst bˈɪld fˈAld, bət ðə sˈɛkənd wˈʌn pˈæst."),
("Before we make that change, let's check how much memory the server is using.","bɪfˈɔɹ wi mˈAk ðæt ʧˈAnʤ, lɛts ʧˈɛk hˌW mˈʌʧ mˈɛmɚi ðə sˈɜɹvɚ ɪz jˈuzɪŋ.")]
(root/'text.txt').write_text(''.join(t+'\n' for t,p in prompts))
name=sys.argv[1]
kok=name=='kokoro'
path={'nano':'kitten_tts_2_nano_en.onnx','pico':'pico.onnx','nano4':'kit4.onnx','kokoro':'kokmodel_quantized.onnx','danny':'kitten_tts_2_nano_en.onnx'}[name]
v=json.load(open('kocab'))['vocab'] if kok else json.load(open('pvocab.json' if name=='pico' else 'vocab.json'))
pack=np.fromfile('kokaf_heart.bin',dtype='f').reshape(-1,256) if kok else np.load('pvoices.npz' if name=='pico' else 'voices_en.npz')['danny' if name=='danny' else 'eleanor']
o=ort.SessionOptions()
o.intra_op_num_threads=1
o.inter_op_num_threads=1
start=time.perf_counter()
s=ort.InferenceSession(path,o,providers=['CPUExecutionProvider'])
print(name,'session_ms',round(1000*(time.perf_counter()-start)),flush=True)
with open(root/(name+'.csv'),'w') as out:
 w=csv.writer(out)
 w.writerow(['model','phrase','pass','ms','seconds','rtf'])
 for j in range(6):
  for i,(t,p) in enumerate(prompts):
   a=[v[c] for c in p]
   ids=[0]+a+([0] if kok else [10,0])
   inputs=dict(input_ids=np.array([ids],dtype='int64'),style=pack[len(a) if kok else len(ids)-1][None].astype('f'),speed=np.array([1.],dtype='f'))
   start=time.perf_counter()
   result=s.run(None,inputs)
   elapsed=time.perf_counter()-start
   x=result[0].flatten().clip(-1,1)
   if not kok:
    d=result[1].flatten()
    spf=max(1,round(len(x)/d.sum()))
    tail=max(0,int(d[-1])-1)*spf
    if tail and tail+spf<len(x): x=x[:-tail]
    x[:120]*=np.linspace(0,1,120)
    x[-120:]*=np.linspace(1,0,120)
   assert np.isfinite(x).all() and np.max(abs(x))>0.02
   seconds=len(x)/24000
   w.writerow([name,i,j,round(elapsed*1000,2),round(seconds,3),round(elapsed/seconds,4)])
   if j==0:
    with wave.open(str(root/'audio'/f'{name}{i}.wav'),'wb') as f:
     f.setparams((1,2,24000,0,'NONE','NONE'))
     f.writeframes((x*32767).astype('<i2').tobytes())
print(name,'peak_kib',resource.getrusage(resource.RUSAGE_SELF).ru_maxrss)
