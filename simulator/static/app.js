/* BirdieNet live dashboard. Vanilla ES2020, no build step. */

const $ = (id) => document.getElementById(id);
const fmt = (n) => new Intl.NumberFormat().format(n);

const ui = {
  history: [],
  last: null,
  speed: 10,
  tab: "v2",
  polling: null,
  lastEvent: "",
};

/* ------------------------------------------------------------ transport */

function setConn(on, text) {
  const dot = $("conn");
  dot.classList.toggle("on", on);
  $("connText").textContent = text;
}

function render(data) {
  ui.last = data;
  $("site").textContent = data.site;
  $("date").textContent = data.date;
  $("clock").textContent = data.now;

  $("kpiOccupancy").textContent = fmt(data.totals.occupancy);
  $("kpiOccupancySub").textContent = `${fmt(data.totals.in)} in / ${fmt(data.totals.out)} out`;
  $("kpiRate").textContent = data.totals.rate_per_min.toFixed(1);
  $("kpiBirdie").textContent = birdieLabel(data.birdie.state);
  $("kpiBirdieSub").textContent = birdieSub(data.birdie);
  $("kpiTempo").textContent = data.tempo.score;
  $("kpiTempoSub").textContent = `${data.tempo.band} movement`;

  $("pause").textContent = data.running ? "Pause" : "Resume";
  ui.speed = data.speed;
  document.querySelectorAll("#speed button").forEach((b) => {
    b.classList.toggle("on", Number(b.dataset.speed) === Number(data.speed));
  });

  renderNodes(data.nodes);
  renderBirdie(data.birdie);
  renderTempo(data.tempo);
  renderFrame(data.frame, data.legacy);
  renderEvents(data.events);

  if (Array.isArray(data.history)) ui.history = data.history;
  drawChart();
}

function startPolling() {
  if (ui.polling) return;
  setConn(false, "polling");
  ui.polling = setInterval(async () => {
    try {
      const response = await fetch("/api/state");
      render(await response.json());
      setConn(true, "polling");
    } catch {
      setConn(false, "offline");
    }
  }, 800);
}

function stopPolling() {
  if (ui.polling) {
    clearInterval(ui.polling);
    ui.polling = null;
  }
}

function connect() {
  if (!window.EventSource) {
    startPolling();
    return;
  }
  const source = new EventSource("/events");
  let received = false;
  source.onopen = () => {
    received = true;
    setConn(true, "live");
    stopPolling();
  };
  source.onmessage = (event) => {
    received = true;
    setConn(true, "live");
    try {
      render(JSON.parse(event.data));
    } catch (error) {
      console.error(error);
    }
  };
  source.onerror = () => {
    setConn(false, "reconnecting");
    if (!received) startPolling();
  };
}

async function post(path, body) {
  try {
    const response = await fetch(path, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(body || {}),
    });
    if (!response.ok) throw new Error(await response.text());
    return await response.json().catch(() => ({}));
  } catch (error) {
    console.error(path, error);
    setConn(false, "action failed");
  }
}

/* ------------------------------------------------------------ nodes */

const nodeCards = new Map();

