#!/usr/bin/env python3
"""Lab-only controller for the private recompiled host (build/pc-decomp-lab, ignored by Git).

The host state trace goes to a pseudo-terminal, which makes stdio line-buffered, so the
controller sees every tick as it is written and appends key events to RECOMP_LIVE_INPUT
at the exact tick (a file would be block-buffered and lag by up to ~50 ticks).
Usage: lab_live_controller.py NAME PLAN_JSON AIM_JSON, e.g.
  NAME=live6 PLAN="[[150,25],[500,40]]" (tick, hold ticks of Space) AIM="[60,2]" (Up key).
Edit `lab` and the click schedule for the scenario. No game data is stored here."""
import json,os,pty,subprocess,sys,threading,time,re,tty
lab="/media/rafael/Dados/Arquivos/Projetos/Demais projetos/WormsArmageddon/port/build/pc-decomp-lab"
port=lab+"/../.."
name=sys.argv[1]; plan=json.loads(sys.argv[2]); aim=json.loads(sys.argv[3])  # plan [[tick,hold],...], aim [tick,hold]
out=lab+"/gui-reference/"+name
subprocess.run(["rm","-rf",out]); os.makedirs(out+"/profile"); os.makedirs(out+"/frames")
subprocess.run(["python3",lab+"/seed_team_profile.py",port+"/original",out+"/profile"],stdout=subprocess.DEVNULL,check=True)
live=out+"/live.txt"; open(live,"w").close()
m,s=pty.openpty(); tty.setraw(s)
slave=os.ttyname(s)
cur={"t":-1}
def reader():
    buf=b""
    while True:
        try: d=os.read(m,65536)
        except OSError: return
        buf+=d
        while b"\n" in buf:
            line,buf=buf.split(b"\n",1)
            r=re.search(rb'"tick":(\d+)',line)
            if r: cur["t"]=int(r.group(1))
threading.Thread(target=reader,daemon=True).start()
env=dict(os.environ,RECOMP_EXE=port+"/original/WA.exe",RECOMP_PROFILE_DIR=out+"/profile",RECOMP_NO_MODS="1",WA_PC_NATIVE_MOTION="1",
 WA_PC_STATE_TRACE=slave,RECOMP_MAX_FRAMES="20000",RECOMP_MAX_SECONDS="420",RECOMP_FRAME_EVERY="0",RECOMP_FRAMES=out+"/frames",
 RECOMP_LIVE_INPUT=live,RECOMP_KEY_AT="120:0x39:1,125:0x39:0,400:0x39:1,405:0x39:0",
 RECOMP_CLICK_AT="800:200:180,1050:452:102,1100:617:30,1150:617:30,1200:617:30,1250:617:30,1300:76:209,1500:460:389,1700:319:394")
log=open(out+"/run.log","wb")
p=subprocess.Popen([lab+"/recomp/pop_headless"],env=env,stdout=log,stderr=subprocess.STDOUT)
def put(x):
    with open(live,"a") as f: f.write(x+"\n")
ev=[]  # (tick, line)
ev.append((aim[0],"key c8 1")); ev.append((aim[0]+aim[1],"key c8 0"))
for t,h in plan: ev.append((t,"key 39 1")); ev.append((t+h,"key 39 0"))
ev.sort()
log2=open(out+"/ctl.log","w"); i=0;t0=time.time(); last=0
while p.poll() is None and time.time()-t0<400:
    t=cur["t"]
    while i<len(ev) and t>=ev[i][0]:
        put(ev[i][1]); log2.write(f"{ev[i][1]} at {t} (wanted {ev[i][0]})\n"); log2.flush(); i+=1
    if i>=len(ev) and t>=plan[-1][0]+plan[-1][1]+500: break
    time.sleep(0.002)
time.sleep(2)
if p.poll() is None: p.terminate()
print("done",cur["t"])
