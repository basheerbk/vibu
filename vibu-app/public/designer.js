/* Vibu Dot-Matrix Emotion Designer
 * Client-side grid editor → C byte arrays + JSON matching vibu_face.h. */

const STORAGE_KEY = "vibu_designer_designs";
const OVERRIDE_KEY = "vibu_designer_emotion_overrides";
const VIBU_BG = "#a24000";
const VIBU_INK = "#000000";

// Stock emotion glyphs — must stay byte-identical to vibu_face.h EYE_* arrays.
// Shared blink (`EYE_IDLE_CLOSED`) is used by all moods on device.
const BLINK_CLOSED = [0x00, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x00];

const STOCK_EMOTIONS = [
  {
    id: "idle",
    label: "idle",
    cName: "EYE_IDLE_OPEN",
    mirror: false,
    note: "Default resting bars.",
    open: [0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00],
  },
  {
    id: "blink",
    label: "blink",
    cName: "EYE_IDLE_CLOSED",
    mirror: false,
    note: "Shared blink for every mood on the device.",
    open: BLINK_CLOSED.slice(),
  },
  {
    id: "happy",
    label: "happy",
    cName: "EYE_HAPPY_OPEN",
    mirror: true,
    note: "Left glyph = >; right eye is mirrored to <.",
    open: [0xC0, 0x70, 0x38, 0x1C, 0x1C, 0x38, 0x70, 0xC0],
  },
  {
    id: "thinking",
    label: "thinking",
    cName: "EYE_THINKING_OPEN",
    mirror: false,
    note: "Shifted right (look aside).",
    open: [0x00, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x00],
  },
  {
    id: "sleepy",
    label: "sleepy",
    cName: "EYE_SLEEPY_OPEN",
    mirror: false,
    note: "Only the eyes are editable here — zzZ is drawn by firmware.",
    open: [0x00, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x00],
  },
  {
    id: "surprised",
    label: "surprised",
    cName: "EYE_SURPRISED_OPEN",
    mirror: false,
    note: "Full filled eyes.",
    open: [0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF],
  },
  {
    id: "excited",
    label: "excited",
    cName: "EYE_EXCITED_OPEN",
    mirror: false,
    note: "Pulse normal ↔ up — frame 0 = normal, frame 1 = full (EYE_EXCITED_UP).",
    open: [0x3C, 0xFF, 0xFF, 0xE7, 0xE7, 0xFF, 0xFF, 0x3C],
    frames: [
      [0x3C, 0xFF, 0xFF, 0xE7, 0xE7, 0xFF, 0xFF, 0x3C],
      [0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF],
    ],
  },
  {
    id: "curious",
    label: "curious",
    cName: "EYE_CURIOUS_OPEN",
    mirror: false,
    note: "Zoom in/out pulse — frame 0 = in, frame 1 = out (EYE_CURIOUS_OUT in firmware).",
    open: [0x00, 0x3C, 0x7E, 0x66, 0x66, 0x7E, 0x3C, 0x00],
    frames: [
      [0x00, 0x3C, 0x7E, 0x66, 0x66, 0x7E, 0x3C, 0x00],
      [0x3C, 0xFF, 0xFF, 0xE7, 0xE7, 0xFF, 0xFF, 0x3C],
    ],
  },
  {
    id: "love",
    label: "love",
    cName: "EYE_LOVE_OPEN",
    mirror: false,
    note: "Heart-ish shape.",
    open: [0x66, 0xFF, 0xFF, 0xFF, 0x7E, 0x3C, 0x18, 0x00],
  },
  {
    id: "sad",
    label: "sad",
    cName: "EYE_SAD_OPEN",
    mirror: false,
    note: "Lower / drooped weight.",
    open: [0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00],
  },
  {
    id: "angry",
    label: "angry",
    cName: "EYE_ANGRY_OPEN",
    mirror: true,
    note: "Left slash \\ ; right eye mirrored to /.",
    open: [0x03, 0x0E, 0x1C, 0x38, 0x70, 0xE0, 0xC0, 0x00],
  },
];

const $ = (sel) => document.querySelector(sel);

const state = {
  name: "untitled",
  rows: 8,
  cols: 8,
  fps: 6,
  frames: [],
  frameIndex: 0,
  cellSize: 24,
  mirror: false,
  pair: true,
  loop: true,
  playing: false,
  paintValue: null, // 0|1 while dragging
  exportMode: "c",
  live: false,
  liveBusy: false,
  editingEmotion: null, // stock emotion id or null
  dirty: false,
};

let playTimer = null;

// -------- bit helpers (MSB = leftmost column, same as firmware) --------

function emptyFrame(rows, cols) {
  return Array(rows).fill(0);
}

function cloneFrame(frame) {
  return frame.slice();
}

function getBit(frame, row, col, cols) {
  const shift = cols - 1 - col;
  return (frame[row] >> shift) & 1;
}

function setBit(frame, row, col, cols, on) {
  const shift = cols - 1 - col;
  const mask = 1 << shift;
  if (on) frame[row] |= mask;
  else frame[row] &= ~mask;
}

