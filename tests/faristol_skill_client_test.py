"""Tests for the settings, TLS trust, errors, token renewal and secret lookup of the Faristol skill client."""

import http.server
import importlib.util
import json
import ssl
import sys
import tempfile
import threading
import unittest
from pathlib import Path

_TESTS = Path(__file__).resolve().parent
_CLIENT_PATH = _TESTS.parent / "skills" / "faristol-api" / "scripts" / "faristol.py"
# Loading the client by path must not leave a __pycache__ directory in the skill.
sys.dont_write_bytecode = True
_spec = importlib.util.spec_from_file_location("faristol_skill_client", _CLIENT_PATH)
faristol = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(faristol)

# Static test-only identities, shaped like the certificate that Faristol issues. See the README.
_DATA = _TESTS / "data" / "skill-client"
CERT, KEY = _DATA / "server-cert.pem", _DATA / "server-key.pem"
OTHER_CERT = _DATA / "other-cert.pem"
PEM = CERT.read_text(encoding="ascii")
PRIVATE_KEY_PEM = KEY.read_text(encoding="ascii")

_TOKEN = "t"
_ENV_ADDRESS = "FARISTOL_URL (or FARISTOL_HOST and FARISTOL_PORT)"
_tmp = None
_dir = None


def setUpModule():
    global _tmp, _dir
    _tmp = tempfile.TemporaryDirectory()
    _dir = Path(_tmp.name)


def tearDownModule():
    _tmp.cleanup()


def _secret(_client_id):
    return "secret"


def _write(name, text):
    path = _dir / name
    path.write_text(text, encoding="utf-8")
    return path


def _export(url, certificate):
    return _write("export.json", json.dumps({"url": url, "certificate": certificate}))


