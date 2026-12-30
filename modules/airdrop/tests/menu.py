"""Execute menu paths from linked MN10300 disassembly, with RAM and mocked file API.
This is a narrow instruction model, not a camera emulator. No device access."""
from pathlib import Path
import hashlib,json,re,struct
from itertools import product
from collections import defaultdict
import os, subprocess, sys

here = Path(sys.argv[1])
tools = Path(os.environ["OM3_TOOLCHAIN"]) / "binutils"
def inspect_elf(tool, *args):
    return subprocess.check_output([tools/tool, *args, here/'p.elf'], text=True, errors="replace")

sy = {n:int(a,16) for a,n in re.findall(r'^([0-9a-f]+) \w (\w+)$',inspect_elf('nm-new'),re.M)}
# Frozen controller ABI. The gallery and the body must agree on every mailbox.
old = {
    "A53_REP_UC": 0xa0356980,
    "AD_ACTIVE_UC": 0xa103a470,
    "AD_BTN_DIRT_UC": 0xa103a494,
    "AD_BTN_INIT_UC": 0xa103a490,
    "AD_C1_CHK_UC": 0xa103a4b8,
    "AD_C1_DONE_UC": 0xa103a484,
    "AD_C1_RET_UC": 0xa103a4b4,
    "AD_C1_STEP_UC": 0xa103a4b0,
    "AD_CTRL_PTR_UC": 0xa103a474,
    "AD_DAT_LEN_UC": 0xa103a47c,
    "AD_DIAL_US_UC": 0xa103a4c8,
    "AD_FDIAL_US_UC": 0xa103a4cc,
    "AD_FORCE_EX_UC": 0xa103a488,
    "AD_LAST_CH_UC": 0xa103a4a0,
    "AD_LOADED_UC": 0xa103a478,
    "AD_OVL_RET_UC": 0xa103a49c,
    "AD_OVL_TR_UC": 0xa103a4a4,
    "AD_POOL_RAW_UC": 0xa103a480,
    "AD_PRES_CNT_UC": 0xa103a4c0,
    "AD_REP_LEN_UC": 0xa103a4bc,
    "AD_REQ_UC": 0xa103a46c,
    "AD_RUNNING_UC": 0xa103a4ac,
    "AD_SLP_TK_UC": 0xa103a4d0,
    "AD_SPLASH_FB_UC": 0xa103a4c4,
    "AD_UI_SHOWN_UC": 0xa103a498,
    "AD_WIFI_BTN_UC": 0xa103a48c,
    "AD_WIFI_MOD_UC": 0xa103a4a8,
}
shared=[k for k in old if (k.startswith('AD_') and k.endswith('_UC')) or k=='A53_REP_UC']
assert len(shared)>=25 and all(old[k]==sy[k] for k in shared)
assert sy['AD_REP_LEN_UC']==0xa103a4bc and sy['A53_REP_UC']==0xa0356980
for k in ('cp_adbtn_vals','mf_padbtn_vals'):
    assert sy[k+'_end']-sy[k]==24
meta=json.loads((here/'build.json').read_text())
assert meta['version']==sys.argv[2]
assert hashlib.sha256((here/'E1479999.BIN').read_bytes()).hexdigest()==meta['package_sha256']
print('Package, version, two 2-entry tables and',len(shared),'shared symbols OK')
raw=inspect_elf('objdump', '-d', '--no-show-raw-insn')
ops={}
for a,op,args in re.findall(r'^([0-9a-f]+):\t(\w+)\t([^\r\n]*)',raw,re.M):
    ops[int(a,16)]=(op,re.sub(' <[^>]+>','',args).rstrip())
pcs=sorted(ops); step=dict(zip(pcs,pcs[1:]))
btn,req,dirty=[sy[k] for k in ('AD_WIFI_BTN_UC','AD_REQ_UC','AD_BTN_DIRT_UC')]
touch=[pc for pc in pcs if pc<sy['mf_get'] and ops[pc]==('mov',f'({btn:x}),d0')]
assert len(touch)==2
for k in ('AD_MODE_UC','mf_put_airdrop','cp_ad_vals','mf_pad_vals','mf_s_ad','ST_MF_AD'):
    assert k not in sy,k
assert sy['MF_N']==14
for k,n in [('wifi_labels',8*12),('wifi_helps',8*12),('wifi_acts',8*24),('wifi_ord',6*2),('wifi_vals',3*8)]:
    assert sy[k+'_end']-sy[k]==n

