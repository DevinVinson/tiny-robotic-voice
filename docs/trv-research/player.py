from pathlib import Path
import numpy as np, subprocess as sp, wave, json,base64,io
base=Path('study')
for p in base.glob('slt*.raw'):
 with wave.open(str(base/'audio'/(p.stem+'.wav')),'wb') as f:
  f.setparams((1,2,16000,0,'NONE','NONE'))
  f.writeframes(p.read_bytes())
names={'nano':'Nano · Eleanor · 8 bit','pico':'Pico · Eleanor · 8 bit','slt':'TRV · Flite SLT','kokoro':'Kokoro · Heart · 8 bit','danny':'Nano · Danny · 8 bit','nano4':'Nano · Eleanor · 4 bit'}
levels={}
for p in (base/'audio').glob('*.wav'):
 s=sp.run(['ffmpeg','-hide_banner','-i',str(p),'-af','loudnorm=I=-23:print_format=json','-f','null','-'],capture_output=True,text=True).stderr
 j=json.loads(s[s.rfind('{'):s.rfind('}')+1])
 levels[p.stem]=[float(j['input_i']),float(j['input_tp'])]
target=min([-23]+[l-t-1.5 for l,t in levels.values()])
print(target)
sounds=[]
for n in names:
 clips=[]
 for i in range(4):
  key=n+str(i)
  with wave.open(str(base/'audio'/(key+'.wav'))) as f:
   params=f.getparams()
   x=np.frombuffer(f.readframes(f.getnframes()),'<i2').astype(float)*10**((target-levels[key][0])/20)
  assert max(abs(x))<32768
  buf=io.BytesIO()
  with wave.open(buf,'wb') as f:
   f.setparams(params)
   f.writeframes(x.round().astype('<i2').tobytes())
  clips.append('data:audio/wav;base64,'+base64.b64encode(buf.getvalue()).decode())
 sounds.append([names[n],clips])
page="""<!doctype html><html lang=en><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1"><title>TRV • Listening room</title>
<style>*{box-sizing:border-box}body{background:#f7f5ee;color:#1a302d;font:16px/1.5 system-ui;margin:5vh auto;padding:0 5%;max-width:960px}small{font:700 12px monospace;letter-spacing:1.4px;color:#176859}h1{font:normal clamp(36px,6vw,60px) Georgia;margin:10px 0}p{max-width:680px}button{cursor:pointer;border:1px solid #a6b5aa;border-radius:9px;padding:12px;background:#fffef9;color:inherit;font:inherit}button[aria-pressed=true]{background:#174e43;color:white}section{padding:24px 0;border-block:1px solid #acb8b0;margin:24px 0}nav,footer{display:flex;flex-wrap:wrap;gap:8px}nav button{padding:7px 15px}h2{font:normal 28px/1.25 Georgia;min-height:2.5em}main{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,210px),1fr));gap:12px}main button{text-align:left;min-height:94px;font-weight:bold}span{display:block;font-size:14px;font-weight:400;margin-top:8px}aside{font-size:14px;color:#48645f;margin:20px 0}footer button:first-child{background:#ffdb96;border-color:#efca82}</style>
<small>TINY ROBOTIC VOICE &nbsp; / &nbsp; ENGLISH CPU STUDY</small>
<h1>Which would you listen to?</h1>
<p>Play the same line in six voices. Listen for the emphasis, the vowels and how the sentence ends. Choose a favorite on each line, then reveal the names.</p>
<section><nav></nav><h2></h2><main></main><p id=vote></p><footer><button id=reveal>Reveal voices</button><button id=reset>Shuffle and reset</button></footer></section>
<aside>Letters stay fixed across lines until you shuffle. Click a playing card to stop. Ratings stay on this page only. Offline, level-matched samples at TARGET LUFS. The neural clips use hand-entered phonemes. Flite uses TRV’s text path. These short clips test voice and cadence only. They do not test pronunciation from raw text, streaming or hardware latency.</aside>
<script>
const lines=LINES, samples=SAMPLES, $=s=>document.querySelector(s), sound=new Audio()
let current=0,shown=false,playing=-1,votes=[]
function stop(){sound.pause();playing=-1}
function reset(){stop();votes=[];current=0;shown=false;for(let i=samples.length-1;i>0;i--){let j=Math.floor(Math.random()*(i+1));[samples[i],samples[j]]=[samples[j],samples[i]]}draw()}
function btn(parent,text,fn,on){let b=document.createElement('button');b.textContent=text;b.onclick=fn;b.setAttribute('aria-pressed',on);$(parent).append(b);return b}
function draw(){
$('nav').replaceChildren();$('main').replaceChildren();$('#vote').textContent='My pick  '
lines.forEach((l,i)=>btn('nav','Line '+(i+1)+(votes[i]!=null?' ✓':''),()=>{stop();current=i;draw()},i===current))
$('h2').textContent='“'+lines[current]+'”'
samples.forEach(([name,clips],i)=>{let letter='ABCDEF'[i]
let b=btn('main',(playing===i?'■  Stop ':'▶  Play ')+letter,()=>{let same=playing===i;stop();if(!same){playing=i;sound.src=clips[current];sound.play().catch(()=>{if(sound.error){stop();draw();alert('Open this file in a browser with WAV playback.')}})}draw()},playing===i)
let label=document.createElement('span');label.textContent=shown?name:'Voice '+letter;b.append(label)
btn('#vote',letter,()=>{votes[current]=i;draw()},votes[current]===i)})
$('#reveal').textContent=shown?'Hide voices':'Reveal voices'}
sound.onended=()=>{stop();draw()};$('#reveal').onclick=()=>{shown=!shown;draw()};$('#reset').onclick=reset;reset()
</script></html>"""
Path('Listening-room.html').write_text(page.replace('TARGET',str(round(target,1))).replace('LINES',json.dumps((base/'text.txt').read_text().splitlines())).replace('SAMPLES',json.dumps(sounds)))
