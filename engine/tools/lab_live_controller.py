#!/usr/bin/env python3
"""Lab-only controller for the private recompiled host (build/pc-decomp-lab, ignored by Git).

Appends key events to RECOMP_LIVE_INPUT keyed to the tick read from the host state
trace (a few dozen ticks of latency: the trace is block-buffered), so scripted holds
are approximate; the real durations come from the replay captured afterwards.
Edit `lab`, `plan` and the aim events for the scenario. No game data is stored here."""
import json,os,subprocess,sys,time
lab="/media/rafael/Dados/Arquivos/Projetos/Demais projetos/WormsArmageddon/port/build/pc-decomp-lab"
port=lab+"/../.."
out=lab+"/gui-reference/training-live2"
subprocess.run(["rm","-rf",out]); os.makedirs(out+"/profile"); os.makedirs(out+"/frames")
subprocess.run(["python3",lab+"/seed_team_profile.py",port+"/original",out+"/profile"],stdout=subprocess.DEVNULL,check=True)
live=out+"/live.txt"; open(live,"w").close()
env=dict(os.environ,RECOMP_EXE=port+"/original/WA.exe",RECOMP_PROFILE_DIR=out+"/profile",RECOMP_NO_MODS="1",WA_PC_NATIVE_MOTION="1",
 WA_PC_STATE_TRACE=out+"/state.jsonl",RECOMP_MAX_FRAMES="20000",RECOMP_MAX_SECONDS="420",RECOMP_FRAME_EVERY="0",RECOMP_FRAMES=out+"/frames",
 RECOMP_LIVE_INPUT=live,RECOMP_KEY_AT="120:0x39:1,125:0x39:0,400:0x39:1,405:0x39:0",
 RECOMP_CLICK_AT="800:200:180,1050:452:102,1100:617:30,1150:617:30,1200:617:30,1250:617:30,1300:76:209,1500:460:389,1700:319:394")
log=open(out+"/run.log","wb")
p=subprocess.Popen([lab+"/recomp/pop_headless"],env=env,stdout=log,stderr=subprocess.STDOUT)
plan=[(120,1),(420,12),(720,25),(1020,40),(1320,6),(1620,20),(1920,35),(2220,50)]
def tick():
    try:
        with open(out+"/state.jsonl","rb") as f:
            f.seek(0,2); n=f.tell(); f.seek(max(0,n-400)); data=f.read().split(b"\n")
        for line in reversed(data[:-1]):
            try: return json.loads(line)["tick"]
            except Exception: continue
    except Exception: pass
    return -1
aimed=0;i=0;state="wait";rel=0;t0=time.time()
def put(s):
    with open(live,"a") as f: f.write(s+"\n")
log2=open(out+"/ctl.log","w")
while p.poll() is None and time.time()-t0<400:
    t=tick()
    if aimed==0 and t>=30: put("key c8 1"); aimed=1; aimt=t
    if aimed==1 and t>=aimt+25: put("key c8 0"); aimed=2; log2.write(f"aim {aimt}..{t}\n")
    if state=="wait" and i<len(plan) and t>=plan[i][0]:
        put("key 39 1"); rel=t+plan[i][1]; state="hold"; log2.write(f"press at {t} hold {plan[i][1]}\n"); log2.flush()
    elif state=="hold" and t>=rel:
        put("key 39 0"); state="wait"; log2.write(f"release at {t}\n"); log2.flush(); i+=1
    if i>=len(plan) and t>2450: break
    time.sleep(0.005)
time.sleep(3)
if p.poll() is None: p.terminate()
print("done",tick())