function maxMask(cols) {
  if (cols >= 31) return 0xffffffff;
  return (1 << cols) - 1;
}

function normalizeFrame(frame, rows, cols) {
  const mask = maxMask(cols);
  const out = [];
  for (let r = 0; r < rows; r++) {
    out.push((frame[r] || 0) & mask);
  }
  return out;
}

function resizeFrames(frames, oldRows, oldCols, newRows, newCols) {
  return frames.map((frame) => {
    const next = emptyFrame(newRows, newCols);
    const copyRows = Math.min(oldRows, newRows);
    const copyCols = Math.min(oldCols, newCols);
    for (let r = 0; r < copyRows; r++) {
      for (let c = 0; c < copyCols; c++) {
        if (getBit(frame, r, c, oldCols)) setBit(next, r, c, newCols, 1);
      }
    }
    return next;
  });
}

function currentFrame() {
  return state.frames[state.frameIndex];
}

function ensureFrames() {
  if (!state.frames.length) {
    state.frames = [emptyFrame(state.rows, state.cols)];
    state.frameIndex = 0;
  }
}

// -------- toast --------

function showToast(msg) {
  const el = $("#toast");
  el.textContent = msg;
  el.hidden = false;
  clearTimeout(showToast._t);
  showToast._t = setTimeout(() => {
    el.hidden = true;
  }, 2200);
}

function markDirty() {
  state.dirty = true;
  refreshEmotionChrome();
}

function clearDirty() {
  state.dirty = false;
  refreshEmotionChrome();
}

// -------- stock emotions (edit / override) --------

function loadOverrides() {
  try {
    return JSON.parse(localStorage.getItem(OVERRIDE_KEY) || "{}");
  } catch {
    return {};
  }
}

function saveOverrides(map) {
  localStorage.setItem(OVERRIDE_KEY, JSON.stringify(map));
}

function getEmotionDef(id) {
  return STOCK_EMOTIONS.find((e) => e.id === id) || null;
}

function emotionOpenGlyph(id) {
  const def = getEmotionDef(id);
  if (!def) return null;
  const overrides = loadOverrides();
  if (overrides[id]?.open && Array.isArray(overrides[id].open)) {
    return normalizeFrame(overrides[id].open, 8, 8);
  }
  return def.open.slice();
}

function emotionIsCustomized(id) {
  return !!loadOverrides()[id];
}

function framesEqual(a, b) {
  if (!a || !b || a.length !== b.length) return false;
  for (let i = 0; i < a.length; i++) if ((a[i] | 0) !== (b[i] | 0)) return false;
  return true;
}

function confirmLeaveEmotion() {
  if (!state.dirty || !state.editingEmotion) return true;
  return window.confirm(
    `“${state.editingEmotion}” has unsaved edits. Discard and switch?`
  );
}

function applyEmotionUi(def) {
  state.mirror = !!def.mirror;
  state.pair = true;
  const mirrorEl = $("#mirrorToggle");
  const pairEl = $("#pairToggle");
  if (mirrorEl) mirrorEl.checked = state.mirror;
  if (pairEl) pairEl.checked = state.pair;
  const hint = $("#emotionHint");
  if (hint) hint.textContent = def.note;
}

function loadStockEmotion(id, { force = false } = {}) {
  const def = getEmotionDef(id);
  if (!def) return;
  if (!force && !confirmLeaveEmotion()) return;

  stopPlayback();
  const includeBlink = $("#blinkFrameToggle")?.checked && id !== "blink";
  const overrides = loadOverrides()[id];
  let frames;
  if (overrides?.frames?.length) {
    frames = overrides.frames.map((f) => normalizeFrame(f, 8, 8));
  } else if (def.frames?.length) {
    // Stock multi-frame emotions (e.g. curious zoom in/out).
    frames = def.frames.map((f) => normalizeFrame(f, 8, 8));
    if (includeBlink) frames.push(BLINK_CLOSED.slice());
  } else {
    const open = emotionOpenGlyph(id);
    frames = [open.slice()];
    if (includeBlink) frames.push(BLINK_CLOSED.slice());
  }

  state.rows = 8;
  state.cols = 8;
  state.frames = frames;
  state.frameIndex = 0;
  state.editingEmotion = id;
  state.name = def.cName;
  state.fps = Math.max(1, Number($("#fpsInput")?.value) || 6);
  $("#designName").value = def.cName;
  $("#rowsInput").value = 8;
  $("#colsInput").value = 8;
  applyEmotionUi(def);
  clearDirty();
  redrawAll();
  showToast(
    emotionIsCustomized(id)
      ? `Loaded customized “${id}”`
      : `Loaded stock “${id}”`
  );
}

