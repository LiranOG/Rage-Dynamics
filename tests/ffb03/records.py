"""Validate mock event v1 including identity, source chronology, minimum lease and stop proof."""
from pathlib import Path
import sys, json, subprocess, math
if not __debug__:
    raise RuntimeError("assertions required")
schema=json.loads(Path("schemas/ffb-output-v1.schema.json").read_bytes())
if len(sys.argv)==2:
    text=subprocess.check_output([sys.argv[1],"pipeline"],text=True,timeout=90)
else:
    text=Path(sys.argv[1]).read_text(encoding="utf8")
events=[]
ends={}
for line in text.splitlines():
    line=line.removeprefix("56: ")
    if line.startswith("EVENT,"):
        _,*fields,value=line.split(",")
        events.append([*map(int,fields),float(value)])
    if line.startswith("BENCH,"):
        fields=list(map(int,line.split(",")[1:]))
        ends[tuple(fields[:2])]=fields[10:13]
assert len(ends)==6 and events
records=[]
history={}
for event in events:
    rate,trial,epoch,cmd,i,t,sample,record,accepted,until,pub,dispatch,apply,end,observed,value=event
    key=(rate,trial)
    request,ack,ack_id=ends[key]
    assert epoch==1 and cmd==history.get(key,0)+1 and ack_id>=cmd
    assert 0<sample<=accepted and 0<record<=accepted and i and t
    assert until==min(accepted+20000000,record+3*(1000000000//120))
    assert accepted<=pub<=dispatch<=apply<=observed and apply<end<=until-1000000
    assert request<=ack and apply<=ack and math.isfinite(value) and abs(value)<=1
    history[key]=cmd
    item=[1,*event,request,ack,ack_id]
    assert len(item)==schema["minItems"]==schema["maxItems"]==len(schema["prefixItems"])
    for x,rule in zip(item,schema["prefixItems"]):
        assert isinstance(x,int if rule["type"]=="integer" else (int,float))
        assert rule["minimum"]<=x<=rule["maximum"]
    records.append(item)
assert history=={k:v[2] for k,v in ends.items()}
if len(sys.argv)>2:
    Path(sys.argv[2]).write_text(json.dumps(records, separators=(",",":")),encoding="utf8")
print(len(events),"mock application records, six schedules, matched final observations")
