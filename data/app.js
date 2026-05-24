const grid = document.getElementById("grid");
const empty = document.getElementById("empty");
const updated = document.getElementById("updated");
const countBadge = document.getElementById("cam-count");
const hbDot = document.getElementById("hb-dot");

const REFRESH_MS = 2000;

function esc(value) {
    return String(value)
        .replace(/&/g, "&amp;")
        .replace(/</g, "&lt;")
        .replace(/>/g, "&gt;")
        .replace(/\"/g, "&quot;")
        .replace(/'/g, "&#39;");
}

function batteryCell(camera) {
    if (camera.battery_pct === 255) {
        return `<span class="bat-wired">Wired</span>`;
    }

    const pct = Math.max(0, Math.min(100, Number(camera.battery_pct) || 0));
    let levelClass = "high";
    if (pct < 25) levelClass = "low";
    else if (pct < 60) levelClass = "mid";

    return `
    <div class="bat-cell">
      <div class="bat-track">
        <div class="bat-fill ${levelClass}" style="width:${pct}%"></div>
      </div>
      <span class="bat-label">${pct}%</span>
    </div>
  `;
}

function card(camera) {
    const online = !!camera.online;
    const id = esc(camera.id || "unknown");
    const ip = esc(camera.ip || "-");
    const port = Number(camera.web_port) || 80;
    const statusClass = online ? "card-online" : "card-offline";
    const pillClass = online ? "pill-on" : "pill-off";
    const ago = Number(camera.last_seen_ago) || 0;

    return `
    <article class="card ${statusClass}">
      <div class="card-header">
        <div class="cam-id">${id}</div>
        <span class="pill ${pillClass}">${online ? "ONLINE" : "OFFLINE"}</span>
      </div>

      <div class="card-body">
        <div class="info-row"><span class="label">IP</span><span class="value">${ip}</span></div>
        <div class="info-row"><span class="label">Port</span><span class="value">${port}</span></div>
        <div class="info-row"><span class="label">Last seen</span><span class="value">${ago}s ago</span></div>
        <div class="info-row"><span class="label">Battery</span><span class="value">${batteryCell(camera)}</span></div>
      </div>

      <div class="card-footer">
        ${online
            ? `<a class="btn" href="http://${ip}:${port}" target="_blank" rel="noopener noreferrer">Open Camera UI</a>`
            : `<button class="btn" disabled>Unavailable</button>`}
      </div>
    </article>
  `;
}

function pulseHeartbeat() {
    hbDot.classList.remove("pulse");
    requestAnimationFrame(() => hbDot.classList.add("pulse"));
    setTimeout(() => hbDot.classList.remove("pulse"), 280);
}

function render(cameras) {
    const count = cameras.length;
    countBadge.textContent = `${count} camera${count === 1 ? "" : "s"}`;

    if (count === 0) {
        grid.innerHTML = "";
        empty.classList.remove("hidden");
        return;
    }

    empty.classList.add("hidden");

    cameras.sort((a, b) => {
        if (!!a.online !== !!b.online) return a.online ? -1 : 1;
        return String(a.id || "").localeCompare(String(b.id || ""));
    });

    grid.innerHTML = cameras.map(card).join("");
}

async function refresh() {
    try {
        const res = await fetch("/api/cameras", { cache: "no-store" });
        if (!res.ok) throw new Error(`HTTP ${res.status}`);

        const data = await res.json();
        const cameras = Array.isArray(data.cameras) ? data.cameras : [];

        render(cameras);

        const now = new Date();
        updated.textContent = `Last update: ${now.toLocaleTimeString()}`;
        pulseHeartbeat();
    } catch (err) {
        updated.textContent = `Connection error: ${err.message}`;
        hbDot.style.background = "#f85149";
    }
}

refresh();
setInterval(refresh, REFRESH_MS);
