# Set up a Faristol API connection

Faristol serves its automation API over HTTPS while the desktop app is running and the API server is started. Faristol remembers a started server and restarts it at the next launch (see [Restart at launch](#restart-at-launch)). The server keeps running after you close the window because **Keep running in the background when the window is closed** in Configure Faristol is on by default. The window then hides and the status icon stays. Its menu has **Show Faristol**, **Start API server** or **Stop API server**, and **Quit Faristol**. Quit stops the server. Without a status icon area, the setting is disabled and closing the window quits Faristol.

## Start the server and export its connection settings

1. Open the library you want to serve and wait for it to load. Open **Configure Faristol… → API Server**. Under **Listener**, click **Use current library** and check **Selected library**. If you switch libraries, Faristol stops serving the previous one. Explicitly select the new library and configure grants for it before serving it.
2. Under **Listener**, choose a **Listen address** that the agent can reach.

   | Where the agent runs | Address to select |
   | --- | --- |
   | On the Faristol computer | Keep the default loopback address, `127.0.0.1`. |
   | On the same LAN | Select the Faristol computer's IP address on that LAN. The existing network and host firewall settings must permit the agent to reach the HTTPS port. |
   | On a shared Tailscale tailnet | Join both computers to the same tailnet and select the Faristol computer's Tailscale IP. The tailnet policy and host firewall must permit the agent to reach the HTTPS port. Faristol handles HTTPS directly on that address. |

   An MCP client on the LAN or a tailnet connects as a registered client with a token bound to `/mcp`. It signs in with the authorization code flow and your approval in the Faristol window, or it uses client credentials. The read-only Approve flow of the built-in client works only on loopback addresses. See [Registered clients on any address](README.md#registered-clients-on-any-address) and [Connect Claude Code or another authorization code client](connect-mcp.md#connect-claude-code-or-another-authorization-code-client).

3. Click **Start** and check that the status shows **API server running** and an HTTPS URL. The **API** and **MCP** indicators in the main window's status bar also show whether each server is on. Hover one to see its URL, or click it to open the API Server settings. Click **Export connection settings…** and save the JSON file. It contains the `url` of the running listener and its public PEM `certificate`. Give the export to the agent operator through a channel they can authenticate.

In the Flatpak, use KDE's save dialog to export to a host file. Faristol keeps library consent, the TLS certificate and client registrations in app-private storage.

## Register the agent and choose its access

1. Under **Registered clients**, click **Create client…**. Enter a recognizable **Client name** and choose a **Notebook scope** from the tree of the library's notebooks. Expand a notebook to show its subnotebooks. The client can read the chosen notebook and its subnotebooks, which the tree highlights as included. The full path of the choice shows below the tree. Choose **All notebooks** at the top of the tree to give access to the whole library. A client needs this library-wide scope to create or move notebooks at the library root.
2. Leave both write options off for a read-only agent. Enable **Allow note writes** if it needs to change notes or attachments. Enable **Allow notebook management** if it needs to change notebooks. Faristol still applies the client's library and notebook scope to each request. To change its access later, select the client and click **Edit grants…**.
3. Click **OK**. In **Client credentials**, copy the **Client ID** and **Client secret** into the agent's credential store, separate from the connection export. Faristol shows the secret only once. Use a separate registration for each agent you want to manage independently.

## Connect the agent and exchange credentials

For an agent runner, save the export, client ID and client secret in the skill's settings directory, `${XDG_CONFIG_HOME:-~/.config}/faristol/`, with the steps in [Save the settings](../../skills/faristol-api/references/connection.md#save-the-settings). Then load the [Faristol API skill](../../skills/faristol-api/SKILL.md).

Import the export into the agent's Faristol connection settings. Configure its HTTPS client to trust the export's `certificate` for this connection and verify the host in the exported `url`. Use that URL as written for loopback, LAN and tailnet connections. Faristol's certificate covers the selected IP address, so using a hostname or another IP can fail verification.

Retrieve the client ID and secret from the credential store. Send them with HTTP Basic to `POST /oauth/token` over verified HTTPS, with `Content-Type: application/x-www-form-urlencoded` and `grant_type=client_credentials`. By default, the token carries the scopes you granted to that client. An optional `scope` can narrow them and must include `library:read`. This token works on the REST API. For an MCP token, also send `resource` set to the exported `url` followed by `/mcp`, as shown in [Connect with client credentials](connect-mcp.md#connect-with-client-credentials).

To check the connection manually with Python 3, save the export as `faristol-connection.json` in the current directory and run the following in a terminal. The prompts read the client ID and secret, and the script uses the returned token to check access to `GET /v1/notebooks`.

```sh
python3 - <<'PY'
import base64
import getpass
import http.client
import json
import ssl
from contextlib import closing
from urllib.parse import quote_plus, urlsplit

with open("faristol-connection.json", encoding="utf-8") as file:
    settings = json.load(file)
origin = urlsplit(settings["url"])
if origin.scheme != "https" or not origin.hostname:
    raise SystemExit("Expected an HTTPS URL in the Faristol connection export.")
trust = ssl.create_default_context(cadata=settings["certificate"])

client_id = getpass.getpass("Faristol client ID: ")
client_secret = getpass.getpass("Faristol client secret: ")
credentials = f"{quote_plus(client_id)}:{quote_plus(client_secret)}"
basic = base64.b64encode(credentials.encode("ascii")).decode("ascii")

connection = http.client.HTTPSConnection(origin.hostname, origin.port, context=trust, timeout=10)
with closing(connection) as faristol:
    faristol.request("POST", "/oauth/token", "grant_type=client_credentials", {
        "Authorization": f"Basic {basic}",
        "Content-Type": "application/x-www-form-urlencoded",
    })
    response = faristol.getresponse()
    body = response.read()
    if response.status != 200:
        raise SystemExit(f"Token exchange failed (HTTP {response.status}).")
    token = json.loads(body)["access_token"]
    faristol.request("GET", "/v1/notebooks", headers={"Authorization": f"Bearer {token}"})
    response = faristol.getresponse()
    if response.status != 200:
        raise SystemExit(f"Notebook request failed (HTTP {response.status}).")
    print("Verified HTTPS, exchanged credentials and listed notebook roots.")
PY
```

In the agent, send `Authorization: Bearer <access_token>` on v1 requests and keep the token out of logs. Tokens expire after `expires_in` seconds (currently 900). Repeat the client credentials exchange to obtain a new one. Restarting Faristol clears active tokens, so exchange again after a restart. If Faristol returns HTTP 429 at the token endpoint, wait for the interval in `Retry-After` before retrying.

## Rotate or revoke credentials

- To replace a secret, select the client and click **Rotate secret…**, then confirm. The old secret and its tokens expire immediately. Replace the secret in the agent's credential store and request a new token with the same client ID.
- To end an agent's access, select the client and click **Revoke…**, then confirm. Faristol denies its credentials and outstanding tokens on the next request.

## Restart at launch

After a successful **Start**, Faristol stores the listen address, the port, the library and an enabled flag. At the next launch it starts the server once, after the first library has loaded. The status icon's **Start API server** also uses the stored address and port. The API Server page pre-fills the stored address.

The server stays stopped, and nothing is stored, in these cases. The API Server page shows the reason.

- The library that loaded first is not the library that the server served. Select the library and click **Start**.
- The stored address is no longer an address of this computer. Select a listen address and click **Start**.
- The address or port cannot be bound. The page shows the **Cannot listen on** error.

**Stop**, on the page or on the status icon, stores the flag as disabled. The next launch does not start the server until you click **Start**. Quitting Faristol and switching libraries do not change the stored state.

## Recover a connection

To move a running listener to another address, click **Stop**, choose the address under **Listen address**, then click **Start** and export the new connection settings.

- If the selected address is unavailable, the listener stays stopped and Faristol shows a **Cannot listen on** error. Check that the network interface is up and still has the selected IP. For tailnet access, check that Tailscale is connected on the Faristol computer and that its address is still present. Reopen **API Server** to refresh the address list, select an available address and click **Start**. If another service is using the port, check the URL in the error and free that port before retrying. The desktop listener uses port 8443. If the listener does not start at launch, the API Server page shows why. See [Restart at launch](#restart-at-launch).
- If Faristol is running but the agent cannot reach it, compare the agent's URL with the listener status. For LAN or tailnet access, check that the agent can reach the selected address and port under the owner's network and firewall settings.
- If verification fails or Faristol reports a URL or certificate change, confirm the listener address with the Faristol owner. Once the listener is running, export the settings again and replace the saved URL and the trusted certificate in each agent. Reconnect with verification enabled. A restart at the same address normally keeps the certificate. If Faristol reports an identity storage error, resolve that error before starting the listener and exporting again.

For request schemas, scopes and error codes, see the [Faristol Automation API reference](README.md).