assert len([p for p in pcs if ops[p]==('mov',f'd0,({req:x})')])==3 # two taps and consume/reset
# Each touch region ends at a common exit and has its own fallback.
exits=set()
for pc in touch:
    begin=pcs.index(pc)
    seq=pcs[begin:begin+40]
    fallback=next(ops[p][1] for p in seq if ops[p][0] in ('bne','jmp'))
    exits.add(int(fallback,16))
    write=next(p for p in seq if ops[p]==('mov',f'd0,({req:x})'))
    op,target=ops[step[write]]
    assert op in ('bra','jmp')
    exits.add(int(target,16))
mask=0xffffffff
def run(pc,mem,card=None,**reg):
    r=defaultdict(int,reg); r['sp']=0x5000
    def key(a):
        if not a.startswith('('):return a
        k=a[1:-1]
        if ',' in k:
            off,idx=k.split(',');return int(off)+r[idx]
        if k in ('a0','a1','a2','a3'):return r[k]
        return int(k,16)
    def get(a):
        if a.startswith('('):return mem[key(a)]
        if re.fullmatch('-?[0-9]+',a):return int(a)&mask
        return r[a]
    calls=[]
    for _ in range(160):
        if pc in exits:return pc
        op,arg=ops[pc];pc=step[pc]
        if op in ('ret','rets'):return card
        if op=='call':
            addr=int(arg.split(',')[0],16)
            name=next(n for n in ('mf_ld','fopen','fread','fwrite','fclose') if sy[n]==addr)
            calls.append(name)
            if name=='fopen':
                assert r['a0']==sy['ad_btn_path']
                assert r['a1'] in (sy['gd_mode'],sy['ad_mode_wb'])
                write=r['a1']==sy['ad_mode_wb']
                r['a0']=int(write or card is not None)
            elif name in ('fread','fwrite'):
                assert r['a1'] and r['d0']==4 and r['d1']==1 and r['a0']==r['sp']+4
                a=r['a0']
                if name=='fread':
                    assert not write
                    mem[a]=struct.unpack('<I',card[:4].ljust(4,b'\0'))[0]
                    r['d0']=int(len(card)>=4)
                else:
                    assert write
                    card=struct.pack('<I',mem[a]);r['d0']=1
            elif name=='fclose':r['d0']=0
        elif op in ('jmp','bra','beq','bne','bcs','bcc'):
            if op in ('jmp','bra') or {'beq':eq,'bne':not eq,'bcs':lt,'bcc':not lt}[op]:
                pc=int(arg,16)
        elif op=='clr':r[arg]=0
        elif op=='inc':r[arg]+=1
        elif op=='exthu':r[arg]&=65535
        else:
            a,b=re.split(r',(?![^()]*\))',arg)
            if op=='cmp':eq=get(a)==get(b);lt=get(b)<get(a)
            elif op=='mov':
                if b.startswith('('):mem[key(b)]=get(a)
                else:r[b]=get(a)
            elif op=='add':r[b]=(r[b]+get(a))&mask
            elif op=='xor':r[b]^=get(a)
            else:raise AssertionError((op,arg))
    raise AssertionError('loop')
def load(data):
    m=defaultdict(int)
    assert run(sy['ad_btn_sync'],m,data)==data and not m[req]
    return m
def read(m,i):
    run(sy['mf_get'],m,d0=32128+i,a1=0x3000)
    return m[0x3000]
cases=taps=0
for b in range(2):
    data=struct.pack('<I',b)
    for method,value in product((0,1,2),(0,1,2,mask)):
        m=load(data)
        assert read(m,13)==b
        run(sy['mf_put'],m,d0=32128+13,d1=method,a0=value)
        wanted=1-b if method else value if value<2 else b
        assert not m[req] and m[dirty]==int(wanted!=b)
        assert read(m,13)==wanted
        saved=run(sy['ad_btn_sync'],m,data)
        assert saved==struct.pack('<I',wanted)
        m=load(saved)
        assert read(m,13)==wanted and not m[req]
        cases+=1
    for j,event,x,y in product(range(2),range(2,7),(0,164,165,835,836,900),(0,35,36,95,96,109,110)):
        m=load(data)
        m.update({0x4008:event,0x400c:x,0x4010:y})
        run(touch[j],m,a2=0x4000)
        hit=x<165 and y<110 if not j else x>=836 and 36<=y<96
        assert m[req]==int(hit and event in (3,4,5) and not b)
        taps+=1
for data in (None,b'',struct.pack('<I',123)):
    m=load(data);assert not m[btn] and not m[req]
print('Linked path model OK:',cases,'menu/save/reload cases,',taps,'touches, 3 missing/invalid inputs')
