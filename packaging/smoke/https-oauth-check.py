"""Verify the installed desktop application's HTTPS OAuth flow in a private X session."""

import base64
import http.client
import json
import os
from pathlib import Path
import socket
import ssl
import subprocess
import sys
import tempfile
import time
from urllib.parse import urlsplit

import gi

gi.require_version("Atspi", "2.0")
from gi.repository import Atspi, GLib


NOTEBOOK = "Package smoke notebook"
CONNECTION_FILE = "connection.json"


def walk(node):
    if node is not None:
        yield node
        for index in range(node.get_child_count()):
            yield from walk(node.get_child_at_index(index))


def wait_for(predicate, description):
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline:
        result = predicate()
        if result:
            return result
        time.sleep(0.1)
    raise RuntimeError(f"Timed out waiting for {description}")


def control(name, role, root=None, *, enabled=False, editable=False):
    def lookup():
        scope = root if root is not None else Atspi.get_desktop(0)
        try:
            for node in walk(scope):
                if node.get_role() == role and node.get_name() == name:
                    state = node.get_state_set()
                    if (
                        state.contains(Atspi.StateType.SHOWING)
                        and (not enabled or state.contains(Atspi.StateType.ENABLED))
                        and (not editable or (state.contains(Atspi.StateType.EDITABLE) and node.get_component_iface()))
                    ):
                        return node
        except GLib.Error:
            # An object can go away while the walk reads it, for example while the window starts.
            # The next try walks the new tree.
            pass
        return None

    return wait_for(lookup, repr(name))


def button(name, root=None):
    return control(name, Atspi.Role.PUSH_BUTTON, root, enabled=True)


def press(name, root=None):
    if not Atspi.Action.do_action(button(name, root), 0):
        raise RuntimeError(f"Could not press {name!r}")


def open_configure():
    # Configure Faristol is in the application menu. Its item's name can end with the
    # shortcut, such as "Configure Faristol… (Ctrl+Shift+,)".
    label = "Configure Faristol…"
    menu = control("Application menu", Atspi.Role.PUSH_BUTTON_MENU, enabled=True)
    # A menu button lists SetFocus before Press.
    actions = [Atspi.Action.get_action_name(menu, index) for index in range(Atspi.Action.get_n_actions(menu))]
    if "Press" not in actions or not Atspi.Action.do_action(menu, actions.index("Press")):
        raise RuntimeError(f"Could not open 'Application menu'; its actions are {actions}")

    def lookup():
        try:
            for node in walk(Atspi.get_desktop(0)):
                name = node.get_name() or ""
                if node.get_role() == Atspi.Role.MENU_ITEM and (name == label or name.startswith(f"{label} (")):
                    state = node.get_state_set()
                    if state.contains(Atspi.StateType.SHOWING) and state.contains(Atspi.StateType.ENABLED):
                        return node
        except GLib.Error:
            pass
        return None

    if not Atspi.Action.do_action(wait_for(lookup, repr(label)), 0):
        raise RuntimeError(f"Could not choose {label!r}")


def xdo(*args):
    subprocess.run(["xdotool", *args], check=True, timeout=10)


def focus_window(title):
    xdo("search", "--onlyvisible", "--name", title, "windowraise", "windowfocus")


