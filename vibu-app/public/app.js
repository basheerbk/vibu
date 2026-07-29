const MOODS = [
  "idle",
  "thinking",
  "happy",
  "curious",
  "excited",
  "sleepy",
  "love",
  "sad",
  "angry",
  "surprised",
];

const $ = (sel) => document.querySelector(sel);

const statusChip = $("#statusChip");
const statusDot = $("#statusDot");
const statusText = $("#statusText");
const esp32Input = $("#esp32Url");
const connectForm = $("#connectForm");
const moodGrid = $("#moodGrid");
const sceneGrid = $("#sceneGrid");
const faceStage = $("#faceStage");
const currentMood = $("#currentMood");
const logEl = $("#log");
const toastEl = $("#toast");

let pollTimer = null;
let currentMoodName = "idle";
let currentSceneName = "face";

function formatTime(iso) {
  const d = new Date(iso);
  return d.toLocaleTimeString([], { hour: "2-digit", minute: "2-digit", second: "2-digit" });
}

function showToast(msg) {
  toastEl.textContent = msg;
  toastEl.hidden = false;
  clearTimeout(showToast._t);
  showToast._t = setTimeout(() => {
    toastEl.hidden = true;
  }, 2800);
}

function setConnectionStatus(state, text) {
  statusChip.className = `status-chip ${state}`;
  statusText.textContent = text;
}

function setMoodPreview(mood) {
  currentMoodName = mood;
  faceStage.dataset.mood = mood;
  currentMood.textContent = mood;
  moodGrid.querySelectorAll(".btn.mood").forEach((btn) => {
    btn.classList.toggle("active", btn.dataset.mood === mood);
  });
}

function setScenePreview(scene) {
  if (!scene || scene === "unknown" || scene === "boot") return;
  currentSceneName = scene;
  sceneGrid.querySelectorAll(".btn.scene").forEach((btn) => {
    btn.classList.toggle("active", btn.dataset.scene === scene);
  });
}

async function api(path, options = {}) {
  const res = await fetch(path, {
    headers: { "Content-Type": "application/json" },
    ...options,
  });
  const data = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(data.error || res.statusText);
  return data;
}

function renderLog(entries) {
  logEl.innerHTML = entries
    .map(
      (e) => `
    <div class="log-line">
      <span class="log-time">${formatTime(e.at)}</span>
      <span class="log-type ${e.type}">${e.type}</span>
      <span class="log-msg">${escapeHtml(e.message)}${e.meta?.mood ? ` → ${e.meta.mood}` : ""}</span>
    </div>`
    )
    .join("");
}

function escapeHtml(s) {
  return String(s)
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;");
}

async function refreshLog() {
  try {
    const { entries } = await api("/api/log?limit=60");
    renderLog(entries);
  } catch {
    /* ignore */
  }
}

async function loadConfig() {
  const cfg = await api("/api/config");
  if (cfg.esp32Url) esp32Input.value = cfg.esp32Url;
  $("#touchPort").textContent = cfg.touchPort;
  const saved = localStorage.getItem("vibu_esp32_url");
  if (saved && !cfg.esp32Url) esp32Input.value = saved;
}

async function connect() {
  const url = esp32Input.value.trim().replace(/\/$/, "");
  if (!url) return showToast("Enter ESP32 URL");
  setConnectionStatus("busy", "connecting");
  try {
    await api("/api/config", {
      method: "POST",
      body: JSON.stringify({ esp32Url: url }),
    });
    localStorage.setItem("vibu_esp32_url", url);
    await pingHealth();
    showToast("Connected to Vibu");
  } catch (e) {
    setConnectionStatus("offline", "error");
    showToast(e.message);
  }
}

async function pingHealth() {
  const data = await api("/api/health");
  setConnectionStatus("online", "online");
  $("#hIp").textContent = data.ip || "—";
  $("#hWifi").textContent = data.wifi || "—";
  $("#hNtp").textContent = data.ntp || "—";
  $("#hTouch").textContent = data.mac_known ? "paired" : "waiting";
  setScenePreview(data.scene);
  return data;
}

async function sendMood(mood) {
  setConnectionStatus("busy", "sending");
  try {
    const data = await api("/api/mood", {
      method: "POST",
      body: JSON.stringify({ mood }),
    });
    setMoodPreview(data.mood || mood);
    await refreshLog();
    setConnectionStatus("online", "online");
  } catch (e) {
    setConnectionStatus("offline", "error");
    showToast(e.message);
    await refreshLog();
  }
}

async function sendScene(scene) {
  setConnectionStatus("busy", "sending");
  try {
    const data = await api("/api/scene", {
      method: "POST",
      body: JSON.stringify({ scene }),
    });
    setScenePreview(data.scene || scene);
    await refreshLog();
    setConnectionStatus("online", "online");
  } catch (e) {
    setConnectionStatus("offline", "error");
    showToast(e.message);
    await refreshLog();
  }
}

async function sendDevEvent(kind) {
  setConnectionStatus("busy", "sending");
  const routes = {
    event: "/api/event",
    permission: "/api/permission",
    usage: "/api/usage",
  };
  const payloads = {
    event: { tool_name: "Read" },
    permission: { tool_name: "Bash" },
    usage: { tokens: 1280 },
  };
  try {
    const data = await api(routes[kind], {
      method: "POST",
      body: JSON.stringify(payloads[kind]),
    });
    if (data.mood) setMoodPreview(data.mood);
    await refreshLog();
    setConnectionStatus("online", "online");
  } catch (e) {
    setConnectionStatus("offline", "error");
    showToast(e.message);
    await refreshLog();
  }
}

function buildMoodGrid() {
  moodGrid.innerHTML = MOODS.map(
    (m) => `<button type="button" class="btn mood" data-mood="${m}">${m}</button>`
  ).join("");
  moodGrid.addEventListener("click", (e) => {
    const btn = e.target.closest("[data-mood]");
    if (btn) sendMood(btn.dataset.mood);
  });
}

sceneGrid.addEventListener("click", (e) => {
  const btn = e.target.closest("[data-scene]");
  if (btn) sendScene(btn.dataset.scene);
});

connectForm.addEventListener("submit", (e) => {
  e.preventDefault();
  connect();
});

document.querySelectorAll("[data-event]").forEach((btn) => {
  btn.addEventListener("click", () => sendDevEvent(btn.dataset.event));
});

$("#clearLog").addEventListener("click", () => {
  logEl.innerHTML = "";
});

async function init() {
  buildMoodGrid();
  setMoodPreview("idle");
  setScenePreview("face");
  setConnectionStatus("offline", "offline");
  await loadConfig();

  if (esp32Input.value) {
    try {
      await connect();
    } catch {
      /* user can retry */
    }
  }

  pollTimer = setInterval(async () => {
    await refreshLog();
    if (esp32Input.value) {
      try {
        await pingHealth();
      } catch {
        setConnectionStatus("offline", "offline");
      }
    }
  }, 5000);

  await refreshLog();
}

init();
