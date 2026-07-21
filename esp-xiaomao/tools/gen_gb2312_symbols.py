#!/usr/bin/env python3
"""Export GB2312 level-1+2 hanzi + ASCII punctuation for lv_font_conv --symbols."""
import sys

def gb2312_chars():
    out = []
    seen = set()
    # GB2312 94 qu  x 94 wei (levels 1+2: qu 16-87)
    for q in range(16, 88):
        for w in range(1, 95):
            raw = bytes([q + 0xA0, w + 0xA0])
            try:
                ch = raw.decode("gb2312")
            except UnicodeDecodeError:
                continue
            if ch in seen:
                continue
            seen.add(ch)
            out.append(ch)
    return out

def main():
    path = sys.argv[1] if len(sys.argv) > 1 else "gb2312_symbols.txt"
    extra = "（），。、！？…—·"
    chars = extra + "".join(gb2312_chars())
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(chars)
    print(f"Wrote {len(chars)} chars to {path}")

if __name__ == "__main__":
    main()