function saveCurrentEmotion() {
  if (!state.editingEmotion) {
    showToast("Pick a stock emotion first");
    return;
  }
  if (state.rows !== 8 || state.cols !== 8) {
    showToast("Emotions must stay 8×8 — resize first");
    return;
  }
  ensureFrames();
  const open = normalizeFrame(state.frames[0], 8, 8);
  const def = getEmotionDef(state.editingEmotion);
  const stock = def.open;
  const overrides = loadOverrides();

  // Don't keep an override that matches the factory glyph exactly.
  if (framesEqual(open, stock)) {
    delete overrides[state.editingEmotion];
    saveOverrides(overrides);
    // Keep in library under C name too.
    const lib = loadLibrary();
    delete lib[def.cName];
    saveLibrary(lib);
    clearDirty();
    renderEmotionGrid();
    renderSavedList();
    refreshExport();
    showToast(`“${state.editingEmotion}” matches stock — override cleared`);
    scheduleLivePush(0);
    return;
  }

  overrides[state.editingEmotion] = {
    open,
    // Optional blink animation from timeline (ignored by firmware unless you paste both).
    frames: state.frames.map((f) => normalizeFrame(f, 8, 8)),
    fps: state.fps,
    mirror: state.mirror,
    updatedAt: new Date().toISOString(),
  };
  saveOverrides(overrides);

  // Also mirror into the general save library under the C symbol name.
  state.name = def.cName;
  $("#designName").value = def.cName;
  const lib = loadLibrary();
  lib[def.cName] = designObject();
  saveLibrary(lib);

  clearDirty();
  renderEmotionGrid();
  renderSavedList();
  refreshExport();
  showToast(`Saved “${state.editingEmotion}” — copy C into vibu_face.h`);
  scheduleLivePush(0);
}

function resetStockEmotion() {
  if (!state.editingEmotion) {
    showToast("Pick a stock emotion first");
    return;
  }
  if (!window.confirm(`Reset “${state.editingEmotion}” to the factory glyph?`)) return;
  const overrides = loadOverrides();
  const def = getEmotionDef(state.editingEmotion);
  delete overrides[state.editingEmotion];
  saveOverrides(overrides);
  if (def) {
    const lib = loadLibrary();
    delete lib[def.cName];
    saveLibrary(lib);
  }
  loadStockEmotion(state.editingEmotion, { force: true });
  renderSavedList();
  showToast(`Reset “${state.editingEmotion}” to stock`);
}

function refreshEmotionChrome() {
  const active = $("#emotionActive");
  if (active) {
    const tag = state.editingEmotion || "none";
    active.textContent = state.dirty && state.editingEmotion ? `${tag} · unsaved` : tag;
  }
  renderEmotionGrid();
}

function renderEmotionGrid() {
  const host = $("#emotionGrid");
  if (!host) return;
  host.innerHTML = STOCK_EMOTIONS.map((e) => {
    const custom = emotionIsCustomized(e.id) ? " customized" : "";
    const active = state.editingEmotion === e.id ? " active" : "";
    return `<button type="button" class="btn emotion${custom}${active}" data-emotion="${e.id}" title="${escapeAttr(e.note)}">${e.label}</button>`;
  }).join("");
}

function exportEmotionPatch() {
  // One-shot paste pack: every customized emotion (or the active one).
  const overrides = loadOverrides();
  const ids = Object.keys(overrides);
  const targets = ids.length
    ? ids
    : state.editingEmotion
      ? [state.editingEmotion]
      : [];
  if (!targets.length) {
    return "// No customized emotions yet — edit one and click Save emotion.";
  }
  const lines = [
    "// Paste these arrays into vibu_face.h (replace the matching EYE_* symbols).",
    "// Shared blink: EYE_IDLE_CLOSED. Mirror moods: happy, angry (right eye mirrored in firmware).",
    "",
  ];
  for (const id of targets) {
    const def = getEmotionDef(id);
    if (!def) continue;
    const open = emotionOpenGlyph(id);
    const vals = open.map((v) => hexByte(v)).join(", ");
    lines.push(`// ${id}${def.mirror ? " (mirror right eye)" : ""}`);
    lines.push(`static const uint8_t ${def.cName}[] = {`);
    lines.push(`  ${vals},`);
    lines.push(`};`);
    lines.push("");
  }
  return lines.join("\n");
}

// -------- live ESP32 preview --------

let liveTimer = null;
let livePending = false;

function setLiveStatus(text, ok) {
  const el = $("#liveStatus");
  if (!el) return;
  el.textContent = text;
  el.style.color = ok === true ? "var(--ok)" : ok === false ? "var(--err)" : "var(--muted)";
}

function previewPayload() {
  ensureFrames();
  // Send all frames so the device can animate while Live is on.
  const frames = state.frames.map((f) => normalizeFrame(f, state.rows, state.cols));
  return {
    rows: state.rows,
    cols: state.cols,
    fps: state.fps,
    mirror: state.mirror,
    pair: state.pair && state.cols <= 8,
    frames,
  };
}

