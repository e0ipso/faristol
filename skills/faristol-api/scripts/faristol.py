"""Small standard-library HTTPS client for the Faristol skill examples."""

import base64
import http.client
import ipaddress
import json
import os
import ssl
from contextlib import contextmanager
from pathlib import Path
from urllib.parse import quote_plus, urlencode, urlsplit

_EXPORT = "the Faristol export"
_ENV_ADDRESS = ("FARISTOL_URL", "FARISTOL_HOST", "FARISTOL_PORT")
_PEM_BEGIN = "-----BEGIN CERTIFICATE-----"
_PEM_END = "-----END CERTIFICATE-----"
_HOST_ERROR = "FARISTOL_HOST must be a host name or an IP address, with no IPv6 zone ID."


def _has_unsafe_origin_text(url):
    """Return True if url has whitespace, an ASCII control character, "?" or "#".

    urlsplit removes tabs, newlines and leading spaces, and drops an empty query or
    fragment. http.client rejects a host with a space or a control character.
    """
    return any(c in "?#\x7f" or c < " " or c.isspace() for c in url)


def _validate_origin(url, source):
    """Return the host and port of an HTTPS origin. Errors never echo the URL."""
    origin, port = None, None
    if not _has_unsafe_origin_text(url):
        try:
            origin = urlsplit(url)
            port = origin.port
        except ValueError:
            origin = None
    if (
        origin is None
        or origin.scheme != "https"
        or not origin.hostname
        or "%" in origin.hostname
        or origin.username is not None
        or origin.password is not None
        or origin.path not in ("", "/")
        or port is None
        or not 1 <= port <= 65535
    ):
        raise ValueError(f"Expected an HTTPS origin with a port in {source}.")
    return origin.hostname, port


def _validate_certificate(text, source):
    """Return the one PEM certificate in text. Errors never echo the text."""
    text = text.replace("\r\n", "\n")
    start = text.find(_PEM_BEGIN)
    end = text.find(_PEM_END)
    if (
        start < 0
        or end < start
        or text.count("-----BEGIN") != 1
        or text.count("-----END") != 1
        or text[:start].strip()
        or text[end + len(_PEM_END) :].strip()
        or not text.isascii()
    ):
        raise ValueError(f"Expected exactly one PEM certificate in {source}.")
    return text[start : end + len(_PEM_END)]


def _url_host(host):
    """Return FARISTOL_HOST as URL host text, with an IPv6 address in brackets."""
    bracketed = host.startswith("[") and host.endswith("]")
    if bracketed:
        host = host[1:-1]
    if not host or "%" in host:
        raise ValueError(_HOST_ERROR)
    try:
        address = ipaddress.ip_address(host)
    except ValueError:
        address = None
    if address is not None and address.version == 6:
        return f"[{address.compressed}]"
    if bracketed:
        raise ValueError(_HOST_ERROR)
    return host if address is None else str(address)


def _origin_from_host_port(host, port):
    """Build an HTTPS origin from FARISTOL_HOST and FARISTOL_PORT."""
    # Leading zeros are allowed. Limit the significant digits before int() converts them.
    digits = port.lstrip("0")
    if not (port.isascii() and port.isdecimal() and len(digits) <= 5) or not 1 <= int(digits or "0") <= 65535:
        raise ValueError("FARISTOL_PORT must be a decimal port from 1 to 65535.")
    return f"https://{_url_host(host)}:{int(digits)}"


def _settings_from_export(export_path):
    """Read and validate the host, port and certificate of a Faristol export."""
    if export_path == "":
        raise ValueError("The Faristol export path is empty.")
    settings = json.loads(Path(export_path).read_text(encoding="utf-8"))
    if not isinstance(settings, dict):
        raise ValueError(f"Expected a JSON object in {_EXPORT}.")
    missing = [
        key
        for key in ("url", "certificate")
        if not isinstance(settings.get(key), str) or not settings[key]
    ]
    if missing:
        raise ValueError(f"The Faristol export is missing: {', '.join(missing)}.")
    host, port = _validate_origin(settings["url"], _EXPORT)
    return host, port, _validate_certificate(settings["certificate"], _EXPORT)


def _missing_env(values):
    """List the variables that env mode still needs, in the order to report them."""
    missing = []
    if "FARISTOL_URL" not in values:
        address = [name for name in ("FARISTOL_HOST", "FARISTOL_PORT") if name not in values]
        if len(address) == 2:
            missing.append("FARISTOL_URL (or FARISTOL_HOST and FARISTOL_PORT)")
        else:
            missing.extend(address)
    if "FARISTOL_CA_CERT_FILE" not in values:
        missing.append("FARISTOL_CA_CERT_FILE")
    return missing


def _read_certificate_file(path):
    """Read FARISTOL_CA_CERT_FILE. Errors name the path but never the content."""
    try:
        return Path(path).read_text(encoding="utf-8")
    except (OSError, ValueError):
        raise ValueError(f"Cannot read FARISTOL_CA_CERT_FILE at {path}.") from None


def _settings_from_env(environ):
    """Read and validate the host, port and certificate from FARISTOL_* variables."""
    names = (*_ENV_ADDRESS, "FARISTOL_CA_CERT_FILE")
    values = {name: environ[name] for name in names if environ.get(name)}
    address = [name for name in _ENV_ADDRESS if name in values]
    if "FARISTOL_URL" in values and len(address) > 1:
        raise ValueError(
            "Set FARISTOL_URL or FARISTOL_HOST with FARISTOL_PORT, not both: "
            f"{', '.join(address)}."
        )
    missing = _missing_env(values)
    if missing:
        raise ValueError(f"Missing Faristol settings: {', '.join(missing)}.")
    if "FARISTOL_URL" in values:
        host, port = _validate_origin(values["FARISTOL_URL"], "FARISTOL_URL")
    else:
        origin = _origin_from_host_port(values["FARISTOL_HOST"], values["FARISTOL_PORT"])
        host, port = _validate_origin(origin, "FARISTOL_HOST and FARISTOL_PORT")
    text = _read_certificate_file(values["FARISTOL_CA_CERT_FILE"])
    return host, port, _validate_certificate(text, "FARISTOL_CA_CERT_FILE")


class Faristol:
    def __init__(self, export_path, client_id, get_secret, environ=None):
        """Read the export file, or FARISTOL_* variables when export_path is None."""
        if export_path is None:
            settings = _settings_from_env(os.environ if environ is None else environ)
        else:
            settings = _settings_from_export(export_path)
        self._host, self._port, certificate = settings
        self._tls = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        self._tls.load_verify_locations(cadata=certificate)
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
