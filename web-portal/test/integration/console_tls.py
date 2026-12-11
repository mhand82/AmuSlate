"""Disposable TLS endpoint for the compiled console transport, bound only to loopback."""
from contextlib import contextmanager
from http.client import HTTPConnection
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import ssl
import subprocess
import sys
from tempfile import TemporaryDirectory
from threading import Thread


class ConsoleHandler(BaseHTTPRequestHandler):
    def log_message(self, *_args):
        pass

    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"]))
        chunked = False
        if self.path == "/fixture/transport":
            spec = json.loads(body)
            if "bytes" in spec and spec["bytes"] in (8192,8193):
                payload = b'"' + b"x" * (spec["bytes"] - 2) + b'"'
            elif spec.get("depth") in (12,13):
                payload = b"[" * spec["depth"] + b"0" + b"]" * spec["depth"]
            else:
                self.send_error(400)
                return
            status = 200
            chunked = spec.get("chunked", False)
        elif self.path.startswith("/rest/v1/rpc/") or self.path in (
                "/functions/v1/device-pairing", "/functions/v1/device-check-in"):
            upstream = HTTPConnection("127.0.0.1", 3107, timeout=8)
            try:
                headers = {name: self.headers[name] for name in
                           ("Content-Type","apikey","Authorization","x-device-token") if name in self.headers}
                upstream.request("POST", self.path, body, headers)
                response = upstream.getresponse()
                status, payload = response.status, response.read()
            finally:
                upstream.close()
        else:
            self.send_error(404)
            return
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Transfer-Encoding" if chunked else "Content-Length",
                         "chunked" if chunked else str(len(payload)))
        self.end_headers()
        if chunked:
            self.wfile.write(f"{len(payload):x}\r\n".encode() + payload + b"\r\n0\r\n\r\n")
        else:
            self.wfile.write(payload)


def certificate(directory, name):
    cert, key = directory / (name + ".pem"), directory / (name + ".key")
    subprocess.run(["openssl","req","-x509","-newkey","rsa:2048","-nodes","-days","1",
                    "-subj","/CN=" + name,"-addext","subjectAltName=IP:127.0.0.1",
                    "-keyout",key,"-out",cert], check=True, capture_output=True)
    return cert, key


@contextmanager
def console_tls(binary):
    with TemporaryDirectory() as tmp:
        directory = Path(tmp)
        trusted, key = certificate(directory, "Amuslate loopback")
        unrelated, _ = certificate(directory, "Unrelated fixture")
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        tls.load_cert_chain(trusted, key)
        with ThreadingHTTPServer(("127.0.0.1",3108), ConsoleHandler) as server:
            server.socket = tls.wrap_socket(server.socket, server_side=True)
            thread = Thread(target=server.serve_forever, daemon=True)
            thread.start()
            try:
                def probe(spec, cert=trusted):
                    result = subprocess.run([binary,"--transport"], input=json.dumps(spec), text=True,
                                            env={**os.environ, "AMUSLATE_TEST_CA": str(cert)},
                                            capture_output=True, check=True, timeout=12)
                    return json.loads(result.stdout)
                for chunked in (False,True):
                    assert probe({"bytes":8192,"chunked":chunked}) == {"accepted":True,"status":200}
                    assert probe({"bytes":8193,"chunked":chunked}) == {"accepted":False,"status":200}
                assert probe({"depth":12})["accepted"]
                assert not probe({"depth":13})["accepted"]
                assert probe({"depth":12}, unrelated) == {"accepted":False,"status":-1}
                yield {**os.environ, "AMUSLATE_TEST_CA": str(trusted)}
            finally:
                server.shutdown()
                thread.join()


if __name__ == "__main__":
    with console_tls(Path(sys.argv[1]).resolve()):
        print("Certificate checks, 8192-byte bounds and JSON depth passed.")
