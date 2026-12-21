"""Build a self-contained Reader book using the firmware's pagination engine."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_FONT = ROOT/"build/fonts/font.bin"
CORE = ROOT/"firmware/Reader"


def book_parts(data):
    """Return the stable USB book payload, optional chapter table and original TXT size."""
    view=memoryview(data)
    if len(view)<24: raise ValueError("Truncated prepared book")
    table=None
    if view[-16:-12]==b"RB02":
        _,base,n,crc=struct.unpack_from("<4s3I",view,len(view)-16)
        if base<24 or n<16 or base+n+16!=len(view) or zlib.crc32(view[-16:-4])!=crc:
            raise ValueError("Invalid prepared directory footer")
        table=view[base:base+n]
        view=view[:base]
    magic,size,identity,idx,_,check=struct.unpack_from("<4s5I",view,len(view)-24)
    if (magic!=b"RB01" or not size or idx<32 or size+idx+4*((size+4095)//4096)+24!=len(view)
            or zlib.crc32(view[-24:-4])!=check):
        raise ValueError("Invalid prepared book")
    if table is not None:
        pages,chapters=struct.unpack_from("<2I",view,size+16)
        heads=view[size+32+4*pages:size+idx]
        h=struct.unpack_from("<4s3I",table)
        if (idx!=32+4*pages+8*chapters or len(table)!=16+4*chapters or
                h!=(b"TOC1",identity,zlib.crc32(heads),zlib.crc32(table[16:]))):
            raise ValueError("Chapter table does not match this book")
    return view,table,size


def indexer():
    sources = [CORE/name for name in ("host.cpp","volume.cpp","storage.cpp","navigation.cpp")]
    metrics = ROOT/"libraries/TxtLayoutMetrics/src"
    digest = hashlib.sha256()
    for path in [*sources,CORE/"navigation.h",CORE/"library.h",metrics/"TxtLayoutMetrics.h"]:
        digest.update(path.read_bytes())
    cache = ROOT/"build/reader_tools"
    cache.mkdir(parents=True,exist_ok=True)
    engine = cache/("reader-"+digest.hexdigest()[:20]+(".exe" if os.name=="nt" else ""))
    if engine.is_file(): return engine
    compiler = os.environ.get("CXX") or shutil.which("g++") or "g++"
    with tempfile.TemporaryDirectory(dir=cache) as tmp:
        exe = Path(tmp)/engine.name
        flags = ["-static"] if os.name=="nt" else []
        subprocess.run([compiler,"-std=c++14","-O2",*flags,"-I"+str(metrics),*sources,"-o",exe],check=True)
        if not engine.exists(): os.replace(exe,engine)
    return engine


def legacy_table(book,font,engine=None):
    """Prepare chapter numbers on the PC even when importing an older RB01 file directly."""
    with tempfile.TemporaryDirectory() as tmp:
        name=str(book.resolve())[:-len(".rbook")]
        subprocess.run([engine or indexer(),"--toc"],input=f"{name}\n{font.resolve()}\n{tmp}\n",
                       encoding="utf-8",check=True)
        tables=list(Path(tmp).glob("*.toc"))
        if tables: return tables[0].read_bytes()
        # A book with no recognised headings already opens an empty directory immediately.
        return None


def prepare(book,font,destination,engine=None):
    if book.suffix.lower()!=".txt" or not 0<book.stat().st_size<0x80000000:
        raise ValueError(f"Expected nonempty UTF-8 TXT under 2 GiB: {book}")
    destination.mkdir(parents=True,exist_ok=True)
    final = destination/(book.name+".rbook")
    with tempfile.TemporaryDirectory(dir=destination) as tmp:
        folder = Path(tmp).resolve()
        packed = folder/"book.bin"
        block_crc = bytearray()
        identity = 0
        with book.open("rb") as source, packed.open("wb") as target:
            while block:=source.read(4096):
                block_crc.extend(struct.pack("<I",zlib.crc32(block)))
                identity=zlib.crc32(block,identity)
                target.write(block)
        size=packed.stat().st_size
        subprocess.run([engine or indexer(),"--index"],input=f"{packed}\n{font.resolve()}\n{folder}\n",
                       encoding="utf-8",check=True)
        index,=folder.glob("*.idx")
        data=index.read_bytes()
        magic,book_crc,source_bytes,_,pages,chapters,_,_=struct.unpack_from("<4s7I",data)
        if (magic,book_crc,source_bytes)!=(b"RI01",identity,size):
            raise ValueError("Native index does not describe the packed text")
        footer=struct.pack("<4s4I",b"RB01",size,identity,len(data),zlib.crc32(block_crc))
        table=next(folder.glob("*.toc")).read_bytes() if chapters else struct.pack("<4s3I",b"TOC1",identity,0,0)
        with packed.open("ab") as target:
            target.write(data)
            target.write(block_crc)
            target.write(footer+struct.pack("<I",zlib.crc32(footer)))
            tail=struct.pack("<4s2I",b"RB02",target.tell(),len(table))
            target.write(table)
            target.write(tail+struct.pack("<I",zlib.crc32(tail)))
        if packed.stat().st_size>0x7fffffff: raise ValueError("Prepared file exceeds device limit")
        os.replace(packed,final)
    print(f"{book.name}: {pages} pages, {chapters} chapter entries, {final.stat().st_size-size} index bytes",flush=True)
    return final


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("books",type=Path,nargs="+")
    parser.add_argument("--font",type=Path,default=DEFAULT_FONT)
    parser.add_argument("--output",type=Path,required=True)
    args=parser.parse_args()
    for book in args.books: prepare(book,args.font,args.output)
