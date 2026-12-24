"""A small stand-in for the RetroAchievements server, for testing without an account.

    python tools/mock_retroachievements.py --port 8099
    LAMBO_RA_HOST=http://127.0.0.1:8099 ./build/lamborghini_modern

Any user name works with the password "test". The set is invented: its first
unlock needs only that the game has run for a few seconds. See docs/achievements.md.
"""
import argparse
import binascii
import json
import struct
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs

ROM_MD5 = "ec39579f066a9714ff030d07dec3c9d3"
# 0 = 0 for N frames is a timer.
RULES = [
    (1, "Warm-up lap", "Run the game for five seconds.", 5, "0=0.300."),
    (2, "Already earned", "The mock account starts with this one.", 10, "0=1"),
    (3, "Long haul", "A counted achievement that shows its progress.", 25, "M:0=0.36000."),
]
SAMPLES = 9  # Rows that are never earned, so that the list scrolls.


def achievements(host):
    rules = RULES + [(10 + i, f"Sample {i + 1}", "This row only fills the list.", 5, "0=1") for i in range(SAMPLES)]
    return [{"ID": i, "Title": title, "Description": text, "Flags": 3, "Points": points,
             "MemAddr": rule, "Author": "mock", "BadgeName": f"{i:05d}",
             "BadgeURL": f"http://{host}/Badge/{i}.png", "BadgeLockedURL": f"http://{host}/Badge/{i}_lock.png", "Created": 1, "Modified": 1}
            for i, title, text, points, rule in rules]


def png(color, size=64):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", binascii.crc32(kind + data))
    rows = b"".join(b"\0" + b"".join(bytes(color if 8 < x < 56 and 8 < y < 56 else (30, 30, 30))
                                     for x in range(size)) for y in range(size))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


class Handler(BaseHTTPRequestHandler):
    earned = {2}

    def reply(self, body, kind="application/json", status=200):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        self.reply(png((90, 90, 90) if "_lock" in self.path else (250, 190, 40)), "image/png")

    def do_POST(self):
        form = {k: v[0] for k, v in parse_qs(self.rfile.read(int(self.headers["Content-Length"])).decode()).items()}
        shown = {k: "***" if k in ("p", "t") else v for k, v in form.items()}
        print(self.headers.get("User-Agent"), shown, flush=True)
        kind = form.get("r")
        if kind == "login2":
            if form.get("p") != "test" and form.get("t") != "mock-token":
                return self.reply({"Success": False, "Error": "Invalid user/password combination. Please try again.",
                                   "Status": 401, "Code": "invalid_credentials"}, status=401)
            return self.reply({"Success": True, "User": form["u"], "Token": "mock-token", "Score": 0,
                               "SoftcoreScore": 0, "Messages": 0})
        if kind == "achievementsets":
            if form.get("m") != ROM_MD5:
                return self.reply({"Success": False, "Error": "Unknown game", "Code": "not_found", "Status": 404}, status=404)
            icon = f"http://{self.headers['Host']}/Images/game.png"
            return self.reply({"Success": True, "GameId": 1, "Title": "Automobili Lamborghini (mock set)",
                               "ImageIconUrl": icon, "RichPresenceGameId": 1, "RichPresencePatch": "", "ConsoleId": 2,
                               "Sets": [{"AchievementSetId": 1, "GameId": 1, "Title": None, "Type": "core",
                                         "ImageIconUrl": icon, "Achievements": achievements(self.headers["Host"]), "Leaderboards": []}]})
        if kind == "startsession":
            return self.reply({"Success": True, "HardcoreUnlocks": [],
                               "Unlocks": [{"ID": i, "When": 1700000000} for i in sorted(self.earned)]})
        if kind == "awardachievement":
            self.earned.add(int(form["a"]))
            return self.reply({"Success": True, "Score": 0, "SoftcoreScore": 5, "AchievementID": int(form["a"]),
                               "AchievementsRemaining": 1})
        return self.reply({"Success": True})

    def log_message(self, *_):
        pass


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", type=int, default=8099)
    ThreadingHTTPServer(("127.0.0.1", parser.parse_args().port), Handler).serve_forever()