async function pushLiveNow() {
  if (!state.live) return;
  if (state.liveBusy) {
    livePending = true;
    return;
  }
  state.liveBusy = true;
  setLiveStatus("pushing…");
  try {
    // Confirm the Node ↔ ESP32 URL is configured before blaming the board.
    const cfg = await fetch("/api/config").then((r) => r.json()).catch(() => ({}));
    if (!cfg.esp32Url) {
      throw new Error("set ESP32 URL in Control Panel");
    }

    const res = await fetch("/api/preview", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(previewPayload()),
    });
    const data = await res.json().catch(() => ({}));
    if (!res.ok) {
      // Classic symptom: Control Panel /health works, but this board firmware
      // was flashed before POST /preview existed → Express/ESP32 404 "Not Found".
      if (res.status === 404) {
        throw new Error("flash latest firmware (/preview missing)");
      }
      throw new Error(data.error || res.statusText || `HTTP ${res.status}`);
    }
    setLiveStatus("on device", true);
  } catch (e) {
    setLiveStatus(e.message || "error", false);
  } finally {
    state.liveBusy = false;
    if (livePending) {
      livePending = false;
      scheduleLivePush(40);
    }
  }
}

function scheduleLivePush(delayMs = 120) {
  if (!state.live) return;
  clearTimeout(liveTimer);
  liveTimer = setTimeout(() => {
    pushLiveNow();
  }, delayMs);
}

async function setLiveEnabled(on) {
  state.live = !!on;
  if (!state.live) {
    clearTimeout(liveTimer);
    setLiveStatus("off");
    // Restore face scene so the robot isn't stuck on the last glyph.
    try {
      await fetch("/api/scene", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ scene: "face" }),
      });
    } catch {
      /* ignore — user may not be connected */
    }
    return;
  }
  setLiveStatus("connecting…");
  await pushLiveNow();
}

// -------- editor canvas --------

function syncCanvasSize(canvas, rows, cols, cell) {
  canvas.width = cols * cell;
  canvas.height = rows * cell;
}

function drawGridOnCanvas(canvas, frame, rows, cols, cell, opts = {}) {
  const ctx = canvas.getContext("2d");
  const { preview = false, mirror = false } = opts;

  ctx.fillStyle = preview ? VIBU_BG : "#0a0a0b";
  ctx.fillRect(0, 0, canvas.width, canvas.height);

  const pad = preview ? Math.max(1, Math.floor(cell * 0.15)) : Math.max(1, Math.floor(cell * 0.12));
  const radius = preview ? Math.max(0, Math.floor(cell * 0.2)) : 2;

  for (let r = 0; r < rows; r++) {
    for (let c = 0; c < cols; c++) {
      const drawC = mirror ? cols - 1 - c : c;
      const on = getBit(frame, r, c, cols);
      const x = drawC * cell + pad;
      const y = r * cell + pad;
      const size = cell - pad * 2;

      if (preview) {
        if (!on) continue;
        ctx.fillStyle = VIBU_INK;
        roundRect(ctx, x, y, size, size, Math.min(radius, size / 2));
        ctx.fill();
      } else {
        ctx.fillStyle = on ? "#c85a20" : "#1a1a1e";
        roundRect(ctx, x, y, size, size, Math.min(radius, size / 2));
        ctx.fill();
        if (!on) {
          ctx.strokeStyle = "#2a2a30";
          ctx.lineWidth = 1;
          ctx.stroke();
        }
      }
    }
  }
}

function roundRect(ctx, x, y, w, h, r) {
  const rr = Math.max(0, Math.min(r, w / 2, h / 2));
  ctx.beginPath();
  ctx.moveTo(x + rr, y);
  ctx.arcTo(x + w, y, x + w, y + h, rr);
  ctx.arcTo(x + w, y + h, x, y + h, rr);
  ctx.arcTo(x, y + h, x, y, rr);
  ctx.arcTo(x, y, x + w, y, rr);
  ctx.closePath();
}

function redrawEditor() {
  ensureFrames();
  const canvas = $("#editorCanvas");
  syncCanvasSize(canvas, state.rows, state.cols, state.cellSize);
  drawGridOnCanvas(canvas, currentFrame(), state.rows, state.cols, state.cellSize, {
    preview: false,
  });
  $("#frameLabel").textContent = `frame ${state.frameIndex + 1} / ${state.frames.length}`;
}

function redrawPreview() {
  ensureFrames();
  const canvas = $("#previewCanvas");
  // Fit preview into bezel with a fixed cell size derived from frame size
  const maxW = 200;
  const maxH = 140;
  const cell = Math.max(4, Math.min(
    Math.floor(maxW / state.cols),
    Math.floor(maxH / state.rows)
  ));
  syncCanvasSize(canvas, state.rows, state.cols, cell);
  drawGridOnCanvas(canvas, currentFrame(), state.rows, state.cols, cell, {
    preview: true,
    mirror: state.mirror,
  });
}

function redrawAll() {
  redrawEditor();
  redrawPreview();
  renderTimeline();
  refreshExport();
  scheduleLivePush();
}

// -------- pointer paint --------

