# Servidor HTTPS local para las pruebas (imitacion de YouTube Music).
import http.server, os, ssl, sys
here = os.path.dirname(os.path.abspath(__file__))
class H(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a, **k): super().__init__(*a, directory=here, **k)
    def log_message(self, *a): pass
    def do_GET(self):
        self.path = '/index.html'
        return super().do_GET()
s = http.server.ThreadingHTTPServer(('127.0.0.1', int(sys.argv[1])), H)
c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(sys.argv[2], sys.argv[3])
s.socket = c.wrap_socket(s.socket, server_side=True)
s.serve_forever()
