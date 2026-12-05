"""Small standard-library HTTPS client for the Faristol skill examples."""

import base64
import http.client
import json
import ssl
from contextlib import contextmanager
from pathlib import Path
from urllib.parse import quote_plus, urlencode, urlsplit


class Faristol:
    def __init__(self, export_path, client_id, get_secret):
        settings = json.loads(Path(export_path).read_text(encoding="utf-8"))
        origin = urlsplit(settings["url"])
        if (
            origin.scheme != "https"
            or not origin.hostname
            or origin.username is not None
            or origin.path not in ("", "/")
            or origin.query
            or origin.fragment
        ):
            raise ValueError("Expected an HTTPS origin in the Faristol export.")
        self._host = origin.hostname
        self._port = origin.port
        self._tls = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        self._tls.load_verify_locations(cadata=settings["certificate"])
        self._client_id = client_id
        self._get_secret = get_secret
        self._token = None

    @contextmanager
    def _send(self, method, target, headers, body):
        connection = http.client.HTTPSConnection(
            self._host, self._port, context=self._tls, timeout=30
        )
        connection.set_debuglevel(0)
        try:
            connection.request(method, target, body=body, headers=headers)
            with connection.getresponse() as response:
                yield response
        finally:
            connection.close()

    def authenticate(self, scope=None):
        """Exchange the stored client secret; keep the token only in memory."""
        self._token = None
        secret = self._get_secret(self._client_id)
        if not secret:
            raise RuntimeError("The runner has no secret for this Faristol client.")
        credentials = f"{quote_plus(self._client_id)}:{quote_plus(secret)}"
        basic = base64.b64encode(credentials.encode("ascii")).decode("ascii")
        form = {"grant_type": "client_credentials"}
        if scope is not None:
            form["scope"] = scope
        headers = {
            "Authorization": f"Basic {basic}",
            "Content-Type": "application/x-www-form-urlencoded",
        }
        with self._send("POST", "/oauth/token", headers, urlencode(form)) as response:
            if response.status != 200:
                retry_after = response.getheader("Retry-After")
                detail = ""
                if retry_after and retry_after.isascii() and retry_after.isdecimal():
                    detail = f" Wait {retry_after} seconds before retrying."
                raise RuntimeError(f"Faristol token exchange returned HTTP {response.status}.{detail}")
            self._token = json.load(response)["access_token"]

    def request(self, method, target, *, headers=None, body=None):
        """Open a response on this Faristol origin. Consume it inside a with block."""
        if not target.startswith("/v1/") or "#" in target or any(c.isspace() for c in target):
            raise ValueError("Expected an origin-relative Faristol /v1/ path.")
        if self._token is None:
            raise RuntimeError("Exchange Faristol client credentials first.")
        headers = dict(headers or {})
        if any(name.lower() == "authorization" for name in headers):
            raise ValueError("The Faristol client supplies the Authorization header.")
        headers["Authorization"] = f"Bearer {self._token}"
        return self._send(method, target, headers, body)