function canvasToCell(canvas, clientX, clientY) {
  const rect = canvas.getBoundingClientRect();
  const scaleX = canvas.width / rect.width;
  const scaleY = canvas.height / rect.height;
  const x = (clientX - rect.left) * scaleX;
  const y = (clientY - rect.top) * scaleY;
  const col = Math.floor(x / state.cellSize);
  const row = Math.floor(y / state.cellSize);
  if (row < 0 || col < 0 || row >= state.rows || col >= state.cols) return null;
  return { row, col };
}

function paintAt(row, col) {
  const frame = currentFrame();
  if (state.paintValue === null) {
    const cur = getBit(frame, row, col, state.cols);
    state.paintValue = cur ? 0 : 1;
  }
  setBit(frame, row, col, state.cols, state.paintValue);
  redrawEditor();
  redrawPreview();
}

function bindEditorPaint() {
  const canvas = $("#editorCanvas");
  let down = false;

  canvas.addEventListener("pointerdown", (e) => {
    if (state.playing) stopPlayback();
    down = true;
    canvas.setPointerCapture(e.pointerId);
    const cell = canvasToCell(canvas, e.clientX, e.clientY);
    if (cell) paintAt(cell.row, cell.col);
  });
  canvas.addEventListener("pointermove", (e) => {
    if (!down) return;
    const cell = canvasToCell(canvas, e.clientX, e.clientY);
    if (cell) paintAt(cell.row, cell.col);
  });
  const end = () => {
    if (down) {
      markDirty();
      renderTimeline();
      refreshExport();
      scheduleLivePush(80);
    }
    down = false;
    state.paintValue = null;
  };
  canvas.addEventListener("pointerup", end);
  canvas.addEventListener("pointercancel", end);
}

// -------- tools --------

function clearFrame() {
  state.frames[state.frameIndex] = emptyFrame(state.rows, state.cols);
  markDirty();
  redrawAll();
}

function invertFrame() {
  const mask = maxMask(state.cols);
  const frame = currentFrame();
  for (let r = 0; r < state.rows; r++) frame[r] = (~frame[r]) & mask;
  markDirty();
  redrawAll();
}

function flipHorizontal() {
  const frame = currentFrame();
  const next = emptyFrame(state.rows, state.cols);
  for (let r = 0; r < state.rows; r++) {
    for (let c = 0; c < state.cols; c++) {
      if (getBit(frame, r, c, state.cols)) {
        setBit(next, r, state.cols - 1 - c, state.cols, 1);
      }
    }
  }
  state.frames[state.frameIndex] = next;
  markDirty();
  redrawAll();
}

function flipVertical() {
  const frame = currentFrame();
  const next = emptyFrame(state.rows, state.cols);
  for (let r = 0; r < state.rows; r++) {
    for (let c = 0; c < state.cols; c++) {
      if (getBit(frame, r, c, state.cols)) {
        setBit(next, state.rows - 1 - r, c, state.cols, 1);
      }
    }
  }
  state.frames[state.frameIndex] = next;
  markDirty();
  redrawAll();
}

// -------- resize / presets --------

function applyResize(newRows, newCols) {
  newRows = Math.max(1, Math.min(32, newRows | 0));
  newCols = Math.max(1, Math.min(16, newCols | 0));
  if (state.editingEmotion && (newRows !== 8 || newCols !== 8)) {
    if (
      !window.confirm(
        "Stock emotions must be 8×8 for firmware. Resize anyway and leave emotion mode?"
      )
    ) {
      $("#rowsInput").value = state.rows;
      $("#colsInput").value = state.cols;
      return;
    }
    state.editingEmotion = null;
  }
  state.frames = resizeFrames(state.frames, state.rows, state.cols, newRows, newCols);
  state.rows = newRows;
  state.cols = newCols;
  if (state.frameIndex >= state.frames.length) state.frameIndex = state.frames.length - 1;
  $("#rowsInput").value = newRows;
  $("#colsInput").value = newCols;
  markDirty();
  redrawAll();
}

function applyPreset(kind) {
  if (kind === "eye") applyResize(8, 8);
  else if (kind === "font") {
    if (!confirmLeaveEmotion()) return;
    state.editingEmotion = null;
    clearDirty();
    applyResize(11, 8);
  }
}

// -------- timeline --------

function renderTimeline() {
  const host = $("#timeline");
  host.innerHTML = "";
  state.frames.forEach((frame, i) => {
    const thumb = document.createElement("button");
    thumb.type = "button";
    thumb.className = "thumb" + (i === state.frameIndex ? " active" : "");
    thumb.title = `Frame ${i + 1}`;

    const canvas = document.createElement("canvas");
    const cell = Math.max(3, Math.min(8, Math.floor(56 / Math.max(state.rows, state.cols))));
    syncCanvasSize(canvas, state.rows, state.cols, cell);
    drawGridOnCanvas(canvas, frame, state.rows, state.cols, cell, { preview: true });

    const label = document.createElement("span");
    label.textContent = String(i + 1);

    thumb.appendChild(canvas);
    thumb.appendChild(label);
    thumb.addEventListener("click", () => {
      if (state.playing) stopPlayback();
      state.frameIndex = i;
      redrawAll();
    });
    host.appendChild(thumb);
  });
}

