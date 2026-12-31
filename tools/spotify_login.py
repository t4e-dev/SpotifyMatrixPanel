#!/usr/bin/env python3
"""Einmalige Spotify-Anmeldung am Rechner (PKCE, ohne Client Secret).

login: Browser öffnen, anmelden, Tokens in tools/.spotify_token.json speichern
now:   laufenden Titel abfragen und Cover-Größen anzeigen
export: Anmeldung für das Board nach include/secrets.h schreiben. Danach gehört der Token dem Board,
        am Rechner ist eventuell ein neues 'login' nötig.
"""
import base64
import hashlib
import json
import os
import re
import secrets
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import webbrowser
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

CLIENT_ID = "969ab545315c4478a2e981aae2319bf3"
REDIRECT_URI = "http://127.0.0.1:8000/callback"
SCOPE = "user-read-currently-playing"
TOKEN_FILE = Path(__file__).with_name(".spotify_token.json")
SECRETS_FILE = Path(__file__).parent.parent / "include" / "secrets.h"
TOKEN_URL = "https://accounts.spotify.com/api/token"
API_URL = "https://api.spotify.com/v1/me/player/currently-playing?additional_types=track,episode"
LOGIN_TIMEOUT_S = 600


def request_token(fields):
    data = urllib.parse.urlencode({"client_id": CLIENT_ID, **fields}).encode()
    with urllib.request.urlopen(urllib.request.Request(TOKEN_URL, data=data), timeout=15) as r:
        return json.load(r)


def save(token, authorized_at):
    token = {**token, "authorized_at": authorized_at, "expires_at": time.time() + token["expires_in"] - 60}
    fd = os.open(TOKEN_FILE, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w") as f:
        json.dump(token, f)
    return token


def login():
    verifier = secrets.token_urlsafe(64)
    challenge = base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).rstrip(b"=").decode()
    state = secrets.token_urlsafe(16)
    result = {}

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            url = urllib.parse.urlparse(self.path)
            query = dict(urllib.parse.parse_qsl(url.query))
            if url.path != "/callback" or not secrets.compare_digest(query.get("state", "").encode(), state.encode()):
                self.send_error(404)
                return
            result.update(query)
            text = "Anmeldung erhalten, du kannst dieses Fenster schliessen." if "code" in query else "Anmeldung abgebrochen."
            self.send_response(200)
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.end_headers()
            self.wfile.write(text.encode())

        def log_message(self, *_):
            pass  # sonst stünde der Code im Log

    params = {"client_id": CLIENT_ID, "response_type": "code", "redirect_uri": REDIRECT_URI, "scope": SCOPE,
              "code_challenge_method": "S256", "code_challenge": challenge, "state": state}
    url = "https://accounts.spotify.com/authorize?" + urllib.parse.urlencode(params)
    with HTTPServer(("127.0.0.1", 8000), Handler) as server:
        server.timeout = 1
        print("Im Browser anmelden:\n" + url, flush=True)
        webbrowser.open(url)
        deadline = time.time() + LOGIN_TIMEOUT_S
        while not result and time.time() < deadline:
            server.handle_request()
    if "code" not in result:
        sys.exit("Keine Anmeldung: " + result.get("error", "Zeit abgelaufen"))
    save(request_token({"grant_type": "authorization_code", "code": result["code"], "redirect_uri": REDIRECT_URI,
                        "code_verifier": verifier}), time.time())
    print("Angemeldet, Tokens gespeichert.", flush=True)


def access_token():
    if not TOKEN_FILE.exists():
        sys.exit("Zuerst 'login' ausführen.")
    token = json.loads(TOKEN_FILE.read_text())
    if time.time() >= token["expires_at"]:
        new = request_token({"grant_type": "refresh_token", "refresh_token": token["refresh_token"]})
        new.setdefault("refresh_token", token["refresh_token"])
        token = save(new, token["authorized_at"])
    return token["access_token"]


def now():
    req = urllib.request.Request(API_URL, headers={"Authorization": "Bearer " + access_token()})
    with urllib.request.urlopen(req, timeout=15) as r:
        body = r.read()
        print("HTTP", r.status, len(body), "Bytes")
    if not body:
        print("Es läuft gerade nichts.")
        return
    data = json.loads(body)
    item = data.get("item")
    print("Spielt:", data.get("is_playing"), "| Typ:", data.get("currently_playing_type"))
    if not item:
        print("Kein Titel in der Antwort.")
        return
    album = item.get("album") or item.get("show") or {}
    print("Titel:", item["name"], "| Album:", album.get("name"))
    for image in item.get("images") or album.get("images", []):
        print("Cover:", image["width"], "x", image["height"], image["url"])


def export():
    if not TOKEN_FILE.exists():
        sys.exit("Zuerst 'login' ausführen.")
    values = {"SPOTIFY_CLIENT_ID": CLIENT_ID,
              "SPOTIFY_REFRESH_TOKEN": json.loads(TOKEN_FILE.read_text())["refresh_token"]}
    text = SECRETS_FILE.read_text()
    for name, value in values.items():
        text = re.sub(rf"^#define {name} .*\n?", "", text, flags=re.M).rstrip("\n") + f'\n#define {name} "{value}"\n'
    SECRETS_FILE.write_text(text)
    SECRETS_FILE.chmod(0o600)
    print("Anmeldung nach include/secrets.h geschrieben.")


if __name__ == "__main__":
    command = sys.argv[1] if len(sys.argv) == 2 else ""
    if command not in ("login", "now", "export"):
        sys.exit("Aufruf: spotify_login.py login|now|export")
    try:
        {"login": login, "now": now, "export": export}[command]()
    except urllib.error.HTTPError as e:
        sys.exit(f"HTTP {e.code}: {e.read().decode(errors='replace')[:300]}")