def click(node):
    bounds = Atspi.Component.get_extents(node, Atspi.CoordType.SCREEN)
    xdo("mousemove", str(bounds.x + bounds.width // 2), str(bounds.y + bounds.height // 2), "click", "1")


def prepare_library(home):
    library = home / "library"
    library.mkdir()
    (library / "info.json").write_text('{"version":3}', encoding="utf-8")
    notebook_id = "1" * 32
    (library / f"{notebook_id}.md").write_text(
        f"{NOTEBOOK}\n\nid: {notebook_id}\ntype_: 2", encoding="utf-8"
    )
    # This is the sync folder preference Faristol restores on ordinary startup.
    preferences = home / ".config/Can Picasoft/Faristol.conf"
    preferences.parent.mkdir(parents=True)
    preferences.write_text(f"[Connection]\nsyncFolder={library}\n", encoding="utf-8")


def register_client():
    press("Create client…")
    dialog = control("Create client", Atspi.Role.DIALOG)
    focus_window("— Faristol$")
    click(control("Client name", Atspi.Role.TEXT, dialog))
    xdo("type", "Package smoke")
    # The notebook scope is a tree with one item per notebook. Qt gives tree items the AT-SPI
    # table cell role.
    scope = control("Notebook scope", Atspi.Role.TREE, dialog)
    click(control(NOTEBOOK, Atspi.Role.TABLE_CELL, scope))
    press("OK", dialog)

    dialog = control("Client credentials", Atspi.Role.DIALOG)
    client_id = Atspi.Text.get_text(control("Client ID", Atspi.Role.TEXT, dialog), 0, -1)
    secret = Atspi.Text.get_text(control("Client secret", Atspi.Role.TEXT, dialog), 0, -1)
    press("Close", dialog)
    if not client_id or not secret:
        raise RuntimeError("Faristol did not display both client credentials")
    return client_id, secret


def export_connection(home):
    press("Export connection settings…")
    dialog = control("Export connection settings", Atspi.Role.FRAME)
    press("Home", dialog)
    focus_window("^Export connection settings$")

    # Qt's save dialog exposes its filename edit without an accessible name.
    filename = control("", Atspi.Role.TEXT, dialog, editable=True)
    if filename.get_editable_text_iface():
        if not Atspi.Action.do_action(filename, 0) or not Atspi.EditableText.set_text_contents(filename, CONNECTION_FILE):
            raise RuntimeError("Could not fill in the connection export filename")
        press("Save", dialog)
    else:
        # Some Qt builds expose the field's location through AT-SPI and handle edits through X11.
        click(filename)
        xdo("key", "ctrl+a")
        xdo("type", CONNECTION_FILE)
        click(button("Save", dialog))
    path = home / CONNECTION_FILE
    wait_for(path.is_file, "the exported connection file")
    return json.loads(path.read_text(encoding="utf-8"))


def exchange_token(connection, client_id, secret):
    url = urlsplit(connection["url"])
    if url.scheme != "https" or url.netloc != f"127.0.0.1:{url.port}" or url.path or url.query or url.fragment:
        raise RuntimeError("Faristol did not export a loopback HTTPS address")

    # A client context verifies the server name and chain. Trust only Faristol's export.
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    tls.load_verify_locations(cadata=connection["certificate"])
    authorization = base64.b64encode(f"{client_id}:{secret}".encode("ascii")).decode("ascii")
    client = http.client.HTTPSConnection(url.hostname, url.port, timeout=5, context=tls)
    try:
        client.connect()
        protocol = client.sock.version()
        client.request(
            "POST",
            "/oauth/token",
            body="grant_type=client_credentials",
            headers={
                "Authorization": f"Basic {authorization}",
                "Content-Type": "application/x-www-form-urlencoded",
            },
        )
        response = client.getresponse()
        if response.status != 200:
            raise RuntimeError(f"Token exchange returned HTTP {response.status}")
        payload = json.load(response)
        token = payload.get("access_token")
        if payload.get("token_type") != "Bearer" or not isinstance(token, str) or not token:
            raise RuntimeError("The token endpoint did not return a bearer token")
    finally:
        client.close()
    print(f"ok: Faristol issued a bearer token over certificate-verified {protocol}")
    return url.port


def verify_tls_runtime(pid, plugin_dir):
    maps = Path(f"/proc/{pid}/maps").read_text(encoding="utf-8")
    paths = {line.split()[-1] for line in maps.splitlines()}
    plugin = (plugin_dir / "tls/libqopensslbackend.so").resolve()
    runtime = sorted(path for path in paths if "/libssl.so." in path)
    if str(plugin) not in paths or not runtime:
        raise RuntimeError("The installed Faristol process did not load Qt's OpenSSL backend and libssl")
    print(f"ok: loaded Qt TLS backend {plugin} with {', '.join(runtime)}")


def verify_listener_stopped(port):
    press("Stop API server")
    button("Start API server")
    try:
        with socket.create_connection(("127.0.0.1", port), timeout=3):
            raise RuntimeError("The listener still accepts connections after Stop")
    except ConnectionRefusedError:
        print("ok: Faristol stopped its HTTPS listener")


def main(plugin_dir):
    with tempfile.TemporaryDirectory(prefix="faristol-https-", dir=Path.home()) as fixture:
        home = Path(fixture)
        prepare_library(home)
        env = dict(os.environ, HOME=fixture, QT_LINUX_ACCESSIBILITY_ALWAYS_ON="1")
        with subprocess.Popen(["/usr/bin/faristol"], env=env) as app:
            try:
                button(NOTEBOOK)
                open_configure()
                press("API Server")
                press("Use current library")
                press("Start API server")
                button("Stop API server")
                client_id, secret = register_client()
                port = exchange_token(export_connection(home), client_id, secret)
                verify_tls_runtime(app.pid, plugin_dir)
                verify_listener_stopped(port)
            finally:
                if app.poll() is None:
                    app.terminate()
                    try:
                        app.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        app.kill()
                        app.wait()
                        raise
    print("ok: disposable Faristol library and profile removed")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
