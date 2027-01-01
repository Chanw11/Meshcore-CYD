# Use MeshCore from the Home Assistant sidebar

The CYD and the browser share the same MeshCore connection. The **MeshCore** integration controls the companion through the CYD's TCP bridge. **MeshCore Chat** adds the browser interface on top of that integration.

1. In Home Assistant, install the official [MeshCore integration](https://github.com/meshcore-dev/meshcore-ha) through HACS. Restart Home Assistant if HACS prompts you.
2. Open **Settings → Devices & services → Add integration → MeshCore**. Choose **TCP**, enter the CYD's IP address and use port **5000**. The CYD alternates its IP and connection status in the top bar. Its Bluetooth connection must be ready first.
3. In HACS, open **⋮ → Custom repositories**. Add the [MeshCore Chat repository](https://github.com/mwolter805/meshcore-ha-chat) as an **Integration**, download **MeshCore Chat**, then restart Home Assistant.
4. Open **Settings → Devices & services → Add integration → MeshCore Chat**. Open **MeshCore Chat** in the sidebar, select the companion, then choose a contact or channel to chat. Check the chat integration's release notes for compatibility with your installed MeshCore integration version.

The CYD mirrors received messages and submitted texts from the TCP connection. Touchscreen sends use the local queue without an adapter. MeshCore Chat stores outgoing messages from HA events. Direct BLE sends bypass that event, so expect them only in the CYD history. The bridge does not inject incoming copies or send twice. Importing recent Chat rows needs the [optional sync adapter](home_assistant.md). See [queue ownership and replay](standalone.md).

The [optional dashboard](../home_assistant/dashboards/meshcore.yaml) adds controls and diagnostics for the CYD. The sidebar chat works without it. The web and CYD each maintain their own history and unread display.
