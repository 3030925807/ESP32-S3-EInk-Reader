"""Download verified upstream font inputs into the ignored build directory."""
import hashlib
from pathlib import Path
from urllib.request import urlopen

DEST = Path(__file__).resolve().parents[1] / "build/fonts"
FILES = {
    "NotoSansSC.ttf": (
        "https://raw.githubusercontent.com/google/fonts/2894aab31764f10f29c421bdfd2340d3b382d384/ofl/notosanssc/NotoSansSC%5Bwght%5D.ttf",
        "a3041811a78c361b1de50f953c805e0244951c21c5bd412f7232ef0d899af0da"),
    "LXGWWenKai-Regular.ttf": (
        "https://github.com/lxgw/LxgwWenKai/releases/download/v1.520/LXGWWenKai-Regular.ttf",
        "8d6ba638ac9553413354cfaab97637c1cd778444e259441ea1e5f8fb2c697fba"),
}


def fetch():
    DEST.mkdir(parents=True, exist_ok=True)
    for name, (url, digest) in FILES.items():
        path = DEST / name
        if path.exists():
            data = path.read_bytes()
        else:
            with urlopen(url, timeout=90) as response:
                data = response.read(24 * 1024 * 1024)
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f"Check the source or local file for {name}, SHA-256 mismatch")
        if not path.exists():
            path.write_bytes(data)
        print(name, digest)


if __name__ == "__main__":
    fetch()
