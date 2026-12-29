(() => {
  "use strict";

  // 화면 배치(결정 555·556). 게임 중 표시의 조각을 끌어서 옮기고 크기와 나오는 때를 바꾼다.
  // 패널의 "화면 배치" 단추나 바로 여는 단축키, 설정 메뉴에서 연다. 저장하기 전에는 아무것도 바뀌지 않는다.
  const { REF_WIDTH, REF_HEIGHT, SAMPLES, render, place, uiScale } = window.poeHudPieces;
  const root = document.getElementById("layout-root");
  const panelFrame = document.querySelector("#panel-backdrop");
  const openButton = document.getElementById("btn-layout");

  const WHENS = [["off", "끔"], ["need", "필요할 때"], ["on", "늘"]];
  const PRESETS = [
    ["최소", (piece) => piece.home.when],
    ["보통", () => "need"],
    ["모두", () => "on"],
  ];
  const MIN_SCALE = 0.6;
  const MAX_SCALE = 2;
  const SNAP_PX = 9;  // 1080 기준. 이만큼 가까우면 화면 가운데나 다른 조각의 가운데에 붙는다

  let data = null;       // DLL이 보낸 배치(이름, 설명, 처음 자리 포함)
  let draft = null;      // 조각 id → { x, y, scale, when }. 열려 있을 때만 있다
  let picked = "";
  let side = "right";
  let closesPanel = false;  // 단축키나 설정 메뉴로 바로 열었으면 끝날 때 패널째 닫는다
  let drag = null;
  let view = null;       // 화면 요소 묶음

  const clamp = (value, low, high) => Math.min(high, Math.max(low, value));
  const placementOf = ({ x, y, scale, when }) => ({ x, y, scale, when });
  const pieceById = (id) => data.pieces.find((piece) => piece.id === id);

  function make(tag, cls, text) {
    const node = document.createElement(tag);
    if (cls) node.className = cls;
    if (text !== undefined) node.textContent = text;
    return node;
  }

  function button(text, onClick, cls = "") {
    const node = make("button", cls, text);
    node.type = "button";
    node.onclick = onClick;
    return node;
  }

  function change(edit) {
    edit();
    refresh();
  }

  function build() {
    const guides = [make("div", "layout-guide is-x"), make("div", "layout-guide is-y")];
    const pieces = {};
    for (const { id } of data.pieces) {
      const sample = id === "level" ? { ...SAMPLES.level, key: (data.keyLabels || {}).tree || "" } : SAMPLES[id];
      const node = make("div", "hud-piece is-edit");
      node.dataset.piece = id;
      node.innerHTML = render(id, sample);
      pieces[id] = node;
    }

    const desk = make("aside", "layout-desk");
    desk.append(make("h2", "", "화면 배치"), make("p", "", "조각을 끌어서 옮기고, 휠로 크기를 바꿉니다."));
    const presets = make("div", "layout-seg is-wide");
    const presetButtons = PRESETS.map(([name, whenOf]) =>
      button(name, () => change(() => data.pieces.forEach((piece) => { draft[piece.id].when = whenOf(piece); }))));
    presets.append(...presetButtons);
    desk.append(presets);

    const rows = {};
    for (const piece of data.pieces) {
      const row = make("div", "layout-row");
      const who = button("", () => change(() => { picked = piece.id; }), "layout-who");
      const note = make("small");
      who.append(make("b", "", piece.name), note);
      const seg = make("div", "layout-seg");
      const whens = WHENS.map(([when, name]) => button(name, () => change(() => {
        picked = piece.id;
        draft[piece.id].when = when;
      })));
      seg.append(...whens);
      row.append(who, seg);
      desk.append(row);
      rows[piece.id] = { row, note, whens };
    }

    const size = make("div", "layout-size");
    const sizeName = make("span");
    const sizeValue = make("b");
    const smaller = button("−", () => resize(picked, -0.1));
    const larger = button("＋", () => resize(picked, 0.1));
    smaller.setAttribute("aria-label", "작게");
    larger.setAttribute("aria-label", "크게");
    const home = button("처음 자리로", () => change(() => {
      const { x, y, scale } = pieceById(picked).home;
      Object.assign(draft[picked], { x, y, scale });
    }));
    size.append(sizeName, smaller, sizeValue, larger, home);

    const end = make("div", "layout-end");
    const sideButton = button("", () => change(() => { side = side === "left" ? "right" : "left"; }));
    const reset = button("모두 처음대로", () => change(() => {
      data.pieces.forEach((piece) => { draft[piece.id] = placementOf(piece.home); });
    }));
    end.append(sideButton, reset, make("span"), button("취소", () => cancel()), button("저장", () => save(), "is-save"));
    desk.append(size, end);

    root.replaceChildren(...guides, ...Object.values(pieces), desk);
    view = { guides, pieces, desk, presetButtons, rows, sizeName, sizeValue, smaller, larger, sideButton };
  }

  function refresh() {
    const ui = uiScale(data.uiScale);
    for (const piece of data.pieces) {
      const placement = draft[piece.id];
      const node = view.pieces[piece.id];
      node.classList.toggle("is-picked", piece.id === picked);
      node.classList.toggle("is-off", placement.when === "off");
      place(node, placement, ui);
      const { row, note, whens } = view.rows[piece.id];
      row.classList.toggle("is-picked", piece.id === picked);
      note.textContent = placement.when === "need" ? piece.need : placement.when === "on" ? piece.on : "보이지 않습니다";
      WHENS.forEach(([when], i) => whens[i].setAttribute("aria-pressed", String(when === placement.when)));
    }
    PRESETS.forEach(([, whenOf], i) => view.presetButtons[i].setAttribute("aria-pressed",
      String(data.pieces.every((piece) => draft[piece.id].when === whenOf(piece)))));
    const { scale } = draft[picked];
    view.sizeName.textContent = `${pieceById(picked).name} 크기`;
    view.sizeValue.textContent = `${Math.round(scale * 100)}%`;
    view.smaller.disabled = scale <= MIN_SCALE;
    view.larger.disabled = scale >= MAX_SCALE;
    view.sideButton.textContent = side === "left" ? "오른쪽으로 옮기기" : "왼쪽으로 옮기기";
    view.desk.className = `layout-desk is-${side}`;
    // 배율을 크게 잡은 사람도 배치 상자가 화면 안에 들어와야 되돌릴 수 있다.
    view.desk.style.transform = `scale(${Math.min(ui, window.innerHeight / REF_HEIGHT)})`;
  }

  // 설정 메뉴에서 5% 단위로 고른 크기(예: 105%)를 되돌아올 수 있게 그 단위로 맞춘다.
  function resize(id, step) {
    change(() => {
      picked = id;
      draft[id].scale = clamp(Math.round((draft[id].scale + step) * 20) / 20, MIN_SCALE, MAX_SCALE);
    });
  }

  // 조각이 화면 밖으로 나가지 않는 범위 안으로 가운데를 옮긴다(1920×1080 기준 값).
  function moveTo(id, x, y) {
    const node = view.pieces[id];
    const scale = uiScale(data.uiScale) * draft[id].scale;
    const halfWidth = Math.min(REF_WIDTH / 2, ((node.offsetWidth * scale) / 2 / window.innerWidth) * REF_WIDTH);
    const halfHeight = Math.min(REF_HEIGHT / 2, ((node.offsetHeight * scale) / 2 / window.innerHeight) * REF_HEIGHT);
    draft[id].x = Math.round(clamp(x, halfWidth, REF_WIDTH - halfWidth) * 10) / 10;
    draft[id].y = Math.round(clamp(y, halfHeight, REF_HEIGHT - halfHeight) * 10) / 10;
  }

  function guideTargets(id, axis) {
    const middle = axis === "x" ? REF_WIDTH / 2 : REF_HEIGHT / 2;
    return [middle, ...Object.keys(draft).filter((other) => other !== id).map((other) => draft[other][axis])];
  }

  function showGuides(id) {
    [["x", REF_WIDTH, "left"], ["y", REF_HEIGHT, "top"]].forEach(([axis, full, edge], i) => {
      const value = id ? draft[id][axis] : 0;
      view.guides[i].classList.toggle("is-on", Boolean(id) && guideTargets(id, axis).includes(value));
      view.guides[i].style[edge] = `${(value / full) * 100}%`;
    });
  }

  function open(options = {}) {
    if (draft || !data) return false;
    draft = Object.fromEntries(data.pieces.map((piece) => [piece.id, placementOf(piece)]));
    picked = data.pieces[0].id;
    closesPanel = Boolean(options.closesPanel);
    build();
    // 트리 캔버스가 크기를 잃지 않게 패널은 자리를 둔 채 가린다.
    panelFrame.style.visibility = "hidden";
    root.classList.remove("hidden");
    refresh();
    return true;
  }

  function hide() {
    draft = drag = view = null;
    root.classList.add("hidden");
    root.replaceChildren();
    panelFrame.style.visibility = "";
  }

  // 먼저 닫고 나서 보낸다. 저장에 대한 답으로 오는 새 자료를 고치는 중으로 여겨 버리지 않게 한다.
  function finish(...commands) {
    const closing = closesPanel;
    hide();
    for (const command of commands) window.poeSendCommand(command);
    if (closing) window.poeSendCommand({ op: "close" });
  }

  const cancel = () => finish();
  // 저장한 값을 바로 지금 값으로 삼는다. 게임의 답이 오기 전에 다시 열어도 앞서 저장한 배치에서 이어 고친다.
  const save = () => {
    const pieces = draft;
    data = { ...data, pieces: data.pieces.map((piece) => ({ ...piece, ...pieces[piece.id] })) };
    finish({ op: "saveHudLayout", pieces });
  };

  root.addEventListener("mousedown", (e) => {
    const node = e.target.closest(".hud-piece");
    if (!node || e.button !== 0) return;
    e.preventDefault();
    const id = node.dataset.piece;
    change(() => { picked = id; });
    drag = { id, startX: e.clientX, startY: e.clientY, x: draft[id].x, y: draft[id].y };
  });
  window.addEventListener("mousemove", (e) => {
    if (!drag) return;
    const snap = (value, axis) => guideTargets(drag.id, axis).find((target) => Math.abs(target - value) < SNAP_PX) ?? value;
    moveTo(drag.id,
      snap(drag.x + ((e.clientX - drag.startX) / window.innerWidth) * REF_WIDTH, "x"),
      snap(drag.y + ((e.clientY - drag.startY) / window.innerHeight) * REF_HEIGHT, "y"));
    refresh();
    showGuides(drag.id);
  });
  window.addEventListener("mouseup", () => {
    if (!drag) return;
    drag = null;
    showGuides(null);
  });
  root.addEventListener("wheel", (e) => {
    e.preventDefault();
    const node = e.target.closest(".hud-piece");
    if (node && !drag && e.deltaY) resize(node.dataset.piece, e.deltaY < 0 ? 0.1 : -0.1);
  }, { passive: false });

  // 배치 화면이 떠 있는 동안에는 패널의 단축키보다 먼저 받는다.
  document.addEventListener("keydown", (e) => {
    if (!draft) return;
    e.stopImmediatePropagation();
    if (e.key === "Escape") {
      e.preventDefault();
      if (!e.repeat) cancel();
      return;
    }
    const step = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[e.key];
    if (!step || drag) return;
    e.preventDefault();
    const far = e.shiftKey ? 10 : 1;
    change(() => moveTo(picked, draft[picked].x + step[0] * far, draft[picked].y + step[1] * far));
  }, true);
  window.addEventListener("resize", () => { if (draft) refresh(); });
  openButton.onclick = () => open();

  window.poeLayoutModule = {
    // 열려 있는 동안 새 자료가 와도 고치던 값은 그대로 둔다. 저장하면 다음 자료가 새 배치다.
    updateState(layout) {
      if (layout && Array.isArray(layout.pieces) && !draft) data = layout;
      openButton.disabled = !data;
    },
    open,
    onPanelClose: hide,
  };
})();