class SettingsTest(unittest.TestCase):
    def client(self, export_path=None, **environ):
        return faristol.Faristol(export_path, "client", _secret, environ=environ)

    def assertRejected(self, pattern, export_path=None, **environ):
        with self.assertRaisesRegex(ValueError, pattern) as caught:
            self.client(export_path, **environ)
        return str(caught.exception)

    def test_resolves_export_and_env_origins(self):
        cases = [
            (dict(export_path=_export("https://127.0.0.1:8443", PEM)), "127.0.0.1", 8443),
            (dict(FARISTOL_URL="https://localhost:9000/", FARISTOL_CA_CERT_FILE=str(CERT)), "localhost", 9000),
            (dict(FARISTOL_HOST="127.0.0.1", FARISTOL_PORT="8443", FARISTOL_CA_CERT_FILE=str(CERT)),
             "127.0.0.1", 8443),
            (dict(FARISTOL_HOST="::1", FARISTOL_PORT="8443", FARISTOL_CA_CERT_FILE=str(CERT)), "::1", 8443),
            (dict(FARISTOL_HOST="[::1]", FARISTOL_PORT="00443", FARISTOL_CA_CERT_FILE=str(CERT)), "::1", 443),
            (dict(FARISTOL_HOST="faristol.example", FARISTOL_PORT="1", FARISTOL_CA_CERT_FILE=str(CERT)),
             "faristol.example", 1),
        ]
        for kwargs, host, port in cases:
            with self.subTest(kwargs=kwargs):
                client = self.client(**kwargs)
                self.assertEqual((client._host, client._port), (host, port))

    def test_accepts_ports_with_leading_zeros(self):
        for port in ("0443", "000443"):
            for environ in (
                {"FARISTOL_HOST": "127.0.0.1", "FARISTOL_PORT": port},
                {"FARISTOL_URL": f"https://127.0.0.1:{port}"},
            ):
                with self.subTest(**environ):
                    client = self.client(FARISTOL_CA_CERT_FILE=str(CERT), **environ)
                    self.assertEqual((client._host, client._port), ("127.0.0.1", 443))
        # More digits than the int() conversion limit, all but five of them leading zeros.
        port = "0" * 5000 + "65535"
        client = self.client(FARISTOL_HOST="127.0.0.1", FARISTOL_PORT=port, FARISTOL_CA_CERT_FILE=str(CERT))
        self.assertEqual(client._port, 65535)

    def test_trust_context_requires_the_one_given_certificate(self):
        client = self.client(FARISTOL_URL="https://127.0.0.1:1", FARISTOL_CA_CERT_FILE=str(CERT))
        self.assertEqual(client._tls.verify_mode, ssl.CERT_REQUIRED)
        self.assertTrue(client._tls.check_hostname)
        self.assertEqual(client._tls.cert_store_stats()["x509"], 1)

    def test_export_path_wins_over_env(self):
        client = self.client(
            _export("https://127.0.0.1:8443", PEM),
            FARISTOL_URL="https://other.example:1", FARISTOL_HOST="x", FARISTOL_PORT="0",
        )
        self.assertEqual((client._host, client._port), ("127.0.0.1", 8443))

    def test_rejects_bad_exports(self):
        self.assertRejected("export path is empty", "")
        self.assertRejected("missing: url, certificate", _write("e.json", '{"url": ""}'))
        self.assertRejected("missing: certificate", _write("e.json", '{"url": "https://h:1"}'))
        self.assertRejected("HTTPS origin with a port in the Faristol export", _export("http://127.0.0.1:1", PEM))
        self.assertRejected("HTTPS origin with a port in the Faristol export", _export("https://127.0.0.1", PEM))

    def test_rejects_origins_with_whitespace_controls_query_or_fragment(self):
        urls = (
            "https://127.0.0.1 :443",
            " https://127.0.0.1:443",
            "https://127.0.0.1:443 ",
            "https://127.0.0.1\t:443",
            "https://127.0.0.1:443\n",
            "https://127.0.0.1\x00:443",
            "https://127.0.0.1\x7f:443",
            "https://127.0.0.1\u00a0:443",
            "https://127.0.0.1:443?",
            "https://127.0.0.1:443#",
            "https://127.0.0.1:443/?",
            "https://127.0.0.1:443/#",
        )
        for url in urls:
            with self.subTest(url=url):
                message = self.assertRejected(
                    "^Expected an HTTPS origin with a port in FARISTOL_URL[.]$",
                    FARISTOL_URL=url, FARISTOL_CA_CERT_FILE=str(CERT),
                )
                self.assertNotIn("127.0.0.1", message)
                self.assertRejected(
                    "^Expected an HTTPS origin with a port in the Faristol export[.]$", _export(url, PEM)
                )
        for host in ("127.0.0.1 ", "faristol.example\x7f"):
            with self.subTest(host=host):
                self.assertRejected(
                    "^Expected an HTTPS origin with a port in FARISTOL_HOST and FARISTOL_PORT[.]$",
                    FARISTOL_HOST=host, FARISTOL_PORT="443", FARISTOL_CA_CERT_FILE=str(CERT),
                )

    def test_rejects_url_with_host_or_port(self):
        url = "https://127.0.0.1:1"
        message = self.assertRejected(
            "not both: FARISTOL_URL, FARISTOL_HOST, FARISTOL_PORT",
            FARISTOL_URL=url, FARISTOL_HOST="h", FARISTOL_PORT="1",
        )
        self.assertNotIn(url, message)
        self.assertRejected("not both: FARISTOL_URL, FARISTOL_PORT", FARISTOL_URL=url, FARISTOL_PORT="1")

    def test_reports_every_missing_variable(self):
        cert = str(CERT)
        cases = [
            ({}, [_ENV_ADDRESS, "FARISTOL_CA_CERT_FILE"]),
            ({"FARISTOL_URL": "", "FARISTOL_HOST": "", "FARISTOL_PORT": "", "FARISTOL_CA_CERT_FILE": ""},
             [_ENV_ADDRESS, "FARISTOL_CA_CERT_FILE"]),
            ({"FARISTOL_URL": "", "FARISTOL_CA_CERT_FILE": ""}, [_ENV_ADDRESS, "FARISTOL_CA_CERT_FILE"]),
            ({"FARISTOL_CA_CERT_FILE": cert}, [_ENV_ADDRESS]),
            ({"FARISTOL_URL": "https://h:1"}, ["FARISTOL_CA_CERT_FILE"]),
            ({"FARISTOL_HOST": "h", "FARISTOL_PORT": "1"}, ["FARISTOL_CA_CERT_FILE"]),
            ({"FARISTOL_HOST": "h"}, ["FARISTOL_PORT", "FARISTOL_CA_CERT_FILE"]),
            ({"FARISTOL_HOST": "h", "FARISTOL_CA_CERT_FILE": cert}, ["FARISTOL_PORT"]),
            ({"FARISTOL_PORT": "1"}, ["FARISTOL_HOST", "FARISTOL_CA_CERT_FILE"]),
            ({"FARISTOL_PORT": "1", "FARISTOL_CA_CERT_FILE": cert}, ["FARISTOL_HOST"]),
        ]
        for environ, names in cases:
            with self.subTest(environ=environ):
                message = self.assertRejected("^Missing Faristol settings: ", **environ)
                self.assertEqual(message, f"Missing Faristol settings: {', '.join(names)}.")

    def test_rejects_bad_ports_and_hosts(self):
        for port in ("0", "00000", "000000", "065536", "65536", "99999", "443x", "-1", "+443", "८०", "123456",
                     "0123456", " 443", "443 ", "4_43", "9" * 5000):
            with self.subTest(port=port[:12]):
                self.assertRejected(
                    "FARISTOL_PORT must be a decimal port",
                    FARISTOL_HOST="127.0.0.1", FARISTOL_PORT=port, FARISTOL_CA_CERT_FILE=str(CERT),
                )
        for host in ("fe80::1%eth0", "[fe80::1%eth0]", "[faristol.example]", "[]"):
            with self.subTest(host=host):
                self.assertRejected(
                    "FARISTOL_HOST must be a host name or an IP address, with no IPv6 zone ID",
                    FARISTOL_HOST=host, FARISTOL_PORT="1", FARISTOL_CA_CERT_FILE=str(CERT),
                )
        self.assertRejected(
            "HTTPS origin with a port in FARISTOL_URL",
            FARISTOL_URL="https://[fe80::1%25eth0]:1", FARISTOL_CA_CERT_FILE=str(CERT),
        )

    def test_accepts_crlf_and_surrounding_whitespace(self):
        cases = {
            "crlf": PEM.replace("\n", "\r\n"),
            "whitespace": "\n\n  \t\n" + PEM + "\n \n\n",
            "crlf-whitespace": "\r\n\r\n" + PEM.replace("\n", "\r\n") + "\r\n\r\n",
        }
        for name, text in cases.items():
            with self.subTest(name=name):
                clients = (
                    self.client(FARISTOL_URL="https://127.0.0.1:1",
                                FARISTOL_CA_CERT_FILE=str(_write(f"{name}.pem", text))),
                    self.client(_export("https://127.0.0.1:1", text)),
                )
                for client in clients:
                    self.assertEqual(client._tls.cert_store_stats()["x509"], 1)

    def test_rejects_malformed_certificates_without_echoing_them(self):
        body = PEM.splitlines()[1]
        cases = {
            "none": "not a certificate\n",
            "two": PEM + PEM,
            "private-key": PRIVATE_KEY_PEM,
            "key-and-cert": PRIVATE_KEY_PEM + PEM,
            "text-before": "subject=CN = faristol-test-server\n" + PEM,
            "text-after": PEM + "trailing text\n",
            "text-around": "# Faristol\n" + PEM + "# end\n",
        }
        for name, text in cases.items():
            with self.subTest(name=name):
                path = _write(f"{name}.pem", text)
                message = self.assertRejected(
                    "Expected exactly one PEM certificate in FARISTOL_CA_CERT_FILE",
                    FARISTOL_URL="https://127.0.0.1:1", FARISTOL_CA_CERT_FILE=str(path),
                )
                self.assertNotIn(body, message)
                message = self.assertRejected(
                    "Expected exactly one PEM certificate in the Faristol export",
                    _export("https://127.0.0.1:1", text),
                )
                self.assertNotIn(body, message)

    def test_rejects_unreadable_certificate_file(self):
        for path in (_dir / "absent.pem", _dir):
            with self.subTest(path=path):
                self.assertRejected(
                    f"Cannot read FARISTOL_CA_CERT_FILE at {path}",
                    FARISTOL_URL="https://127.0.0.1:1", FARISTOL_CA_CERT_FILE=str(path),
                )