function renderNodes(nodes) {
  const container = $("nodes");
  nodes.forEach((node) => {
    let card = nodeCards.get(node.id);
    if (!card) {
      card = document.createElement("article");
      card.className = "node";
      card.innerHTML = `
        <header><span class="name"></span><span class="id">#0</span></header>
        <div class="big"><b>0</b><span>people</span></div>
        <div class="sensors">
          <div class="sensor" data-ch="a"><i class="led"></i>A</div>
          <div class="sensor" data-ch="b"><i class="led"></i>B</div>
        </div>
        <div class="meta"><span class="in">in 0</span><span class="out">out 0</span></div>
        <span class="state-pill">no motion</span>
        <button class="inject" title="Send one visitor through this zone">+1</button>`;
      card.querySelector(".inject").addEventListener("click", () =>
        post("/api/inject", { count: 1, zone: node.id })
      );
      container.appendChild(card);
      nodeCards.set(node.id, card);
    }

    card.querySelector(".name").textContent = node.name;
    card.querySelector(".id").textContent = `#${node.id}`;
    card.querySelector(".big b").textContent = fmt(node.occupancy);
    card.querySelector(".in").textContent = `in ${fmt(node.in)}`;
    card.querySelector(".out").textContent = `out ${fmt(node.out)}`;
    card.querySelector('[data-ch="a"]').classList.toggle("hot", node.a);
    card.querySelector('[data-ch="b"]').classList.toggle("hot", node.b);

    const pill = card.querySelector(".state-pill");
    const state = node.state.replace(/_/g, " ");
    pill.textContent = state;
    pill.classList.toggle("forward", node.state === "forwards" || node.state === "possible_forward");
    pill.classList.toggle("backward", node.state === "backwards" || node.state === "possible_backward");
  });
}

/* ------------------------------------------------------------ birdie */

function birdieLabel(state) {
  return state;
}

function birdieSub(birdie) {
  if (birdie.state === "quiet") return `No motion for ${birdie.no_motion_s}s of 120s`;
  if (birdie.state === "singing") return `Song time ${birdie.song_s}s of 600s`;
  return "Deep sleep, wakes on motion";
}

function renderBirdie(birdie) {
  const pill = $("birdiePill");
  pill.textContent = birdieLabel(birdie.state);
  pill.className = `pill ${birdie.state}`;
  document.querySelector(".birdie-card").classList.toggle("singing", birdie.state === "singing");

  $("birdieTitle").textContent =
    birdie.state === "quiet"
      ? "Listening for visitors"
      : birdie.state === "singing"
      ? "Singing to attract visitors"
      : "Deep sleep";
  $("birdieDetail").textContent = birdieSub(birdie);
  $("birdieTriggers").textContent = fmt(birdie.triggers);
  $("birdieBuckets").textContent = fmt(birdie.buckets);
  $("birdieSong").textContent = `${birdie.song_s}s`;

  const meter = $("birdieMeter");
  const progress =
    birdie.state === "quiet"
      ? Math.min(100, (birdie.no_motion_s / 120) * 100)
      : birdie.state === "singing"
      ? Math.min(100, (birdie.song_s / 600) * 100)
      : 100;
  meter.style.width = `${progress}%`;
  meter.classList.toggle("singing", birdie.state === "singing");
}

/* ------------------------------------------------------------ tempo */

const TEMPO_KEYS = ["slowH", "midH", "fastH", "fastL", "midL", "slowL"];

function renderTempo(tempo) {
  const max = Math.max(1, ...TEMPO_KEYS.map((key) => tempo[key] || 0));
  document.querySelectorAll(".tbar").forEach((row, index) => {
    const key = TEMPO_KEYS[index];
    const value = tempo[key] || 0;
    row.querySelector("i").style.setProperty("--v", `${(value / max) * 100}%`);
    row.querySelector("b").textContent = value;
  });

  $("tempoScore").textContent = tempo.score;
  document.querySelector(".score-ring").style.setProperty("--score", tempo.score);
  const pill = $("tempoPill");
  pill.textContent = tempo.band;
  pill.className = `pill ${tempo.band === "fast" ? "singing" : tempo.band === "slow" ? "sleeping" : ""}`;

  $("tempoHint").textContent =
    tempo.band === "fast"
      ? "Fast movement. The cloudscape would turn rainy."
      : tempo.band === "medium"
      ? "Brisk walking pace in front of the art."
      : "Slow movement in front of the art.";
}

/* ------------------------------------------------------------ frames */

function byteChips(hex, classes) {
  return hex
    .split(" ")
    .map((byte, index) => {
      const cls = classes[index] || "";
      return `<span class="byte ${cls}">${byte}</span>`;
    })
    .join("");
}

