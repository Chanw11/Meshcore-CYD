# Use MeshCore from the Home Assistant sidebar

The CYD and the browser share the same MeshCore connection. The **MeshCore** integration controls the companion through the CYD's TCP bridge. **MeshCore Chat** adds the browser interface on top of that integration.

1. In Home Assistant, install the official [MeshCore integration](https://github.com/meshcore-dev/meshcore-ha) through HACS. Restart Home Assistant if HACS prompts you.
2. Open **Settings → Devices & services → Add integration → MeshCore**. Choose **TCP**, enter the CYD's IP address and use port **5000**. The CYD alternates its IP and connection status in the top bar. Its Bluetooth connection must be ready first.
3. In HACS, open **⋮ → Custom repositories**. Add the [MeshCore Chat repository](https://github.com/mwolter805/meshcore-ha-chat) as an **Integration**, download **MeshCore Chat**, then restart Home Assistant.
4. Open **Settings → Devices & services → Add integration → MeshCore Chat**. Open **MeshCore Chat** in the sidebar, select the companion, then choose a contact or channel to chat. Check the chat integration's release notes for compatibility with your installed MeshCore integration version.

The sidebar is a separate ready-made UI with a message store. It can use the TCP connection as soon as Home Assistant connects. For chats and sends on the physical CYD, also install this repository's [CYD sync adapter](home_assistant.md). The adapter and web panel use the same MeshCore integration. Install only one MeshCore integration entry for that companion.

The [optional dashboard](../home_assistant/dashboards/meshcore.yaml) adds controls and diagnostics for the CYD. The sidebar chat works without it. The web and CYD each maintain their own history and unread display.