class _Handler(http.server.BaseHTTPRequestHandler):
    """A fake listener. The server object holds the state that each test sets."""

    def _reply(self, status, payload, headers=()):
        body = json.dumps(payload).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("X-Request-ID", "req-1")
        for name, value in headers:
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(body)

    def _issue_token(self):
        state = self.server.state
        if state["token_error"]:
            self._reply(*state["token_error"])
            return
        state["tokens_issued"] += 1
        token = f"{_TOKEN}{state['tokens_issued']}"
        self._reply(200, {"access_token": token, "token_type": "Bearer", "expires_in": state["expires_in"]})

    def _authorized(self):
        state = self.server.state
        return (
            not state["reject_all"]
            and self.headers.get("Authorization") == f"Bearer {_TOKEN}{state['tokens_issued']}"
            and not (state["reject_first"] and state["tokens_issued"] == 1)
        )

    def _handle(self):
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length)
        if self.path == "/oauth/token":
            self._issue_token()
        elif self.path == "/v1/missing":
            self._reply(404, {"code": "not_found", "message": "No.", "requestId": "req-404"})
        elif not self._authorized():
            self._reply(401, {"code": "invalid_token", "message": "No.", "requestId": "req-401"})
        elif self.path == "/v1/notebooks":
            self.server.state["v1_requests"].append((self.headers.get("Idempotency-Key"), body))
            self._reply(200, {"items": []})
        else:
            self._reply(404, {})

    do_GET = do_POST = _handle

    def log_message(self, *_args):
        pass


class LoopbackTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), _Handler)
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        tls.load_cert_chain(CERT, KEY)
        cls.server.socket = tls.wrap_socket(cls.server.socket, server_side=True)
        cls.thread = threading.Thread(target=cls.server.serve_forever, daemon=True)
        cls.thread.start()
        cls.url = f"https://127.0.0.1:{cls.server.server_address[1]}"

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.server.server_close()
        cls.thread.join()

    def setUp(self):
        self.server.state = {
            "tokens_issued": 0,
            "expires_in": 900,
            "reject_first": False,
            "reject_all": False,
            "token_error": None,
            "v1_requests": [],
        }

    def client(self, get_secret=_secret):
        return faristol.Faristol(_export(self.url, PEM), "client", get_secret, environ={})

    def assertListsNotebooks(self, client):
        client.authenticate()
        with client.request("GET", "/v1/notebooks") as response:
            self.assertEqual(response.status, 200)
            self.assertEqual(json.load(response), {"items": []})

    def test_export_and_env_settings_reach_the_server(self):
        port = str(self.server.server_address[1])
        clients = {
            "export": self.client(),
            "url": faristol.Faristol(
                None, "client", _secret, environ={"FARISTOL_URL": self.url, "FARISTOL_CA_CERT_FILE": str(CERT)}
            ),
            "host-port": faristol.Faristol(
                None, "client", _secret,
                environ={"FARISTOL_HOST": "127.0.0.1", "FARISTOL_PORT": port, "FARISTOL_CA_CERT_FILE": str(CERT)},
            ),
        }
        for name, client in clients.items():
            with self.subTest(mode=name):
                self.assertListsNotebooks(client)

    def test_other_certificate_fails_verification(self):
        client = faristol.Faristol(
            None, "client", _secret, environ={"FARISTOL_URL": self.url, "FARISTOL_CA_CERT_FILE": str(OTHER_CERT)}
        )
        with self.assertRaises(ssl.SSLCertVerificationError):
            client.authenticate()

    def test_token_error_reports_code_and_request_id_without_the_secret(self):
        self.server.state["token_error"] = (401, {"error": "invalid_client"})
        with self.assertRaises(faristol.FaristolError) as caught:
            self.client().authenticate()
        error = caught.exception
        self.assertEqual((error.status, error.code, error.request_id), (401, "invalid_client", "req-1"))
        self.assertNotIn("secret", str(error))

    def test_token_throttle_reports_retry_after(self):
        self.server.state["token_error"] = (429, {"error": "rate_limited"}, [("Retry-After", "7")])
        with self.assertRaises(faristol.FaristolError) as caught:
            self.client().authenticate()
        self.assertEqual((caught.exception.code, caught.exception.retry_after), ("rate_limited", 7))
        self.assertIn("Wait 7 seconds", str(caught.exception))

    def test_v1_error_reports_code_and_body_request_id(self):
        client = self.client()
        client.authenticate()
        with client.request("GET", "/v1/missing") as response:
            error = faristol.FaristolError.from_response("Read note", response)
        self.assertEqual((error.status, error.code, error.request_id), (404, "not_found", "req-404"))
        self.assertEqual(str(error), "Read note returned HTTP 404, code not_found, request req-404.")

    def test_renews_after_401_and_replays_the_same_request(self):
        self.server.state["reject_first"] = True
        client = self.client()
        client.authenticate()
        headers = {"Idempotency-Key": "key-1", "Content-Type": "application/json"}
        with client.request("POST", "/v1/notebooks", headers=headers, body=b'{"title":"x"}') as response:
            self.assertEqual(response.status, 200)
            response.read()
        self.assertEqual(self.server.state["tokens_issued"], 2)
        self.assertEqual(self.server.state["v1_requests"], [("key-1", b'{"title":"x"}')])

    def test_second_401_reaches_the_caller(self):
        client = self.client()
        client.authenticate()
        self.server.state["reject_all"] = True
        with client.request("GET", "/v1/notebooks") as response:
            self.assertEqual(response.status, 401)
            response.read()
        self.assertEqual(self.server.state["tokens_issued"], 2)

    def test_renews_an_expiring_token_before_the_request(self):
        self.server.state["expires_in"] = 1
        client = self.client()
        client.authenticate(scope="library:read")
        with client.request("GET", "/v1/notebooks") as response:
            self.assertEqual(response.status, 200)
            response.read()
        self.assertEqual(self.server.state["tokens_issued"], 2)
        self.assertEqual(client._scope, "library:read")


