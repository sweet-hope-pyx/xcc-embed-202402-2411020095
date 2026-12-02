"use strict";

const { spawn } = require("node:child_process");
const fs = require("node:fs");
const path = require("node:path");

const edge = process.env.EDGE_PATH ||
  "C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe";
const url = process.argv[2] || "http://127.0.0.1:8765/";
const output = path.resolve(process.argv[3] || "web-preview-mobile.png");
const workspace = path.resolve(__dirname, "..");
const profile = fs.mkdtempSync(path.join(workspace, ".edge-cdp-"));
const debuggingPort = 19330;

function wait(milliseconds) {
  return new Promise((resolve) => setTimeout(resolve, milliseconds));
}

async function waitForJson(endpoint) {
  for (let attempt = 0; attempt < 50; attempt += 1) {
    try {
      const response = await fetch(endpoint);
      if (response.ok) {
        return response.json();
      }
    } catch {
      // Browser is still starting.
    }
    await wait(100);
  }
  throw new Error("Timed out waiting for Edge DevTools");
}

class CdpClient {
  constructor(socket) {
    this.socket = socket;
    this.nextId = 1;
    this.pending = new Map();
    socket.addEventListener("message", (event) => {
      const message = JSON.parse(event.data);
      if (!message.id || !this.pending.has(message.id)) {
        return;
      }
      const { resolve, reject } = this.pending.get(message.id);
      this.pending.delete(message.id);
      if (message.error) {
        reject(new Error(message.error.message));
      } else {
        resolve(message.result);
      }
    });
  }

  send(method, params = {}) {
    const id = this.nextId++;
    return new Promise((resolve, reject) => {
      this.pending.set(id, { resolve, reject });
      this.socket.send(JSON.stringify({ id, method, params }));
    });
  }
}

async function openSocket(webSocketDebuggerUrl) {
  const socket = new WebSocket(webSocketDebuggerUrl);
  await new Promise((resolve, reject) => {
    socket.addEventListener("open", resolve, { once: true });
    socket.addEventListener("error", reject, { once: true });
  });
  return socket;
}

async function main() {
  const browser = spawn(
    edge,
    [
      "--headless=new",
      "--disable-gpu",
      "--hide-scrollbars",
      `--remote-debugging-port=${debuggingPort}`,
      `--user-data-dir=${profile}`,
      "about:blank",
    ],
    { stdio: "ignore", windowsHide: true },
  );

  try {
    await waitForJson(`http://127.0.0.1:${debuggingPort}/json/version`);
    const targetResponse = await fetch(
      `http://127.0.0.1:${debuggingPort}/json/new?about%3Ablank`,
      { method: "PUT" },
    );
    const target = await targetResponse.json();
    const socket = await openSocket(target.webSocketDebuggerUrl);
    const client = new CdpClient(socket);

    await client.send("Page.enable");
    await client.send("Emulation.setDeviceMetricsOverride", {
      width: 390,
      height: 844,
      deviceScaleFactor: 1,
      mobile: true,
    });
    await client.send("Page.navigate", { url });
    await wait(3500);

    const metrics = await client.send("Page.getLayoutMetrics");
    const contentHeight = Math.min(
      4000,
      Math.ceil(metrics.cssContentSize.height || 844),
    );
    await client.send("Emulation.setDeviceMetricsOverride", {
      width: 390,
      height: contentHeight,
      deviceScaleFactor: 1,
      mobile: true,
    });
    await wait(400);

    const screenshot = await client.send("Page.captureScreenshot", {
      format: "png",
      fromSurface: true,
      captureBeyondViewport: false,
    });
    fs.writeFileSync(output, Buffer.from(screenshot.data, "base64"));
    await client.send("Browser.close");
    socket.close();
    console.log(`Saved ${output} (${390}x${contentHeight})`);
  } finally {
    browser.kill();
    if (profile.startsWith(workspace + path.sep)) {
      fs.rmSync(profile, { recursive: true, force: true });
    }
  }
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