function addBlankFrame() {
  state.frames.splice(state.frameIndex + 1, 0, emptyFrame(state.rows, state.cols));
  state.frameIndex += 1;
  markDirty();
  redrawAll();
}

function duplicateFrame() {
  state.frames.splice(state.frameIndex + 1, 0, cloneFrame(currentFrame()));
  state.frameIndex += 1;
  markDirty();
  redrawAll();
}

function deleteFrame() {
  if (state.frames.length <= 1) {
    showToast("Need at least one frame");
    return;
  }
  state.frames.splice(state.frameIndex, 1);
  if (state.frameIndex >= state.frames.length) state.frameIndex = state.frames.length - 1;
  markDirty();
  redrawAll();
}

function moveFrame(delta) {
  const i = state.frameIndex;
  const j = i + delta;
  if (j < 0 || j >= state.frames.length) return;
  const tmp = state.frames[i];
  state.frames[i] = state.frames[j];
  state.frames[j] = tmp;
  state.frameIndex = j;
  markDirty();
  redrawAll();
}

// -------- playback --------

function stopPlayback() {
  state.playing = false;
  if (playTimer) {
    clearInterval(playTimer);
    playTimer = null;
  }
  $("#playBtn").textContent = "Play";
}

function startPlayback() {
  stopPlayback();
  state.playing = true;
  $("#playBtn").textContent = "Pause";
  const fps = Math.max(1, Math.min(30, Number($("#fpsInput").value) || 6));
  state.fps = fps;
  // Device animates locally from the pushed frame list; also keep UI timeline in sync.
  scheduleLivePush(0);
  playTimer = setInterval(() => {
    if (state.frameIndex >= state.frames.length - 1) {
      if (state.loop) state.frameIndex = 0;
      else {
        stopPlayback();
        return;
      }
    } else {
      state.frameIndex += 1;
    }
    redrawEditor();
    redrawPreview();
    renderTimeline();
  }, Math.round(1000 / fps));
}

function togglePlayback() {
  if (state.playing) stopPlayback();
  else startPlayback();
}

// -------- export --------

function sanitizeCName(name) {
  let n = String(name || "glyph").trim().replace(/[^A-Za-z0-9_]/g, "_");
  if (!/^[A-Za-z_]/.test(n)) n = "EYE_" + n;
  return n.toUpperCase();
}

function hexByte(n) {
  return "0x" + (n & 0xff).toString(16).toUpperCase().padStart(2, "0");
}

function hexWord(n, cols) {
  if (cols <= 8) return hexByte(n);
  const width = Math.ceil(cols / 4);
  return "0x" + (n >>> 0).toString(16).toUpperCase().padStart(Math.max(2, width), "0");
}

function designObject() {
  const obj = {
    name: state.name || "untitled",
    rows: state.rows,
    cols: state.cols,
    fps: state.fps,
    frames: state.frames.map((f) => normalizeFrame(f, state.rows, state.cols)),
  };
  if (state.editingEmotion) obj.emotion = state.editingEmotion;
  return obj;
}

function exportC() {
  const def = state.editingEmotion ? getEmotionDef(state.editingEmotion) : null;
  // Emotion edits: firmware only uses the open glyph (frame 0). Keep the C
  // symbol name exact so it pastes over the array in vibu_face.h.
  if (def && state.rows === 8 && state.cols === 8) {
    const open = normalizeFrame(state.frames[0], 8, 8);
    const vals = open.map((v) => hexByte(v)).join(", ");
    const lines = [
      `// ${def.id} · 8×8 · MSB = leftmost · replace ${def.cName} in vibu_face.h`,
      def.mirror ? `// Right eye is mirrored in firmware (eyeUsesMirror).` : `// Drawn as an identical pair (no mirror).`,
      def.id === "sleepy" ? `// zzZ overlay is firmware-only — not part of this glyph.` : null,
      def.id === "blink" ? `// Shared blink used by every mood.` : null,
      `static const uint8_t ${def.cName}[] = {`,
      `  ${vals},`,
      `};`,
    ].filter(Boolean);
    return lines.join("\n");
  }

  const name = sanitizeCName(state.name || "GLYPH");
  const type = state.cols <= 8 ? "uint8_t" : "uint16_t";
  const lines = [];
  lines.push(`// ${state.rows} rows × ${state.cols} cols · MSB = leftmost · ${state.frames.length} frame(s)`);
  if (state.frames.length === 1) {
    const vals = currentFrame().map((v) => hexWord(v, state.cols)).join(", ");
    lines.push(`static const ${type} ${name}[] = {`);
    lines.push(`  ${vals},`);
    lines.push(`};`);
  } else {
    state.frames.forEach((frame, i) => {
      const vals = frame.map((v) => hexWord(v, state.cols)).join(", ");
      lines.push(`static const ${type} ${name}_F${i}[] = {`);
      lines.push(`  ${vals},`);
      lines.push(`};`);
      lines.push("");
    });
    const ptrs = state.frames.map((_, i) => `${name}_F${i}`).join(", ");
    lines.push(`static const ${type}* const ${name}_FRAMES[] = { ${ptrs} };`);
    lines.push(`static const uint8_t ${name}_FRAME_COUNT = ${state.frames.length};`);
  }
  return lines.join("\n");
}

