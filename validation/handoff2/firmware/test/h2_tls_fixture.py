"""Disposable HTTPS fixture for the ESP32 transport and memory bench."""

import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import ssl
from threading import Thread
from urllib.error import URLError
from urllib.request import urlopen


class FixtureHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        sizes = {"/bounded": 4096, "/overflow": 4097}
        size = sizes.get(self.path)
        if size is None:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(size))
        self.end_headers()
        self.wfile.write(b"x" * size)

    def log_message(self, format, *args):
        pass


def self_test(server, certificate):
    worker = Thread(target=server.serve_forever, daemon=True)
    worker.start()
    try:
        port = server.server_port
        trusted = ssl.create_default_context(cafile=certificate)
        for path, size in (("bounded", 4096), ("overflow", 4097)):
            with urlopen(f"https://localhost:{port}/{path}", context=trusted, timeout=5) as reply:
                assert reply.read() == b"x" * size
        try:
            urlopen(f"https://127.0.0.1:{port}/bounded", context=trusted, timeout=5)
        except URLError as error:
            assert isinstance(error.reason, ssl.SSLCertVerificationError)
        else:
            raise AssertionError("Certificate unexpectedly accepted for a different hostname")
        print("H2_TLS_FIXTURE_SELF_TEST_PASS")
    finally:
        server.shutdown()
        worker.join()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bind", default="127.0.0.1")
    parser.add_argument("--port", default=3443, type=int)
    parser.add_argument("--cert", required=True)
    parser.add_argument("--key", required=True)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.minimum_version = ssl.TLSVersion.TLSv1_2
    context.load_cert_chain(args.cert, args.key)
    with ThreadingHTTPServer((args.bind, args.port), FixtureHandler) as server:
        server.socket = context.wrap_socket(server.socket, server_side=True)
        if args.self_test:
            self_test(server, args.cert)
        else:
            print(f"Disposable TLS fixture listening on {args.bind}:{server.server_port}", flush=True)
            server.serve_forever()


if __name__ == "__main__":
    main()
