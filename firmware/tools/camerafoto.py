"""Haal een foto op van de camera van het bord, zonder Home Assistant.

Gebruik (vanuit firmware/, met de Python uit .venv):
    .venv\\Scripts\\python tools\\camerafoto.py <ip-of-naam> foto.jpg [aantal]

Leest de API-sleutel uit secrets.yaml (api_encryption_key).
Met aantal > 1 worden foto.jpg, foto-2.jpg, ... gemaakt (enkele seconden ertussen).
"""
import asyncio
import pathlib
import sys

from aioesphomeapi import APIClient, CameraState

HIER = pathlib.Path(__file__).resolve().parent.parent


def lees_sleutel() -> str:
    for regel in (HIER / "secrets.yaml").read_text(encoding="utf-8").splitlines():
        if regel.startswith("api_encryption_key:"):
            return regel.split(":", 1)[1].strip().strip('"').strip("'")
    raise SystemExit("api_encryption_key niet gevonden in secrets.yaml")


async def main(host: str, uit: str, aantal: int) -> None:
    client = APIClient(host, 6053, None, noise_psk=lees_sleutel())
    await client.connect(login=True)
    beelden: asyncio.Queue[bytes] = asyncio.Queue()

    def bij_status(state) -> None:
        if isinstance(state, CameraState) and state.data:
            beelden.put_nowait(state.data)

    client.subscribe_states(bij_status)
    pad = pathlib.Path(uit)
    try:
        for i in range(aantal):
            client.request_single_image()
            data = await asyncio.wait_for(beelden.get(), timeout=30)
            doel = pad if i == 0 else pad.with_name(f"{pad.stem}-{i + 1}{pad.suffix}")
            doel.write_bytes(data)
            print(f"{doel}: {len(data)} bytes")
            if i + 1 < aantal:
                await asyncio.sleep(3)
    finally:
        await client.disconnect()


if __name__ == "__main__":
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    asyncio.run(main(sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 1))
