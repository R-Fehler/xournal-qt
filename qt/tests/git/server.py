#!/usr/bin/env python3
# A git server for the tests: git's own http-backend behind a login, with a store for Git LFS. Folder and login are its
# arguments; it prints its port. Each request is a line in <folder>/requests.
import base64, hashlib, json, os, subprocess, sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT, LOGIN = sys.argv[1], "Basic " + base64.b64encode(sys.argv[2].encode()).decode()
STORE = os.path.join(ROOT, "lfs")
os.makedirs(STORE, exist_ok=True)


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def answer(self, status, body=b"", kind="text/plain", **headers):
        self.send_response(status)
        self.send_header("Content-Type", kind)
        for name, value in headers.items():
            self.send_header(name.replace("_", "-"), value)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def serve(self):
        body = self.rfile.read(int(self.headers.get("Content-Length") or 0))
        path, _, query = self.path.partition("?")
        login = self.headers.get("Authorization", "")
        with open(os.path.join(ROOT, "requests"), "a") as log:
            log.write(f"{self.command} {path} {'login' if login == LOGIN else login or '-'}\n")
        if path.startswith("/store/"):  # (big files: a token of their own, as GitHub and GitLab have it)
            if login != "Bearer big":
                return self.answer(403)
            file = os.path.join(STORE, os.path.basename(path))
            if self.command == "PUT":
                if hashlib.sha256(body).hexdigest() != os.path.basename(path):
                    return self.answer(422)
                with open(file, "wb") as f:
                    f.write(body)
                return self.answer(200)
            if not os.path.exists(file):
                return self.answer(404)
            with open(file, "rb") as f:
                return self.answer(200, f.read(), "application/octet-stream")
        if login != LOGIN:
            return self.answer(401, WWW_Authenticate='Basic realm="git"')
        if path.startswith("/old/"):  # (a repository that was renamed)
            return self.answer(301, Location=self.path.replace("/old/", "/new/"))
        if path.startswith("/away/"):  # (a server that leads to another one)
            return self.answer(302, Location=self.path.replace("/away", f"http://localhost:{PORT}"))
        if path.endswith("/info/lfs/objects/batch"):
            return self.batch(json.loads(body))
        if path.endswith("/verify"):
            return self.answer(200)
        env = dict(os.environ, GIT_PROJECT_ROOT=ROOT, GIT_HTTP_EXPORT_ALL="1", PATH_INFO=path.replace("/new/", "/"), QUERY_STRING=query,
                   REQUEST_METHOD=self.command, CONTENT_TYPE=self.headers.get("Content-Type", ""), CONTENT_LENGTH=str(len(body)),
                   REMOTE_USER="user")
        out = subprocess.run(["git", "http-backend"], input=body, env=env, capture_output=True).stdout
        head, _, data = out.partition(b"\r\n\r\n")
        fields = dict(line.split(": ", 1) for line in head.decode().split("\r\n") if ": " in line)
        self.answer(int(fields.get("Status", "200").split()[0]), data, fields.get("Content-Type", "text/plain"))

    def batch(self, asked):
        objects = []
        for o in asked["objects"]:
            there = os.path.exists(os.path.join(STORE, o["oid"]))
            action = {"href": f"http://127.0.0.1:{PORT}/store/{o['oid']}", "header": {"Authorization": "Bearer big"}}
            if asked["operation"] == "download":
                o = dict(o, actions={"download": action}) if there else dict(o, error={"code": 404, "message": "not there"})
            elif not there:
                o = dict(o, actions={"upload": action, "verify": {"href": f"http://127.0.0.1:{PORT}/verify"}})
            objects.append(o)
        self.answer(200, json.dumps({"transfer": "basic", "objects": objects}).encode(), "application/vnd.git-lfs+json")

    do_GET = do_POST = do_PUT = serve


server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
PORT = server.server_address[1]
print(PORT, flush=True)
server.serve_forever()
