"""Read-only full-height renderer evidence from validated rb-sol processes.

The stock debug framebuffer command returns 192 rows. This reads the assembled
runner's existing fixed AdaptiveFrame buffer without writing or suspending it.
Snapshots can tear across a presentation boundary; no atomic capture is claimed.
"""
import argparse
import ctypes as ct
from ctypes import wintypes as wt
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
from PIL import Image


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('evidence',type=Path)
    parser.add_argument('--width',type=int)
    parser.add_argument('--height',type=int)
    parser.add_argument('--tag',required=True)
    args=parser.parse_args()
    runner=Path(__file__).resolve().parent
    assert runner.parents[1].name=='sol-texstore'
    project=runner.parents[3]
    rb=(project/'sweep/rb-sol').resolve();out=args.evidence.resolve()
    assert out.is_relative_to(rb) and out!=rb
    assert re.fullmatch('[a-z0-9-]+',args.tag)
    exe=runner/'build/nds_runner.exe'
    with exe.open('rb') as f:
        dos=f.read(64);f.seek(struct.unpack_from('<I',dos,60)[0]+24);opt=f.read(32)
    assert struct.unpack_from('<H',opt)[0]==0x20b
    imagebase=struct.unpack_from('<Q',opt,24)[0]
    symbols=subprocess.check_output(['C:/msys64/ucrt64/bin/nm.exe','-C',str(exe)],text=True)
    scalar_rvas={name:int(re.search(r'(?m)^([0-9a-fA-F]+) [bBdD] (?:.*::)?'+name+r'$',symbols)[1],16)-imagebase
                 for name in ['g_fx_reveal','g_fx_reveal_run','g_cam_obj','g_drive_owner','g_fx_w','g_fx_h']}
    state_rva=int(re.search(r'(?m)^([0-9a-fA-F]+) [bd] .*::g_fx_state$',symbols)[1],16)-imagebase
    rva=int(re.search(r'(?m)^([0-9a-fA-F]+) [bd] .*::g_adaptive_frame$',symbols)[1],16)-imagebase
    class Entry(ct.Structure):
        _fields_=[('size',wt.DWORD),('id',wt.DWORD),('pid',wt.DWORD),('global_usage',wt.DWORD),('process_usage',wt.DWORD),
                  ('base',ct.c_void_p),('bytes',wt.DWORD),('handle',ct.c_void_p),('name',wt.WCHAR*256),('path',wt.WCHAR*260)]
    k=ct.WinDLL('kernel32',use_last_error=True)
    k.CreateToolhelp32Snapshot.argtypes=[wt.DWORD,wt.DWORD];k.CreateToolhelp32Snapshot.restype=wt.HANDLE
    k.Module32FirstW.argtypes=[wt.HANDLE,ct.POINTER(Entry)];k.Module32FirstW.restype=wt.BOOL
    k.OpenProcess.argtypes=[wt.DWORD,wt.BOOL,wt.DWORD];k.OpenProcess.restype=wt.HANDLE
    k.ReadProcessMemory.argtypes=[wt.HANDLE,ct.c_void_p,ct.c_void_p,ct.c_size_t,ct.POINTER(ct.c_size_t)];k.ReadProcessMemory.restype=wt.BOOL
    k.CloseHandle.argtypes=[wt.HANDLE]
    # List only our executable paths; never expose another application's data.
    script="Get-CimInstance Win32_Process -Filter \"Name='LegoBattles.exe'\" | Where-Object { $_.ExecutablePath -like '*\\sweep\\rb-sol\\*' } | Select-Object ProcessId,ExecutablePath | ConvertTo-Json -Compress"
    processes=json.loads(subprocess.check_output(['powershell.exe','-NoProfile','-Command',script],text=True))
    assert len(processes)==4
    result={}
    for row in processes:
        path=Path(row['ExecutablePath']).resolve();name=path.parent.name
        assert name in ('host','guest','third','fourth') and path==(rb/name/'LegoBattles.exe').resolve()
        assert hashlib.sha256(path.read_bytes()).digest()==hashlib.sha256(exe.read_bytes()).digest()
        text=(out/(name+'.log')).read_text(encoding='utf-8',errors='replace')
        sizes=re.findall(r'surface (\d+)x(\d+)',text);assert sizes
        width,height=map(int,sizes[-1])
        assert 256<=width<=1728 and 192<=height<=768
        assert args.width in (None,width) and args.height in (None,height)
        snap=k.CreateToolhelp32Snapshot(0x18,row['ProcessId']);entry=Entry();entry.size=ct.sizeof(entry)
        try:assert k.Module32FirstW(snap,ct.byref(entry))
        finally:k.CloseHandle(snap)
        assert Path(entry.path).resolve()==path
        handle=k.OpenProcess(0x1010,False,row['ProcessId']);assert handle
        try:
            # gpu2d.cpp: array<array<u32,1728*768>,2>, compact w*h inside
            # each fixed-capacity element; screen1 matches debug engine="B".
            # Enhanced mode can route hardware engine A to that bottom screen.
            address=entry.base+rva+1728*768*4
            count=width*height*4;data=ct.create_string_buffer(count);got=ct.c_size_t()
            assert k.ReadProcessMemory(handle,address,data,count,ct.byref(got)) and got.value==count
            raw=data.raw
            scalars={}
            for key,scalar_rva in scalar_rvas.items():
                value=ct.c_int32();got=ct.c_size_t()
                assert k.ReadProcessMemory(handle,entry.base+scalar_rva,ct.byref(value),4,ct.byref(got)) and got.value==4
                scalars[key]=value.value
            descriptor=ct.create_string_buffer(24);got=ct.c_size_t()
            assert k.ReadProcessMemory(handle,entry.base+state_rva,descriptor,24,ct.byref(got)) and got.value==24
            begin,end,cap=struct.unpack('<QQQ',descriptor.raw);assert 0<=end-begin<=65536 and end<=cap
            state=ct.create_string_buffer(end-begin);got=ct.c_size_t()
            assert k.ReadProcessMemory(handle,begin,state,end-begin,ct.byref(got)) and got.value==end-begin
            fog_cache=dict(bytes=end-begin,counts={str(v):state.raw.count(bytes([v])) for v in range(3)},
                           sha256=hashlib.sha256(state.raw).hexdigest(),bits=state.raw.hex())
        finally:k.CloseHandle(handle)
        dest=out/(args.tag+'-'+name+'-full-B.png');assert not dest.exists()
        Image.frombytes('RGBA',(width,height),raw,'raw','BGRA').convert('RGB').save(dest)
        result[name]=dict(pid=row['ProcessId'],rva=rva,width=width,height=height,sha256=hashlib.sha256(raw).hexdigest(),scalars=scalars,fog_cache=fog_cache)
    (out/(args.tag+'-readback.json')).write_text(json.dumps(result,indent=2),encoding='utf-8')
    print('Read-only full-height capture:',list(result))


if __name__=='__main__':main()
