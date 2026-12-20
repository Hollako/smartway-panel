"""Create a signed SmartWay Gen 1 release for the HA update endpoint."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
from base64 import b64encode

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec

ROOT = Path(__file__).resolve().parent
KEY_PATH = ROOT / "release-keys" / "smartway-ota.pem"
PUBLIC_PATH = ROOT / "firmware" / "ota_public_key.h"
HA_PUBLIC_PATH = ROOT / "custom_components" / "smartway_esp32_panel" / "ota_public_key.pem"

def key_material(initialize):
    if initialize:
        KEY_PATH.parent.mkdir(exist_ok=True)
        key = ec.generate_private_key(ec.SECP256R1())
        private = key.private_bytes(serialization.Encoding.PEM,
            serialization.PrivateFormat.PKCS8, serialization.NoEncryption())
        descriptor = os.open(KEY_PATH, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(descriptor, "wb") as stream:
            stream.write(private)
    else:
        key = serialization.load_pem_private_key(KEY_PATH.read_bytes(), password=None)
    return key

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--initialize-key", action="store_true")
    parser.add_argument("--binary", type=Path)
    parser.add_argument("--sequence", type=int)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.initialize_key:
        key = key_material(True)
        pem = key.public_key().public_bytes(serialization.Encoding.PEM,
                                          serialization.PublicFormat.SubjectPublicKeyInfo)
        lines = "\n".join(json.dumps(line) for line in pem.decode("ascii").splitlines(keepends=True))
        PUBLIC_PATH.write_text(f"#pragma once\nstatic const char ota_public_key[] =\n{lines};\n", encoding="ascii")
        HA_PUBLIC_PATH.write_bytes(pem)
        return
    if not args.binary or not args.output or not args.sequence or not 1 <= args.sequence <= 2**31 - 1:
        parser.error("Supply a binary, output directory, and positive sequence")
    image = args.binary.read_bytes()
    # ESP32-S3 app descriptor starts after the image and first segment headers.
    if (len(image) < 512 or image[0] != 0xe9 or image[12:14] != b"\x09\x00"
        or image[32:36] != b"\x32\x54\xcd\xab"):
        parser.error("Expected an ESP32-S3 ESP-IDF application image")
    version = image[48:80].split(b"\0", 1)[0]
    project = image[80:112].split(b"\0", 1)[0]
    if project != b"smartway_sm43p_g1" or version != f"smartway-{args.sequence}".encode("ascii"):
        parser.error("The image project and embedded version must match the release")
    digest = sha256(image).hexdigest()
    message = f"smartway_sm43p_g1\n{args.sequence}\n{len(image)}\n{digest}\n".encode("ascii")
    signature = key_material(False).sign(message, ec.ECDSA(hashes.SHA256()))
    args.output.mkdir(parents=True, exist_ok=True)
    binary_path = args.output / f"{digest}.bin"
    tmp_binary = args.output / "image.tmp"
    tmp_binary.write_bytes(image)
    tmp_binary.replace(binary_path)
    manifest = dict(sequence=args.sequence,size=len(image),sha256=digest,
                    signature=b64encode(signature).decode("ascii"))
    tmp_manifest = args.output / "release.tmp"
    tmp_manifest.write_text(json.dumps(manifest), encoding="ascii")
    tmp_manifest.replace(args.output / "release.json")

if __name__ == "__main__":
    main()