class SecretFileTest(unittest.TestCase):
    def test_reads_an_owner_only_file(self):
        path = _write("secret-owner", "s3cret\n")
        path.chmod(0o600)
        self.assertEqual(faristol.secret_from_file(path)("client"), "s3cret")

    def test_refuses_a_file_that_others_can_read(self):
        path = _write("secret-shared", "s3cret\n")
        path.chmod(0o644)
        with self.assertRaises(PermissionError) as caught:
            faristol.secret_from_file(path)("client")
        self.assertNotIn("s3cret", str(caught.exception))


class ConfigDirTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self._tmp.name) / "faristol"
        self.dir.mkdir()
        (self.dir / "config.json").write_text(
            json.dumps({"url": "https://127.0.0.1:8443", "certificate": PEM}), encoding="utf-8"
        )
        (self.dir / "client-id").write_text("client-1\n", encoding="utf-8")
        self.secret = self.dir / "client-secret"
        self.secret.write_text("s3cret\n", encoding="utf-8")
        self.secret.chmod(0o600)

    def tearDown(self):
        self._tmp.cleanup()

    def test_default_dir_follows_xdg_config_home(self):
        absolute = str(Path(self._tmp.name))
        self.assertEqual(faristol.default_config_dir({"XDG_CONFIG_HOME": absolute}), Path(absolute) / "faristol")
        for value in ({}, {"XDG_CONFIG_HOME": ""}, {"XDG_CONFIG_HOME": "relative"}):
            self.assertEqual(faristol.default_config_dir(value), Path.home() / ".config" / "faristol")

    def test_reads_the_three_files(self):
        client = faristol.Faristol.from_config(self.dir)
        self.assertEqual((client._host, client._port), ("127.0.0.1", 8443))
        self.assertEqual(client._client_id, "client-1")
        self.assertEqual(client._get_secret("client-1"), "s3cret")

    def test_names_every_missing_file(self):
        (self.dir / "config.json").unlink()
        self.secret.unlink()
        with self.assertRaises(FileNotFoundError) as caught:
            faristol.Faristol.from_config(self.dir)
        message = str(caught.exception)
        self.assertIn(str(self.dir / "config.json"), message)
        self.assertIn(str(self.secret), message)
        self.assertNotIn("client-id", message)

    def test_refuses_a_shared_secret_file_before_any_request(self):
        self.secret.chmod(0o640)
        with self.assertRaises(PermissionError) as caught:
            faristol.Faristol.from_config(self.dir)
        self.assertIn("chmod 600", str(caught.exception))
        self.assertNotIn("s3cret", str(caught.exception))

    def test_refuses_an_empty_client_id(self):
        (self.dir / "client-id").write_text("\n", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "client ID file .* is empty"):
            faristol.Faristol.from_config(self.dir)


if __name__ == "__main__":
    unittest.main()