function decodedRows(rows) {
  return rows
    .map(
      ([key, value]) =>
        `<div><span>${key}</span><span>${String(value).replace(/</g, "&lt;")}</span></div>`
    )
    .join("");
}

function renderFrame(frame, legacy) {
  const v2Classes = {};
  v2Classes[0] = "magic";
  v2Classes[1] = "magic";
  v2Classes[3] = "type";
  v2Classes[20] = "crc";
  v2Classes[21] = "crc";
  $("v2Bytes").innerHTML = byteChips(frame.hex, v2Classes);
  $("v2Decoded").innerHTML = decodedRows([
    ["type", `${frame.type} (${frame.type_id})`],
    ["src → dst", `${frame.src} → ${frame.dst === 0 ? "base" : frame.dst}`],
    ["seq", frame.seq],
    ["data1", frame.data1],
    ["data2", `${frame.data2} mV`],
    ["uptime", `${frame.uptime_s}s`],
    ["epoch", frame.epoch],
    ["size", `${frame.size} bytes`],
  ]);

  const legacyClasses = {};
  legacyClasses[0] = "type";
  $("legacyBytes").innerHTML = byteChips(legacy.hex, legacyClasses);
  $("legacyDecoded").innerHTML = decodedRows([
    ["type", `${legacy.type} (${legacy.type_id})`],
    ["node", legacy.node],
    ["count", legacy.count],
    ["parity", "odd, 1 bit per byte"],
    ["clock", "none"],
    ["size", `${legacy.size} bytes`],
  ]);
}

function setTab(tab) {
  ui.tab = tab;
  document.querySelectorAll(".tab").forEach((button) => {
    button.classList.toggle("on", button.dataset.tab === tab);
  });
  $("frameV2").classList.toggle("hidden", tab !== "v2");
  $("frameLegacy").classList.toggle("hidden", tab !== "legacy");
}

/* ------------------------------------------------------------ events */

function renderEvents(events) {
  const list = $("events");
  const newest = events.length ? `${events[0].t}|${events[0].text}` : "";
  const fresh = newest !== ui.lastEvent;
  ui.lastEvent = newest;

  list.innerHTML = events
    .slice(0, 14)
    .map(
      (event, index) =>
        `<li class="${fresh && index === 0 ? "new" : ""}">
           <time>${event.t}</time>
           <span class="k ${event.kind}"></span>
           <span>${event.text.replace(/</g, "&lt;")}</span>
         </li>`
    )
    .join("");
}

/* ------------------------------------------------------------ chart */

