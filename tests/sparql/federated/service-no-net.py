import os
import subprocess
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer
from threading import Thread


RESULTS = b"""<sparql xmlns="http://www.w3.org/2005/sparql-results#">
  <head><variable name="o"/></head>
  <results><result><binding name="o"><uri>urn:object</uri></binding></result></results>
</sparql>
"""


class ServiceHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        self.server.request_count += 1
        self.send_response(200)
        self.send_header("Content-Type", "application/sparql-results+xml")
        self.send_header("Content-Length", str(len(RESULTS)))
        self.end_headers()
        self.wfile.write(RESULTS)

    def log_message(self, *args):
        pass


def check_query(roqet, server, description, query, *, no_net=True,
                output="", denial=None):
    command = [roqet, "-q", "-W", "0", "-r", "tsv"]
    if no_net:
        command.extend(["-f", "noNet=1"])
    command.extend(["-e", query])

    count_before = server.request_count
    result = subprocess.run(
        command, env=dict(os.environ, NO_PROXY="127.0.0.1", no_proxy="127.0.0.1"),
        capture_output=True, text=True, timeout=15,
    )
    requests = server.request_count - count_before

    if denial is None:
        result_ok = result.returncode == 0 and result.stdout == output
    else:
        result_ok = result.returncode != 0 and denial in result.stderr
    requests_ok = requests == 0 if no_net else requests > 0
    if result_ok and requests_ok:
        print("PASS: {} ({} requests)".format(description, requests))
        return True

    print("FAIL: {} (exit {}, {} requests)".format(
        description, result.returncode, requests), file=sys.stderr)
    print("stdout: {!r}\nstderr: {}".format(result.stdout, result.stderr),
          file=sys.stderr)
    return False


def main(roqet):
    with HTTPServer(("127.0.0.1", 0), ServiceHandler) as server:
        server.request_count = 0
        base_uri = "http://127.0.0.1:{}".format(server.server_port)
        service = "<" + base_uri + "/sparql> { <urn:subject> <urn:predicate> ?o }"
        plain_query = "SELECT ?o WHERE { SERVICE " + service + " }"
        silent_query = "SELECT ?o WHERE { SERVICE SILENT " + service + " }"
        graph_uri = base_uri + "/data.ttl"
        dataset_query = ("SELECT ?o FROM <" + graph_uri + "> WHERE { SERVICE SILENT "
                         + service + " }")

        worker = Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            checks = [
                check_query(roqet, server, "SERVICE with noNet", plain_query,
                            denial="Network access denied for SERVICE"),
                check_query(roqet, server, "SERVICE SILENT with noNet", silent_query,
                            output="?o\n\n"),
                check_query(roqet, server, "SERVICE with network access", plain_query,
                            no_net=False, output="?o\n<urn:object>\n"),
                check_query(roqet, server, "remote FROM with noNet", dataset_query,
                            denial="Network fetch of URI '{}' denied".format(graph_uri)),
            ]
            return 0 if all(checks) else 1
        finally:
            server.shutdown()
            worker.join()


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
