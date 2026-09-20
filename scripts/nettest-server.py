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
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer

ROUTES = {
    # Short enough to fit the MIDlet's 64-byte read and to be recognised on a small screen.
    "/hello.txt": (200, "text/plain", b"hello from nettest\n"),
    "/empty.txt": (200, "text/plain", b""),
    # For checking that a response code other than 200 survives the trip.
    "/teapot": (418, "text/plain", b"teapot\n"),
}


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        status, ctype, body = ROUTES.get(
            self.path, (404, "text/plain", b"no such route\n"))
        self.send_response(status)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_HEAD(self):
        self.do_GET()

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
    print("[nettest-server] routes: %s" % " ".join(sorted(ROUTES)))
    sys.stdout.flush()
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