function drawChart() {
  const canvas = $("chart");
  const wrap = canvas.parentElement;
  if (!wrap.clientWidth) return;

  const dpr = Math.min(2, window.devicePixelRatio || 1);
  const width = wrap.clientWidth;
  const height = wrap.clientHeight;
  canvas.width = Math.round(width * dpr);
  canvas.height = Math.round(height * dpr);

  const ctx = canvas.getContext("2d");
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, width, height);

  const history = ui.history;
  $("chartEmpty").style.display = history.length > 1 ? "none" : "grid";
  if (history.length < 2) return;

  const pad = { left: 34, right: 10, top: 14, bottom: 22 };
  const maxY = Math.max(4, ...history.map((point) => point.occupancy)) * 1.15;
  const plotW = width - pad.left - pad.right;
  const plotH = height - pad.top - pad.bottom;
  const x = (index) => pad.left + (plotW * index) / (history.length - 1);
  const y = (value) => pad.top + plotH * (1 - value / maxY);
  const yTempo = (value) => pad.top + plotH * (1 - value / 100);

  ctx.font = "10px ui-monospace, SFMono-Regular, Menlo, monospace";
  ctx.fillStyle = "#6b7c95";
  ctx.strokeStyle = "rgba(148,163,184,0.12)";
  ctx.lineWidth = 1;

  for (let step = 0; step <= 4; step += 1) {
    const value = (maxY * step) / 4;
    const lineY = y(value);
    ctx.beginPath();
    ctx.moveTo(pad.left, lineY);
    ctx.lineTo(width - pad.right, lineY);
    ctx.stroke();
    ctx.fillText(String(Math.round(value)), 6, lineY + 3);
  }

  const gradient = ctx.createLinearGradient(0, pad.top, 0, height - pad.bottom);
  gradient.addColorStop(0, "rgba(34,211,238,0.32)");
  gradient.addColorStop(1, "rgba(34,211,238,0)");

  ctx.beginPath();
  ctx.moveTo(x(0), y(history[0].occupancy));
  history.forEach((point, index) => ctx.lineTo(x(index), y(point.occupancy)));
  ctx.lineTo(x(history.length - 1), height - pad.bottom);
  ctx.lineTo(x(0), height - pad.bottom);
  ctx.closePath();
  ctx.fillStyle = gradient;
  ctx.fill();

  ctx.beginPath();
  history.forEach((point, index) => {
    const px = x(index);
    const py = y(point.occupancy);
    if (index === 0) ctx.moveTo(px, py);
    else ctx.lineTo(px, py);
  });
  ctx.strokeStyle = "#22d3ee";
  ctx.lineWidth = 2;
  ctx.lineJoin = "round";
  ctx.stroke();

  ctx.beginPath();
  history.forEach((point, index) => {
    const px = x(index);
    const py = yTempo(point.tempo);
    if (index === 0) ctx.moveTo(px, py);
    else ctx.lineTo(px, py);
  });
  ctx.strokeStyle = "rgba(251,191,36,0.75)";
  ctx.lineWidth = 1.4;
  ctx.setLineDash([4, 4]);
  ctx.stroke();
  ctx.setLineDash([]);

  const lastIndex = history.length - 1;
  ctx.beginPath();
  ctx.arc(x(lastIndex), y(history[lastIndex].occupancy), 3.5, 0, Math.PI * 2);
  ctx.fillStyle = "#22d3ee";
  ctx.shadowColor = "rgba(34,211,238,0.8)";
  ctx.shadowBlur = 10;
  ctx.fill();
  ctx.shadowBlur = 0;

  ctx.fillStyle = "#6b7c95";
  ctx.textAlign = "left";
  ctx.fillText(history[0].t, pad.left, height - 6);
  ctx.textAlign = "right";
  ctx.fillText(history[lastIndex].t, width - pad.right, height - 6);
  ctx.textAlign = "left";
}

/* ------------------------------------------------------------ controls */

$("pause").addEventListener("click", () => {
  post("/api/control", { running: !(ui.last && ui.last.running) });
});

document.querySelectorAll("#speed button").forEach((button) => {
  button.addEventListener("click", () => post("/api/control", { speed: Number(button.dataset.speed) }));
});

const arrival = $("arrival");
arrival.addEventListener("input", () => {
  $("arrivalOut").textContent = arrival.value;
});
arrival.addEventListener("change", () => {
  post("/api/control", { arrival_rate: Number(arrival.value) });
});

document.querySelectorAll("[data-inject]").forEach((button) => {
  button.addEventListener("click", () => post("/api/inject", { count: Number(button.dataset.inject) }));
});

$("discover").addEventListener("click", () => post("/api/discover"));
$("count").addEventListener("click", () => post("/api/count"));
$("reset").addEventListener("click", () => post("/api/reset"));
$("birdieMotion").addEventListener("click", () => post("/api/control", { birdie: "motion" }));
$("birdieSing").addEventListener("click", () => post("/api/control", { birdie: "sing" }));

document.querySelectorAll(".tab").forEach((button) => {
  button.addEventListener("click", () => setTab(button.dataset.tab));
});

window.addEventListener("resize", drawChart);

/* ------------------------------------------------------------ boot */

setTab("v2");
connect();
