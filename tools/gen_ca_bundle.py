"""Generate the TLS root certificate bundle for the mail client.

Reads the Mozilla CA list shipped with the Python package ``certifi`` (local,
no download) and writes it in the ESP-IDF ``esp_crt_bundle`` format used by
``arduino_esp_crt_bundle_set()``:

    uint16 big-endian  number of certificates
    per certificate, sorted by DER subject name:
        uint16 BE name length, uint16 BE public key length,
        DER subject name, DER SubjectPublicKeyInfo

Usage:  python tools/gen_ca_bundle.py            (writes src/mail/x509_crt_bundle.bin)
The certificate data is licensed MPL-2.0 (Mozilla CA program via certifi).
"""
import pathlib
import struct
import sys

import certifi
from cryptography import x509
from cryptography.hazmat.primitives import serialization

OUT = pathlib.Path(__file__).resolve().parent.parent / 'src' / 'mail' / 'x509_crt_bundle.bin'


def main() -> int:
    pem = pathlib.Path(certifi.where()).read_bytes()
    certs = x509.load_pem_x509_certificates(pem)
    entries = []
    for c in certs:
        name = c.subject.public_bytes()
        key = c.public_key().public_bytes(serialization.Encoding.DER,
                                          serialization.PublicFormat.SubjectPublicKeyInfo)
        entries.append((name, key))
    entries.sort(key=lambda e: e[0])
    out = bytearray(struct.pack('>H', len(entries)))
    for name, key in entries:
        out += struct.pack('>HH', len(name), len(key)) + name + key
    OUT.write_bytes(out)
    print(f'{len(entries)} certificates, {len(out)} bytes -> {OUT} (certifi {certifi.__version__})')
    return 0


if __name__ == '__main__':
    sys.exit(main())
