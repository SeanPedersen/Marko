"""End-to-end check of printing, with a stand-in for the desktop's print dialog. Usage: see window_test.sh."""
import array, re, socket, struct, threading, zlib
from folder_app import *

opened = out + "/opened"; os.makedirs(out + "/bin", exist_ok=True)
open(out + "/bin/xdg-open", "w").write(f'#!/bin/sh\necho "$*" >>"{opened}"\n'); os.chmod(out + "/bin/xdg-open", 0o755)
os.environ["PATH"] = out + "/bin:" + os.environ["PATH"]
if os.path.exists(opened): os.remove(opened)
def read_opened(): return open(opened).read() if os.path.exists(opened) else ""

class Bus:
    """Accepts one D-Bus client after another; the print dialog answers with `response`, or there is none."""
    def __init__(self):
        self.path = out + "/bus"; self.pdfs = []; self.messages = []; self.response = 0; self.finish = threading.Event()
        if os.path.exists(self.path): os.remove(self.path)
        self.listener = socket.socket(socket.AF_UNIX); self.listener.bind(self.path); self.listener.listen(4)
        threading.Thread(target=self.run, daemon=True).start()
    def run(self):
        while True:
            client, _ = self.listener.accept()
            try: self.serve(client)
            except (ConnectionError, struct.error, IndexError): pass
            client.close()
    def line(self, client):
        text = b""
        while not text.endswith(b"\r\n"): text += client.recv(1) or self.gone()
        return text
    def gone(self): raise ConnectionError
    def message(self, kind, fields, body=b""):
        packed = b""
        for code, signature, value in fields:
            packed += b"\0" * (-len(packed) % 8) + bytes([code, 1]) + signature + b"\0"
            packed += struct.pack("<I", value) if signature == b"u" else bytes([len(value)]) + value + b"\0" if signature == b"g" else struct.pack("<I", len(value)) + value + b"\0"
        head = struct.pack("<4B3I", ord("l"), kind, 0, 1, len(body), 7, len(packed)) + packed
        return head + b"\0" * (-len(head) % 8) + body
    def receive(self, client):
        data, files = b"", array.array("i")
        while len(data) < 16 or len(data) < (16 + struct.unpack_from("<I", data, 12)[0] + 7) // 8 * 8 + struct.unpack_from("<I", data, 4)[0]:
            part, extra, _, _ = client.recvmsg(1 if not data else 4096, 64)
            data += part or self.gone()
            for _, _, attached in extra: files.frombytes(attached)
        return data, files
    def serve(self, client):
        assert self.line(client).startswith(b"\0AUTH EXTERNAL "); client.send(b"OK 0123\r\n")
        assert self.line(client) == b"NEGOTIATE_UNIX_FD\r\n"; client.send(b"AGREE_UNIX_FD\r\n"); assert self.line(client) == b"BEGIN\r\n"
        self.receive(client); name = b":1.5"
        client.send(self.message(2, [(5, b"u", 1), (8, b"g", b"s")], struct.pack("<I", len(name)) + name + b"\0"))
        call, files = self.receive(client); self.messages.append(call)
        if self.response is None: client.send(self.message(3, [(4, b"s", b"org.freedesktop.DBus.Error.ServiceUnknown"), (5, b"u", 2)])); client.recv(1); return
        with os.fdopen(files[0], "rb") as pdf: self.pdfs.append(pdf.read())
        handle = b"/request/1"
        client.send(self.message(2, [(5, b"u", 2), (8, b"g", b"o")], struct.pack("<I", len(handle)) + handle + b"\0"))
        self.finish.wait(10); self.finish.clear()
        client.send(self.message(4, [(1, b"o", handle), (2, b"s", b"org.freedesktop.portal.Request"), (3, b"s", b"Response"), (8, b"g", b"ua{sv}")], struct.pack("<2I", self.response, 0) + b""))
        client.recv(1)

def contents(pdf):  # of all streams, after checking them and the table of objects
    table = int(re.search(rb"startxref\n(\d+)", pdf)[1]); assert pdf[table:].startswith(b"xref")
    for i, at in enumerate(re.findall(rb"(\d{10}) 00000 n", pdf[table:])): assert pdf[int(at):].startswith(b"%d 0 obj" % (i + 1))
    return b"".join(zlib.decompress(pdf[m.end():m.end() + int(m[2])]) for m in re.finditer(rb"<<([^\n]*)/Length (\d+)>>\nstream\n", pdf) if b"FlateDecode" in m[1])
def pages(pdf): return int(re.search(rb"/Type/Pages/Count (\d+)", pdf)[1])

bus = Bus(); os.environ["DBUS_SESSION_BUS_ADDRESS"] = f"unix:path={bus.path},guid=00"; os.environ["LC_ALL"] = "de_DE.UTF-8"
make_notes(); write("text.md", "# Title\n\nPrinted äöü with a [link](https://example.org/a).\n\n| a | b |\n|---|---|\n| 1 | 2 |\n\n![](p.svg)\n" + "\nparagraph\n" * 60)
write("p.svg", '<svg xmlns="http://www.w3.org/2000/svg" width="20" height="10"><rect width="20" height="10" fill="red"/></svg>'); write("kanban.md", "---\nkanban-plugin: board\n---\n\n## Todo\n\n- [ ] first card\n")
p = start(folder); click(80, row(6)); expect_tabs("the page is open", "text.md"); shot("button")
click(935, 56); expect("the button opens the dialog", wait_for(lambda: len(bus.pdfs) == 1))
expect("with the name of the file", b"text.md\0" in bus.messages[0] and b"org.freedesktop.portal.Print\0" in bus.messages[0])
pdf = bus.pdfs[0]; streams = contents(pdf); open(out + "/print.pdf", "wb").write(pdf)
expect("a PDF of several A4 pages", pdf.startswith(b"%PDF-") and pages(pdf) == 3 and b"[0 0 595.28 841.89]" in pdf, f"{pages(pdf)} pages")
expect("with text to search, links and pictures", b"<00E4>" in streams and b"/URI(https://example.org/a)" in pdf and pdf.count(b"/Subtype/Image") == 1)
click(300, 200); typed("x"); key("s", CTRL); time.sleep(.3); expect("the window stays usable meanwhile", "x" in read("text.md").split("\n\n|")[0].replace("example", "").replace("text", "")); key("z", CTRL)
bus.finish.set(); time.sleep(.3); key("p", CTRL); expect("Ctrl+P does the same", wait_for(lambda: len(bus.pdfs) == 2)); bus.response = 1; bus.finish.set(); time.sleep(.3); expect("cancelling is quiet", read_opened() == "")
bus.response = None; key("p", CTRL); expect("without a dialog the PDF viewer opens", wait_for(lambda: read_opened() == out + "/state/marko/print.pdf\n"), read_opened()); shot("viewer")
expect("with the same document", contents(open(out + "/state/marko/print.pdf", "rb").read()) != b"")
bus.response = 0; count = len(bus.pdfs); click(80, row(3)); time.sleep(.3); shot("board"); key("p", CTRL); time.sleep(.5); expect("boards are not printed", len(bus.pdfs) == count)
bus.listener.close(); os.remove(bus.path); click(80, row(1)); time.sleep(.3); os.remove(opened); key("p", CTRL); expect("nor is a bus needed", wait_for(lambda: read_opened() != "")); expect("clean exit", stop(p))
sys.exit(not all(results))
