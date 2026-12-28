"""Darwin CPU read-only range benchmark. No inference or runtime hooks."""
import threading, argparse, concurrent.futures as futures, ctypes as ct, fcntl, hashlib, json
import mmap, os, re, shutil, stat, subprocess, time
from collections import deque
from pathlib import Path

def require(value, reason):
    if not value: raise RuntimeError(reason)

class Usage(ct.Structure):
    _fields_=[('uuid',ct.c_uint8*16),('counts',ct.c_uint64*18)]

def usage():
    info=Usage()
    require(lib.proc_pid_rusage(os.getpid(),2,ct.byref(info))==0,'task counters')
    return info.counts[6],info.counts[16],info.counts[17]

def sample(root):
    data=subprocess.check_output(['/usr/bin/vm_stat'],text=True,timeout=3)
    counts={k:int(v) for k,v in re.findall(r'^([^:]+):\s+(\d+)\.',data,re.M)}
    pressure=subprocess.check_output(['/usr/bin/memory_pressure','-Q'],text=True,timeout=3)
    free=int(re.search(r'free percentage:\s*(\d+)%',pressure)[1])
    disk=shutil.disk_usage(root)
    ram=sum(counts[k] for k in ['Anonymous pages','Pages wired down','Pages occupied by compressor'])*mmap.PAGESIZE*100/memory
    return ram,free,disk.free*100/disk.total,counts['Swapouts']*mmap.PAGESIZE

def guard(start,admit=False):
    ram,free,disk,swap=sample(args.file.parent)
    require(0<ram<(63 if admit else 81) and 16.5<free<=100 and disk>=22,'headroom')
    # Entire short sweep capped below even the rolling limit.
    require(0<=swap-start<172*1048576,'swap')
    return ram,free,disk,swap-start

def transfer(data):
    # Independent host staging. Completion is required before owner retirement.
    target=bytearray(data)
    return hashlib.sha256(target).digest(),usage()[0]

def read_alias(data):
    with memoryview(data) as alias:
        return hashlib.sha256(alias).digest()

def copy_window(fd,offset,count):
    delta=offset%mmap.PAGESIZE
    with mmap.mmap(fd,delta+count,flags=mmap.MAP_PRIVATE,prot=mmap.PROT_READ,offset=offset-delta) as source:
        with memoryview(source)[delta:] as view:
            owner=bytearray(view)
            peak=usage()[0]
    return owner,peak

def run(fd,slots,mode):
    begin,rd,wr=usage()
    peak=begin
    source_ns=drain_ns=0
    t=time.perf_counter_ns()
    digest=hashlib.sha256()
    pending=deque()
    step=256*1024
    offset=args.offset
    length=args.length
    def consume():
        nonlocal peak,drain_ns
        stamp=time.perf_counter_ns()
        owner,reader,upload=pending.popleft()
        digest.update(owner)
        expected=reader.result()
        actual,rss=upload.result()
        require(expected==actual==hashlib.sha256(owner).digest(),'alias or staging mismatch')
        peak=max(peak,rss,usage()[0])
        if isinstance(owner,memoryview): owner.release()
        drain_ns+=time.perf_counter_ns()-stamp
    with futures.ThreadPoolExecutor(max_workers=2) as pool:
        full=mmap.mmap(fd,0,flags=mmap.MAP_PRIVATE,prot=mmap.PROT_READ) if mode=='direct' else None
        try:
            for pos in range(offset,offset+length,step):
                if len(pending)==slots: consume()
                stamp=time.perf_counter_ns()
                count=min(step,offset+length-pos)
                if mode=='direct':
                    owner=memoryview(full)[pos:pos+count]
                elif mode=='pread':
                    owner=os.pread(fd,count,pos)
                    require(len(owner)==count,'short read')
                else:
                    owner,rss=copy_window(fd,pos,count)
                    peak=max(peak,rss)
                source_ns+=time.perf_counter_ns()-stamp
                pending.append((owner,pool.submit(read_alias,owner),pool.submit(transfer,owner)))
                del owner
            while pending: consume()
        finally:
            if full is not None:
                pool.shutdown(wait=True)
                pending.clear()
                full.close()
    elapsed=(time.perf_counter_ns()-t)/1e9
    end,r,w=usage()
    return dict(mode=mode,slots=slots,seconds=elapsed,logical_bytes=length,
        logical_MiBs=length/elapsed/1048576,disk_read=r-rd,disk_write=w-wr,
        disk_MiBs=(r-rd)/elapsed/1048576,peak_rss_delta=max(peak,end)-begin,
        source_ns=source_ns,drain_ns=drain_ns,peak_rss=max(peak,end),sha256=digest.hexdigest())

def main():
    with args.lock.open('rb') as lock,args.file.open('rb') as src:
        fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
        fd=src.fileno()
        initial=os.fstat(fd)
        require(stat.S_ISREG(initial.st_mode) and args.offset>=0 and 0<args.length<=32*1048576 and args.offset+args.length<=initial.st_size,'range')
        start=sample(args.file.parent)[3]
        guard(start,True)
        expected=None
        for round_id,order in enumerate([[0],[1,2,4],[2,4,1],[4,1,2]]):
            for slots in order:
                for mode in (['pread','direct'] if not slots else ['window']):
                    before=guard(start,True)
                    samples=[before]
                    stop=threading.Event()
                    def monitor():
                        while not stop.wait(.15):
                            try: samples.append(guard(start))
                            except BaseException: os._exit(75)
                    watcher=threading.Thread(target=monitor)
                    watcher.start()
                    try: result=run(fd,slots or 1,mode)
                    finally:
                        stop.set()
                        watcher.join()
                    after=guard(start)
                    current=os.fstat(fd)
                    require((initial.st_size,initial.st_mtime_ns,initial.st_ctime_ns)==(current.st_size,current.st_mtime_ns,current.st_ctime_ns),'source changed')
                    if expected is None: expected=result['sha256']
                    require(result['sha256']==expected,'output mismatch')
                    print(json.dumps(dict(result,round=round_id,ram_peak_sample=max(x[0] for x in samples+[after]),pressure_min=min(x[1] for x in samples+[after]),swap_growth=after[3])),flush=True)
if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('file',type=Path)
    parser.add_argument('lock',type=Path)
    parser.add_argument('offset',type=int)
    parser.add_argument('length',type=int)
    parser.add_argument('--physical-bytes',type=int,required=True)
    args=parser.parse_args()
    lib=ct.CDLL('/usr/lib/libproc.dylib')
    memory=args.physical_bytes
    require(memory>0,'physical memory')
    main()