function exportJSON() {
  const obj = designObject();
  if (state.editingEmotion) obj.emotion = state.editingEmotion;
  return JSON.stringify(obj, null, 2);
}

function refreshExport() {
  const out = $("#exportOut");
  if (state.exportMode === "c") out.value = exportC();
  else if (state.exportMode === "patch") out.value = exportEmotionPatch();
  else out.value = exportJSON();
}

async function copyExport() {
  refreshExport();
  try {
    await navigator.clipboard.writeText($("#exportOut").value);
    showToast("Copied to clipboard");
  } catch {
    $("#exportOut").select();
    showToast("Select & copy manually");
  }
}

function downloadBlob(filename, text, mime) {
  const blob = new Blob([text], { type: mime });
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob);
  a.download = filename;
  a.click();
  URL.revokeObjectURL(a.href);
}

function downloadExport() {
  refreshExport();
  const base = (state.name || "design").replace(/[^\w.-]+/g, "_");
  if (state.exportMode === "json") {
    downloadBlob(`${base}.json`, $("#exportOut").value, "application/json");
  } else {
    downloadBlob(
      state.exportMode === "patch" ? "vibu_emotion_patch.h" : `${base}.h`,
      $("#exportOut").value,
      "text/plain"
    );
  }
}

// -------- save / load --------

function loadLibrary() {
  try {
    return JSON.parse(localStorage.getItem(STORAGE_KEY) || "{}");
  } catch {
    return {};
  }
}

function saveLibrary(lib) {
  localStorage.setItem(STORAGE_KEY, JSON.stringify(lib));
}

