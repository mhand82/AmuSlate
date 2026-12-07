"""Sign development ESP32 artifacts with a disposable key and check flash fit."""

import argparse
from pathlib import Path
import subprocess
import sys
import tempfile


FIT_TOOL = Path(__file__).resolve().parents[1] / "scripts" / "h2_secure_image_fit.py"
APP_PAGE_BYTES = 65536


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--espsecure", required=True)
    parser.add_argument("--bootloader", type=Path, required=True)
    parser.add_argument("--application", type=Path, required=True)
    args = parser.parse_args()

    with tempfile.TemporaryDirectory(prefix="amuslate-signing-fixture-") as directory:
        work = Path(directory)
        private = work / "ephemeral.pem"
        public = work / "public.pem"
        subprocess.run(
            [args.espsecure, "generate_signing_key", "--version", "2", str(private)], check=True
        )
        subprocess.run(
            ["openssl", "pkey", "-in", str(private), "-pubout", "-out", str(public)], check=True
        )

        def sign(source, output):
            subprocess.run(
                [args.espsecure, "sign_data", "--version", "2", "--keyfile", str(private),
                 "--output", str(output), str(source)],
                check=True,
            )

        def verify(image, **options):
            return subprocess.run(
                [args.espsecure, "verify_signature", "--version", "2", "--keyfile", str(public), str(image)],
                **options,
            )

        app_data = args.application.read_bytes()
        padded_app = work / "padded-app.bin"
        padded_app.write_bytes(app_data + b"\xff" * (-len(app_data) % APP_PAGE_BYTES))
        signed_boot = work / "signed-boot.bin"
        signed_app = work / "signed-app.bin"
        sign(args.bootloader, signed_boot)
        sign(padded_app, signed_app)
        verify(signed_boot, check=True)
        verify(signed_app, check=True)
        subprocess.run(
            [sys.executable, str(FIT_TOOL), "--bootloader", str(signed_boot),
             "--application", str(signed_app)],
            check=True,
        )

        modified = bytearray(signed_app.read_bytes())
        modified[256] ^= 1
        signed_app.write_bytes(modified)
        if verify(signed_app, capture_output=True).returncode == 0:
            raise AssertionError("Modified application unexpectedly passed signature verification")
        print("H2_EPHEMERAL_SIGNED_IMAGE_FIT_PASS")


if __name__ == "__main__":
    main()
