"""Import additional UTF-8 novels through the existing UART, without resetting the board."""
import argparse
import hashlib
import time
import tempfile
import zlib
from pathlib import Path

import serial
from prepare_reader_book import DEFAULT_FONT, book_parts, legacy_table, prepare
from reader_font_index import compact_index


def connect(name):
    port=serial.Serial()
    port.port=name
    port.baudrate=115200
    port.timeout=.25
    port.write_timeout=4
    port.dtr=port.rts=False
    port.open()
    return port


def command(port, text):
    port.write(text.encode("ascii")+b"\n")
    port.flush()


def answer(port, timeout=8):
    deadline=time.monotonic()+timeout
    while time.monotonic()<deadline:
        line=port.readline().strip()
        if line.startswith(b"[READER IMPORT]"): print(line.decode("ascii"),flush=True)
        if line.startswith(b"[BOOKS] "):
            return line[8:].decode("ascii")
        if b"STOP]" in line or b"panic" in line.lower():
            raise RuntimeError(line)
    raise TimeoutError("USB book importer did not reply")


def synchronize(port):
    for speed in (115200,460800):
        port.baudrate=speed
        port.reset_input_buffer()
        command(port,"\nHELLO")
        # A leading newline can elicit ERROR; it also terminates any partial prior line.
        for _ in range(3):
            try:
                if answer(port,1)=="READY":
                    if speed!=460800:
                        command(port,"SPEED 460800")
                        if answer(port)!="SWITCH": raise RuntimeError("speed change refused")
                        time.sleep(.12)
                        port.baudrate=460800
                    command(port,"HELLO")
                    if answer(port)!="READY": raise RuntimeError("baud verification failed")
                    return
            except TimeoutError:
                break
    raise RuntimeError("board is not in the cold-start USB import screen")


def transfer(port,data,kind,name,label,suffix=""):
    digest=hashlib.sha256(data).hexdigest()
    command(port,f"BEGIN {kind} {len(data)} {digest} {name}{suffix}")
    response=answer(port,300)
    if response=="EXISTS "+digest:
        print(f"{label}: already verified",flush=True)
        return
    fields=response.split()
    if len(fields)!=3 or fields[0]!="AT": raise RuntimeError("open refused: "+response)
    offset=int(fields[1])
    if not 0<=offset<=len(data) or hashlib.sha256(data[:offset]).hexdigest()!=fields[2]:
        raise RuntimeError("staged prefix does not match the source")
    print(f"{label}: {offset}/{len(data)}",flush=True)
    while offset<len(data):
        piece=data[offset:offset+8192]
        packed=zlib.compress(piece,6)
        command(port,f"DATA {offset} {len(piece)} {len(packed)} {zlib.crc32(piece):08x}")
        if answer(port)!="SEND": raise RuntimeError("chunk refused")
        port.write(packed)
        port.flush()
        last=offset
        offset+=len(piece)
        ack=answer(port,20)
        if ack!=f"ACK {offset}": raise RuntimeError("unexpected acknowledgement: "+ack)
        if offset//1048576!=last//1048576:
            print(f"{label}: {offset}/{len(data)}",flush=True)
    command(port,"END")
    if answer(port,300)!="SAVED "+digest: raise RuntimeError("card readback failed")
    print(f"{label}: SD SHA-256 {digest}",flush=True)


def send(port,path,font=False,book_font=DEFAULT_FONT):
    if font:
        return send_font(port,path)
    data=path.read_bytes()
    if not path.name.endswith(".rbook"):
        return transfer(port,data,"B",path.name.encode().hex(),path.name)
    book,table,size=book_parts(data)
    name=path.name[:-6].encode().hex()
    transfer(port,book,"P",name,path.name," "+hashlib.sha256(book[:size]).hexdigest())
    command(port,"CAPS TOC")
    capability=answer(port)
    if capability=="TOC1":
        if table is None: table=legacy_table(path,book_font)
        if table is not None: transfer(port,table,"T",name,path.name+" (chapter numbers)")
    elif capability=="ERROR": print("Earlier firmware: imported the compatible RB01 book.",flush=True)
    else: raise RuntimeError("Unexpected chapter-table capability: "+capability)


def send_font(port,path,kai=False):
    data=path.read_bytes()
    transfer(port,data,"K" if kai else "F","-",path.name)
    command(port,"CAPS FONTINDEX")
    capability=answer(port)
    if capability=="ERROR": return  # Older Reader loads RF02 directly.
    if capability!="RFI1": raise RuntimeError("Unexpected font-index capability: "+capability)
    packed=compact_index(data)
    if packed is not None:
        transfer(port,packed,"J" if kai else "I","-",path.name+".rfi")


def start(port):
    command(port,"SPEED 115200")
    if answer(port)!="SWITCH": raise RuntimeError("console speed not restored")
    time.sleep(.12)
    port.baudrate=115200
    command(port,"GO")
    if answer(port)!="START": raise RuntimeError("reader did not accept files")
    deadline=time.monotonic()+120
    while time.monotonic()<deadline:
        line=port.readline()
        if line:
            print(line.decode(errors="replace").strip(),flush=True)
        if b"[READER READY]" in line: return
        if b"[READER STOP]" in line or b"panic" in line.lower(): raise RuntimeError(line)
    raise TimeoutError("reader has not reported the shelf")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port",required=True)
    parser.add_argument("--font",type=Path)
    parser.add_argument("--kai-font",type=Path,help="add the shared, spacing-matched Kai body font")
    parser.add_argument("books",nargs="*",type=Path)
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        books=[book if book.name.endswith(".rbook") else prepare(book,args.font or DEFAULT_FONT,Path(tmp)/str(i))
               for i,book in enumerate(args.books)]
        with connect(args.port) as board:
            synchronize(board)
            if books:
                command(board,"CAPS")
                capability=answer(board)
                if capability=="ERROR" and all(p.suffix.lower()==".txt" for p in args.books):
                    print("Earlier reader firmware: importing the original TXT files.",flush=True)
                    books=args.books
                elif capability!="PREPARED RB01":
                    raise RuntimeError("This firmware cannot import prepared books")
            if args.font: send_font(board,args.font)
            if args.kai_font: send_font(board,args.kai_font,True)
            for book in books: send(board,book,book_font=args.font or DEFAULT_FONT)
            start(board)