function renderSavedList() {
  const lib = loadLibrary();
  const host = $("#savedList");
  const names = Object.keys(lib).sort();
  if (!names.length) {
    host.innerHTML = `<p class="hint">No saved designs yet.</p>`;
    return;
  }
  host.innerHTML = names
    .map(
      (n) => `
    <div class="saved-item">
      <button type="button" class="btn ghost saved-load" data-name="${escapeAttr(n)}">${escapeHtml(n)}</button>
      <button type="button" class="btn text saved-del" data-name="${escapeAttr(n)}" title="Delete">×</button>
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

function escapeAttr(s) {
  return String(s).replace(/"/g, "&quot;");
}

function saveCurrent() {
  const name = ($("#designName").value || "").trim();
  if (!name) {
    showToast("Enter a design name");
    return;
  }
  state.name = name;
  const lib = loadLibrary();
  lib[name] = designObject();
  saveLibrary(lib);
  renderSavedList();
  refreshExport();
  showToast(`Saved “${name}”`);
}

function loadDesign(obj) {
  if (!obj || !Array.isArray(obj.frames) || !obj.frames.length) {
    showToast("Invalid design");
    return;
  }
  stopPlayback();
  state.name = obj.name || "untitled";
  state.rows = Math.max(1, Math.min(32, obj.rows | 0 || 8));
  state.cols = Math.max(1, Math.min(16, obj.cols | 0 || 8));
  state.fps = Math.max(1, Math.min(30, obj.fps | 0 || 6));
  state.frames = obj.frames.map((f) => normalizeFrame(f, state.rows, state.cols));
  state.frameIndex = 0;
  // Re-enter emotion mode when loading a known emotion glyph / override.
  const match =
    STOCK_EMOTIONS.find((e) => e.id === obj.emotion || e.cName === state.name) || null;
  state.editingEmotion = match ? match.id : null;
  if (match) applyEmotionUi(match);
  $("#designName").value = state.name;
  $("#rowsInput").value = state.rows;
  $("#colsInput").value = state.cols;
  $("#fpsInput").value = state.fps;
  clearDirty();
  redrawAll();
  showToast(`Loaded “${state.name}”`);
}

function deleteDesign(name) {
  const lib = loadLibrary();
  delete lib[name];
  saveLibrary(lib);
  renderSavedList();
  showToast(`Deleted “${name}”`);
}

function exportAllDesigns() {
  const lib = loadLibrary();
  downloadBlob("vibu-designs.json", JSON.stringify(lib, null, 2), "application/json");
}

function importDesigns(text) {
  let data;
  try {
    data = JSON.parse(text);
  } catch {
    showToast("Invalid JSON");
    return;
  }
  // Accept either a single design or a library map
  if (Array.isArray(data.frames)) {
    const lib = loadLibrary();
    const name = data.name || "imported";
    lib[name] = data;
    saveLibrary(lib);
    loadDesign(data);
  } else if (data && typeof data === "object") {
    const lib = loadLibrary();
    Object.assign(lib, data);
    saveLibrary(lib);
    renderSavedList();
    showToast("Imported library");
  } else {
    showToast("Unrecognized JSON shape");
    return;
  }
  renderSavedList();
}

// -------- bind UI --------

function bindUI() {
  $("#resizeBtn").addEventListener("click", () => {
    applyResize(Number($("#rowsInput").value), Number($("#colsInput").value));
  });

  document.querySelectorAll("[data-preset]").forEach((btn) => {
    btn.addEventListener("click", () => applyPreset(btn.dataset.preset));
  });

  $("#emotionGrid").addEventListener("click", (e) => {
    const btn = e.target.closest("[data-emotion]");
    if (btn) loadStockEmotion(btn.dataset.emotion);
  });
  $("#saveEmotionBtn").addEventListener("click", saveCurrentEmotion);
  $("#resetEmotionBtn").addEventListener("click", resetStockEmotion);
  $("#blinkFrameToggle").addEventListener("change", () => {
    if (!state.editingEmotion) return;
    // Rebuild timeline from the current open glyph + optional blink without wiping edits.
    const open = normalizeFrame(state.frames[0] || emptyFrame(8, 8), state.rows, state.cols);
    const includeBlink = $("#blinkFrameToggle").checked && state.editingEmotion !== "blink";
    state.frames = includeBlink ? [open, BLINK_CLOSED.slice()] : [open];
    state.frameIndex = 0;
    markDirty();
    redrawAll();
  });

  $("#clearBtn").addEventListener("click", clearFrame);
  $("#invertBtn").addEventListener("click", invertFrame);
  $("#flipHBtn").addEventListener("click", flipHorizontal);
  $("#flipVBtn").addEventListener("click", flipVertical);

  const cellSize = $("#cellSize");
  cellSize.addEventListener("input", () => {
    state.cellSize = Number(cellSize.value);
    $("#cellSizeLabel").textContent = `${state.cellSize}px`;
    redrawEditor();
  });

  $("#mirrorToggle").addEventListener("change", (e) => {
    state.mirror = e.target.checked;
    redrawPreview();
    scheduleLivePush();
  });

  $("#pairToggle").addEventListener("change", (e) => {
    state.pair = e.target.checked;
    scheduleLivePush();
  });

  $("#liveToggle").addEventListener("change", (e) => {
    setLiveEnabled(e.target.checked);
  });
  $("#pushLiveBtn").addEventListener("click", () => {
    if (!state.live) {
      $("#liveToggle").checked = true;
      setLiveEnabled(true);
    } else {
      pushLiveNow();
    }
  });

  $("#playBtn").addEventListener("click", togglePlayback);
  $("#fpsInput").addEventListener("change", () => {
    state.fps = Math.max(1, Math.min(30, Number($("#fpsInput").value) || 6));
    if (state.playing) startPlayback();
    refreshExport();
    scheduleLivePush();
  });
  $("#loopToggle").addEventListener("change", (e) => {
    state.loop = e.target.checked;
  });

  $("#addFrameBtn").addEventListener("click", addBlankFrame);
  $("#dupFrameBtn").addEventListener("click", duplicateFrame);
  $("#delFrameBtn").addEventListener("click", deleteFrame);
  $("#moveLeftBtn").addEventListener("click", () => moveFrame(-1));
  $("#moveRightBtn").addEventListener("click", () => moveFrame(1));

  $("#saveBtn").addEventListener("click", saveCurrent);
  $("#designName").addEventListener("change", () => {
    state.name = $("#designName").value.trim() || "untitled";
    refreshExport();
  });

  $("#savedList").addEventListener("click", (e) => {
    const loadBtn = e.target.closest(".saved-load");
    if (loadBtn) {
      const lib = loadLibrary();
      loadDesign(lib[loadBtn.dataset.name]);
      return;
    }
    const delBtn = e.target.closest(".saved-del");
    if (delBtn) deleteDesign(delBtn.dataset.name);
  });

  $("#exportAllBtn").addEventListener("click", exportAllDesigns);
  $("#importBtn").addEventListener("click", () => $("#importFile").click());
  $("#importFile").addEventListener("change", async (e) => {
    const file = e.target.files?.[0];
    if (!file) return;
    const text = await file.text();
    importDesigns(text);
    e.target.value = "";
  });

  document.querySelectorAll(".export-tab").forEach((btn) => {
    btn.addEventListener("click", () => {
      document.querySelectorAll(".export-tab").forEach((b) => b.classList.remove("active"));
      btn.classList.add("active");
      state.exportMode = btn.dataset.export;
      refreshExport();
    });
  });

  $("#copyExportBtn").addEventListener("click", copyExport);
  $("#downloadExportBtn").addEventListener("click", downloadExport);

  bindEditorPaint();
}

function init() {
  state.frames = [emptyFrame(8, 8)];
  state.frameIndex = 0;
  $("#designName").value = "untitled";
  $("#cellSizeLabel").textContent = `${state.cellSize}px`;
  bindUI();
  renderEmotionGrid();
  renderSavedList();
  // Start on idle so Customize is one click away from a real glyph.
  loadStockEmotion("idle", { force: true });
}

init();
