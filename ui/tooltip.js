(() => {
  "use strict";

  const scene = document.getElementById("scene");
  const summary = document.getElementById("summary");
  const measure = document.getElementById("measure");
  const cursor = document.getElementById("cursor");
  const rectangles = Object.fromEntries(["card", "list", "row"].map(id => [id, document.getElementById(id)]));
  const baseHeight = 1080;
  let page = 0;
  let lastSample = null;
  const tooltip = document.getElementById("tooltip");
  let measuredId = null;
  let measuredScale;

  function reply(value) {
    if (window.magelight && typeof window.magelight.send === "function") {
      window.magelight.send("poeTooltipReply", JSON.stringify(value));
    }
  }

  function scales(data) {
    const device = window.devicePixelRatio || 1;
    const cssHeight = window.innerHeight || baseHeight;
    const auto = data.uiScale.auto ? Math.max(1, cssHeight / baseHeight) : 1;
    const ui = Math.min(4, Math.max(0.5, Math.round(auto * data.uiScale.multiplier * 100) / 100));
    return { device, ui, combined: device * ui, cssWidth: window.innerWidth, cssHeight };
  }

  function show(data) {
    const scale = scales(data);
    scene.style.transform = `scale(${scale.ui})`;
    for (const [id, node] of Object.entries(rectangles)) {
      const rect = data.rectangles[id];
      node.hidden = !rect;
      if (!rect) continue;
      node.style.left = `${rect[0] / scale.combined}px`;
      node.style.top = `${rect[1] / scale.combined}px`;
      node.style.width = `${(rect[2] - rect[0]) / scale.combined}px`;
      node.style.height = `${(rect[3] - rect[1]) / scale.combined}px`;
    }
    cursor.hidden = !data.cursor;
    if (data.cursor) {
      cursor.style.left = `${data.cursor[0] / scale.combined}px`;
      cursor.style.top = `${data.cursor[1] / scale.combined}px`;
    }
    summary.style.fontSize = `${13 * scale.ui}px`;
    const holder = data.holder != null && data.holder !== data.owner ? ` (보유 ${data.holder})` : "";
    summary.textContent = [
      `${data.menu} · 선택 ${data.index} · ${data.name}`,
      `UID ${data.uids.join(", ") || "없음"} · 입력 ${data.input}`,
      `소유자 ${data.owner ?? "?"}${holder} · ${data.keys.join(", ")}`,
      `뷰 ${data.view} · DOM ${data.dom} · 표시 ${data.shown} · 페이지 ${page} · 응답 ${data.reply ?? "—"}`,
      `왕복 ${data.rttMs === null ? "—" : data.rttMs.toFixed(2) + " ms"} · 표지 ${data.marker}`,
      `CSS ${scale.cssWidth}×${scale.cssHeight} · 장치 ${scale.device} · UI ${scale.ui} · 변환 ${scale.combined}`
    ].join("\n");
    scene.hidden = false;
    summary.hidden = false;
  }

  window.poeTooltipHello = arg => {
    window.poeTooltipHide();
    page = JSON.parse(arg).page;
    reply({ page });
  };
  window.poeTooltipShow = arg => {
    const data = JSON.parse(arg);
    if (data.page !== page) return;
    lastSample = data;
    show(data);
  };
  window.poeTooltipHide = () => {
    lastSample = null;
    measuredId = null;
    tooltip.style.visibility = "hidden";
    scene.hidden = true;
    summary.hidden = true;
  };
  window.poeTooltipMeasure = arg => {
    const data = JSON.parse(arg);
    if (data.id.page !== page) return;
    const scale = scales(data);
    measuredId = data.id;
    measuredScale = scale;
    tooltip.style.visibility = "hidden";
    let bounds;
    let lineHeights = [];
    if (data.lines.length) {
      tooltip.textContent = "";
      tooltip.classList.toggle("minimum", !!data.minimum);
      tooltip.style.transform = `scale(${scale.ui})`;
      const available = data.pixelWidth > 0 ? data.pixelWidth / scale.combined : Infinity;
      tooltip.style.maxWidth = `${Math.min(data.maxWidth, available, scale.cssWidth / scale.ui)}px`;
      for (const line of data.lines) {
        const node = document.createElement("div");
        node.textContent = line.text;
        if (line.kind === 0) node.classList.add("title");
        if (line.kind === 7) node.classList.add("footer");
        if (line.separator) node.classList.add("section");
        if (line.indent) node.style.paddingLeft = `${line.indent}em`;
        if (line.color) node.style.color = "#" + (line.color >>> 8).toString(16).padStart(6, "0");
        tooltip.appendChild(node);
      }
      bounds = tooltip.getBoundingClientRect();
      lineHeights = Array.from(tooltip.children, node => node.getBoundingClientRect().height * scale.device);
    } else {
      measure.textContent = data.text;
      measure.style.transform = `scale(${scale.ui})`;
      bounds = measure.getBoundingClientRect();
    }
    reply({ ...data.id, width: bounds.width * scale.device, height: bounds.height * scale.device, lineHeights, ...scale });
  };
  window.poeTooltipPlace = arg => {
    const data = JSON.parse(arg);
    if (!measuredId || !Object.keys(measuredId).every(key => data.id[key] === measuredId[key])) return;
    tooltip.style.left = `${data.rect[0] / measuredScale.device}px`;
    tooltip.style.top = `${data.rect[1] / measuredScale.device}px`;
    tooltip.style.visibility = "visible";
    if (!data.observe) return;
    const bounds = tooltip.getBoundingClientRect();
    const rect = [bounds.left, bounds.top, bounds.right, bounds.bottom].map(v => v * measuredScale.device);
    reply({ ...measuredId, applied: true, rect, text: Array.from(tooltip.children, n => n.textContent).join("\n").slice(0, 12000),
      visible: window.getComputedStyle(tooltip).visibility === "visible" && bounds.width > 0 && bounds.height > 0 });
  };
  window.addEventListener("resize", () => {
    if (lastSample) show(lastSample);
  });
  // DOM 준비 뒤 DLL이 보낸 회차에 이 스크립트의 준비 응답을 돌려준다.
})();
