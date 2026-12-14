"""Maak een schermafdruk van het muurdisplay en bewaar die als PNG.

Gebruik:
    python schermafdruk.py <ip> <uitvoer.png> [scherm] [--nacht]

scherm is een van: Klok, Overzicht, Energie, Weer, Melding. Zonder scherm
wordt het huidige beeld vastgelegd.

Werkt met de testhulpmiddelen in muur.yaml: de keuzelijst "Scherm", de knop
"Schermafdruk maken" en het adres /schermafdruk. Alleen de standaardbibliotheek
is nodig.
"""
import struct
import sys
import time
import urllib.parse
import urllib.request
import zlib


def post(ip, pad):
    req = urllib.request.Request(f"http://{ip}/{pad}", data=b"", method="POST")
    with urllib.request.urlopen(req, timeout=10) as r:
        return r.status


def png(pad, breedte, hoogte, rgb):
    def blok(soort, inhoud):
        deel = soort + inhoud
        return struct.pack(">I", len(inhoud)) + deel + struct.pack(">I", zlib.crc32(deel))

    regels = b"".join(b"\x00" + rgb[y * breedte * 3:(y + 1) * breedte * 3] for y in range(hoogte))
    with open(pad, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(blok(b"IHDR", struct.pack(">IIBBBBB", breedte, hoogte, 8, 2, 0, 0, 0)))
        f.write(blok(b"IDAT", zlib.compress(regels, 6)))
        f.write(blok(b"IEND", b""))


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if len(args) < 2:
        print(__doc__)
        return 1
    ip, uit = args[0], args[1]
    naam = lambda n: urllib.parse.quote(n)
    if "--nacht" in sys.argv:
        post(ip, f"switch/{naam('Nachtstand testen')}/turn_on")
    if len(args) > 2:
        post(ip, f"select/{naam('Scherm')}/set?option={naam(args[2])}")
    time.sleep(2.5 if "--nacht" in sys.argv else 1.2)
    post(ip, f"button/{naam('Schermafdruk maken')}/press")
    time.sleep(1.5)
    with urllib.request.urlopen(f"http://{ip}/schermafdruk", timeout=30) as r:
        b = int(r.headers["X-Breedte"])
        h = int(r.headers["X-Hoogte"])
        regel = int(r.headers["X-Regel"])
        ruw = r.read()
    if "--nacht" in sys.argv:
        post(ip, f"switch/{naam('Nachtstand testen')}/turn_off")
    rgb = bytearray(b * h * 3)
    i = 0
    for y in range(h):
        rij = ruw[y * regel:y * regel + b * 2]
        for x in range(b):
            v = rij[2 * x] | (rij[2 * x + 1] << 8)
            rgb[i] = ((v >> 11) & 0x1F) * 255 // 31
            rgb[i + 1] = ((v >> 5) & 0x3F) * 255 // 63
            rgb[i + 2] = (v & 0x1F) * 255 // 31
            i += 3
    png(uit, b, h, bytes(rgb))
    print(f"{uit}: {b}x{h}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
