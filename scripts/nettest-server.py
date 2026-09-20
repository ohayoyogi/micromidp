#!/usr/bin/env python3
#
# The other end of content/nettest. HTTP on 127.0.0.1:8080, nothing else.
#
#   python3 scripts/nettest-server.py &
#
# WHY A SERVER IN THE REPOSITORY
#
# content/nettest has to be runnable on a board in a room with no internet, and on a CI
# runner with no egress. A test that reaches out to some host on the internet fails for
# reasons that have nothing to do with this project -- DNS, a proxy, someone else's
# outage -- and a network test that cannot tell "our socket layer is a stub" from "the
# wifi is down" is not worth running.
#
# It logs every request, which is the half that the MIDlet cannot report: if a connection
# arrives here and the MIDlet still says it failed, the fault is on the way back, and that
# is a different bug from never connecting at all.
#
# DELIBERATELY NOT http.server's default handler: that one serves the working directory,
# which is a repository, over the network. The routes are fixed and the bodies are inline.
#
import argparse
import socket
import struct
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer

ROUTES = {
    # Short enough to fit the MIDlet's 64-byte read and to be recognised on a small screen.
    "/hello.txt": (200, "text/plain", b"hello from nettest\n"),
    "/empty.txt": (200, "text/plain", b""),
    # A response code other than 200, and one in the 4xx range, have to survive the trip.
    "/teapot": (418, "text/plain", b"teapot\n"),
    "/missing": (404, "text/plain", b"not here\n"),
    "/boom": (500, "text/plain", b"server said no\n"),
    # Every byte value, to catch a path that treats the body as text. 0x00 and 0x0a are
    # the ones that break first.
    "/binary": (200, "application/octet-stream", bytes(range(256))),
}

# Sent without a Content-Length, in chunks, because MIDP's HTTP has a separate code path
# for that and a server that always sends a length never exercises it.
CHUNKED_BODY = [b"first-", b"second-", b"third"]

# Echoed back by /echo, so a POST can be checked from the MIDlet rather than only in this
# log: a request that arrives with an empty body and one that never arrives look the same
# from the client otherwise.
ECHO_PREFIX = b"echo:"


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def _echo_headers(self):
        # A header the MIDlet sets should come back, so that setRequestProperty can be
        # checked from the MIDlet rather than believed.
        seen = self.headers.get("X-Nettest")
        if seen is not None:
            self.send_header("X-Nettest-Seen", seen)

    def do_GET(self):
        if self.path == "/redirect":
            # MIDP does NOT follow redirects on its own -- the MIDlet is expected to read
            # the status and the Location header and decide. Serving one is how that gets
            # checked rather than assumed.
            self.send_response(302)
            self.send_header("Location", "/hello.txt")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return

        if self.path == "/cut":
            """
            Promises a body and does not deliver it.

            The point is the client's behaviour when a transfer stops half way: it has to
            raise, not hang waiting for bytes that will never come and not report a short
            body as a complete one. Sending an RST rather than a FIN -- SO_LINGER with a
            zero timeout -- is the harsher of the two cases and the one a MIDlet on a
            flaky link actually meets.
            """
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", "1000")
            self.end_headers()
            self.wfile.write(b"0123456789")
            self.wfile.flush()
            self.connection.setsockopt(
                socket.SOL_SOCKET, socket.SO_LINGER,
                struct.pack("ii", 1, 0))
            self.close_connection = True
            self.connection.close()
            return

        if self.path == "/chunked":
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Transfer-Encoding", "chunked")
            self._echo_headers()
            self.end_headers()
            for part in CHUNKED_BODY:
                self.wfile.write(b"%x\r\n" % len(part) + part + b"\r\n")
            self.wfile.write(b"0\r\n\r\n")
            return

        status, ctype, body = ROUTES.get(
            self.path, (404, "text/plain", b"no such route\n"))
        self.send_response(status)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self._echo_headers()
        self.end_headers()
        # HEAD must send the headers and no body; the Content-Length above still describes
        # the body that a GET would have returned.
        if self.command != "HEAD":
            self.wfile.write(body)

    def do_HEAD(self):
        self.do_GET()

    def do_POST(self):
        length = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(length) if length > 0 else b""
        out = ECHO_PREFIX + body
        self.send_response(200)
        self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Length", str(len(out)))
        self._echo_headers()
        self.end_headers()
        self.wfile.write(out)

    def log_message(self, fmt, *args):
        # Unbuffered and on stdout: this is the evidence, not noise. The default writes to
        # stderr, which is easy to lose when the MIDlet's own output is what is being read.
        sys.stdout.write("[nettest-server] %s - %s\n"
                         % (self.address_string(), fmt % args))
        sys.stdout.flush()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=8080)
    args = ap.parse_args()

    srv = HTTPServer((args.host, args.port), Handler)
    print("[nettest-server] listening on http://%s:%d" % (args.host, args.port))
    print("[nettest-server] routes: %s /chunked /echo(POST)" % " ".join(sorted(ROUTES)))
    sys.stdout.flush()
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
