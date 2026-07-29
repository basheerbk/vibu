require("dotenv").config();
const express = require("express");
const path = require("path");

const WEB_PORT = Number(process.env.PORT) || 3000;
const TOUCH_PORT = Number(process.env.TOUCH_PORT) || 19191;
let esp32Url = (process.env.ESP32_URL || process.env.VITE_ESP32_URL || "").replace(/\/$/, "");

const touchLog = [];
const MAX_LOG = 120;

function pushLog(type, message, meta = {}) {
  touchLog.unshift({
    id: Date.now() + Math.random(),
    type,
    message,
    meta,
    at: new Date().toISOString(),
  });
  if (touchLog.length > MAX_LOG) touchLog.length = MAX_LOG;
}

async function esp32Request(route, options = {}) {
  if (!esp32Url) {
    throw new Error("ESP32 URL not set — add ESP32_URL to .env or configure in the app");
  }
  const url = `${esp32Url}${route}`;
  const res = await fetch(url, {
    ...options,
    headers: {
      "Content-Type": "application/json",
      ...(options.headers || {}),
    },
    signal: AbortSignal.timeout(8000),
  });
  const text = await res.text();
  let body;
  try {
    body = text ? JSON.parse(text) : {};
  } catch {
    body = { raw: text };
  }
  if (!res.ok) {
    const err = new Error(body.error || `ESP32 ${res.status}`);
    err.status = res.status;
    err.body = body;
    throw err;
  }
  return body;
}

// -------- touch listener (ESP32 -> Node) --------
const touchApp = express();
touchApp.use(express.json());

touchApp.post("/touch", (req, res) => {
  const payload = req.body || {};
  pushLog("touch", "Robot touch detected", payload);
  console.log("[touch]", payload);
  res.json({ ok: true });
});

touchApp.listen(TOUCH_PORT, "0.0.0.0", () => {
  console.log(`Touch listener  http://0.0.0.0:${TOUCH_PORT}/touch`);
});

// -------- web + API --------
const app = express();
app.use(express.json({ limit: "256kb" }));
app.use(express.static(path.join(__dirname, "public")));

app.get("/api/config", (_req, res) => {
  res.json({
    esp32Url,
    webPort: WEB_PORT,
    touchPort: TOUCH_PORT,
  });
});

app.post("/api/config", (req, res) => {
  const next = String(req.body?.esp32Url || "").replace(/\/$/, "");
  if (!next) {
    return res.status(400).json({ ok: false, error: "esp32Url required" });
  }
  esp32Url = next;
  pushLog("system", `ESP32 URL set to ${esp32Url}`);
  res.json({ ok: true, esp32Url });
});

app.get("/api/log", (req, res) => {
  const limit = Math.min(Number(req.query.limit) || 50, MAX_LOG);
  res.json({ entries: touchLog.slice(0, limit) });
});

app.get("/api/health", async (_req, res) => {
  try {
    const body = await esp32Request("/health", { method: "GET" });
    pushLog("health", "Health check OK", body);
    res.json({ ok: true, ...body });
  } catch (e) {
    pushLog("error", e.message);
    res.status(e.status || 502).json({ ok: false, error: e.message, body: e.body });
  }
});

async function proxyPost(route, req, res, logLabel) {
  try {
    const body = await esp32Request(route, {
      method: "POST",
      body: JSON.stringify(req.body || {}),
    });
    pushLog("send", logLabel, body);
    res.json({ ok: true, ...body });
  } catch (e) {
    pushLog("error", `${logLabel}: ${e.message}`);
    res.status(e.status || 502).json({ ok: false, error: e.message, body: e.body });
  }
}

app.post("/api/event", (req, res) => proxyPost("/event", req, res, "POST /event"));
app.post("/api/permission", (req, res) => proxyPost("/permission", req, res, "POST /permission"));
app.post("/api/usage", (req, res) => proxyPost("/usage", req, res, "POST /usage"));
app.post("/api/mood", (req, res) => proxyPost("/mood", req, res, `Mood → ${req.body?.mood || "?"}`));
app.post("/api/scene", (req, res) => proxyPost("/scene", req, res, `Scene → ${req.body?.scene || "?"}`));
app.post("/api/preview", (req, res) => proxyPost("/preview", req, res, "Live preview"));

app.listen(WEB_PORT, "0.0.0.0", () => {
  console.log(`Vibu control UI   http://localhost:${WEB_PORT}`);
  if (esp32Url) console.log(`ESP32 target      ${esp32Url}`);
  else console.log("ESP32 target      (not set — configure in UI)");
});
