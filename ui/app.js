/*
 *   Copyright 2026 Kyle D. Ross
 *
 *   Licensed under the Apache License, Version 2.0 (the "License");
 *   you may not use this file except in compliance with the License.
 *   You may obtain a copy of the License at
 *
 *       http://www.apache.org/licenses/LICENSE-2.0
 *
 *   Unless required by applicable law or agreed to in writing, software
 *   distributed under the License is distributed on an "AS IS" BASIS,
 *   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *   See the License for the specific language governing permissions and
 *   limitations under the License.
 */

(function () {
  "use strict";

  const MODE_PAIRS = [
    { index: 0, label: "COM1", primary: "com1", shifted: "hdg" },
    { index: 1, label: "COM2", primary: "com2", shifted: "baro" },
    { index: 2, label: "NAV1", primary: "nav1", shifted: "crs1" },
    { index: 3, label: "NAV2", primary: "nav2", shifted: "crs2" },
    { index: 4, label: "FMS1", primary: "fms1", shifted: "fms1-alt" },
    { index: 5, label: "FMS2", primary: "fms2", shifted: "fms2-alt" },
    { index: 6, label: "AP", primary: "ap", shifted: "ap-alt" },
    { index: 7, label: "XPDR", primary: "xpdr", shifted: "xpdr-mode" },
  ];

  const KNOB_CONTROLS = new Set(["outer-knob", "inner-knob"]);
  const KNOB_EVENTS = ["rotate-clockwise", "rotate-counterclockwise"];
  const BUTTON_EVENTS = ["short-press", "long-press"];

  const BASE_CONTROLS = [
    "outer-knob",
    "inner-knob",
    "inner-knob-button",
    "swap",
    "direct-to",
    "menu",
    "clr",
    "ent",
  ];
  const STANDARD_BOTTOM_CONTROLS = ["ap", "hdg", "nav", "apr", "alt", "vs"];
  const FMS_BOTTOM_CONTROLS = ["cdi", "obs", "msg", "fpl", "vnav", "proc"];

  const ACTION_TYPES = [
    { value: "command", label: "command" },
    { value: "dataref-set", label: "dataref-set" },
    { value: "dataref-adjust", label: "dataref-adjust" },
    { value: "dataref-toggle", label: "dataref-toggle" },
    { value: "sound", label: "sound" },
  ];

  const LED_DEFS = [
    { key: "ap", label: "AP" },
    { key: "hdg", label: "HDG" },
    { key: "nav", label: "NAV" },
    { key: "apr", label: "APR" },
    { key: "alt", label: "ALT" },
    { key: "vs", label: "VS" },
  ];

  const DONATE_URL = "https://buymeacoffee.com/kyledross";

  let draftConfig = {
    name: "",
    aircraft_name: "",
    aircraft_relative_path: "",
    debug: false,
    modes: {},
    output: {},
  };
  let draftGlobal = { osd_position: "disabled" };
  let savedAircraft = [];
  let hasGenericTemplate = false;
  let isAircraftDirty = false;
  let isGlobalDirty = false;
  let initialStateLoaded = false;
  let initialStateInFlight = false;
  let isControllerConnected = false;
  let currentModeIndex = 0;
  let isShifted = false;
  let activeTab = "actions";
  let highlightedKey = "";
  const expandedMappings = new Set();

  let liveValues = {};
  let livePollTimer = null;
  let livePollInFlight = false;
  let acTimer = null;
  let acActiveInput = null;
  let acActiveIndex = -1;
  let acPointerInPopup = false;
  let acItems = [];
  let acOnPick = null;
  let legalTextLoaded = false;
  let legalTextLoading = false;
  let confirmModalResolve = null;

  const hasBridge = () =>
    Boolean(window.xplane && typeof window.xplane.getInitialState === "function");

  function normalizeBridgeResponse(raw) {
    return typeof raw === "string" ? JSON.parse(raw) : raw;
  }

  function getActiveModeKey() {
    const pair = MODE_PAIRS[currentModeIndex] || MODE_PAIRS[0];
    return isShifted ? pair.shifted : pair.primary;
  }

  function isFmsMode(modeKey) {
    return (
      modeKey === "fms1" ||
      modeKey === "fms1-alt" ||
      modeKey === "fms2" ||
      modeKey === "fms2-alt"
    );
  }

  function getControlsForMode(modeKey) {
    return BASE_CONTROLS.concat(
      isFmsMode(modeKey) ? FMS_BOTTOM_CONTROLS : STANDARD_BOTTOM_CONTROLS
    );
  }

  function getEventsForControl(control) {
    return KNOB_CONTROLS.has(control) ? KNOB_EVENTS : BUTTON_EVENTS;
  }

  function setStatusText(text, isError) {
    const el = document.getElementById("bridge-status");
    if (el) {
      el.textContent = text;
      el.classList.toggle("status-error", Boolean(isError));
    }
  }

  function setValidationBanner(message) {
    const el = document.getElementById("validation-banner");
    if (!el) return;
    const text = message || "";
    el.textContent = text;
    el.classList.toggle("hidden", text === "");
  }

  function isConfirmDialogOpen() {
    return confirmModalResolve !== null;
  }

  function closeConfirmDialog(result) {
    const modal = document.getElementById("confirm-modal");
    if (modal) modal.classList.add("hidden");
    const resolver = confirmModalResolve;
    confirmModalResolve = null;
    if (resolver) resolver(Boolean(result));
  }

  function showConfirmDialog({ title, message }) {
    if (confirmModalResolve) closeConfirmDialog(false);
    const modal = document.getElementById("confirm-modal");
    const titleEl = document.getElementById("confirm-modal-title");
    const msgEl = document.getElementById("confirm-modal-message");
    const noBtn = document.getElementById("confirm-modal-no");
    if (!modal || !titleEl || !msgEl) return Promise.resolve(false);
    titleEl.textContent = title || "Confirm";
    msgEl.textContent = message || "";
    modal.classList.remove("hidden");
    if (noBtn) setTimeout(() => noBtn.focus(), 0);
    return new Promise((resolve) => {
      confirmModalResolve = resolve;
    });
  }

  function markDirty(dirty, scope) {
    if (!dirty) {
      isAircraftDirty = false;
      isGlobalDirty = false;
    } else if (scope === "global") {
      isGlobalDirty = true;
    } else {
      isAircraftDirty = true;
    }
    const anyDirty = isAircraftDirty || isGlobalDirty;
    const canSave = anyDirty && (!hasBridge() || initialStateLoaded);
    document.getElementById("btn-save").disabled = !canSave;
    document.getElementById("btn-discard").disabled = !anyDirty;
    document.getElementById("dirty-badge").classList.toggle("hidden", !anyDirty);
    setValidationBanner("");
  }

  function ensureDraftShape() {
    if (!draftConfig || typeof draftConfig !== "object") {
      draftConfig = {};
    }
    if (!draftConfig.modes || typeof draftConfig.modes !== "object") {
      draftConfig.modes = {};
    }
    if (!draftConfig.output || typeof draftConfig.output !== "object") {
      draftConfig.output = {};
    }
    if (typeof draftConfig.debug !== "boolean") {
      draftConfig.debug = false;
    }
  }

  function ensureModeObject(modeKey) {
    ensureDraftShape();
    if (!draftConfig.modes[modeKey] || typeof draftConfig.modes[modeKey] !== "object") {
      draftConfig.modes[modeKey] = {};
    }
    return draftConfig.modes[modeKey];
  }

  function updateTopbarStatus() {
    const connBadge = document.getElementById("connection-badge");
    if (connBadge) {
      connBadge.textContent = isControllerConnected
        ? "Controller: Connected"
        : "Controller: Disconnected";
      connBadge.classList.toggle("connected", isControllerConnected);
      connBadge.classList.toggle("disconnected", !isControllerConnected);
    }

    const pair = MODE_PAIRS[currentModeIndex] || MODE_PAIRS[0];
    const modeBadge = document.getElementById("mode-badge");
    const offlineSelect = document.getElementById("offline-mode-select");
    if (modeBadge) {
      modeBadge.classList.toggle("hidden", !isControllerConnected);
      modeBadge.textContent = pair.label;
    }
    if (offlineSelect) {
      offlineSelect.classList.toggle("hidden", isControllerConnected);
      offlineSelect.value = String(currentModeIndex);
    }

    const shiftBtn = document.getElementById("shift-badge");
    if (shiftBtn) {
      shiftBtn.textContent = isShifted ? "Shift: On" : "Shift: Off";
      shiftBtn.classList.toggle("active", isShifted);
      shiftBtn.disabled = isControllerConnected;
    }

    const acfEl = document.getElementById("aircraft-name");
    if (acfEl) {
      const name = draftConfig.aircraft_name || draftConfig.name || "No Aircraft";
      acfEl.textContent = "Aircraft: " + name;
      acfEl.title = draftConfig.aircraft_relative_path || "";
    }
  }

  function renderCopyFromDropdown() {
    const sel = document.getElementById("copy-source");
    if (!sel) return;
    const prev = sel.value;
    sel.innerHTML = "";

    const placeholder = document.createElement("option");
    placeholder.value = "";
    placeholder.textContent = "-- Select Aircraft --";
    sel.appendChild(placeholder);

    if (hasGenericTemplate) {
      const genOpt = document.createElement("option");
      genOpt.value = "__generic__";
      genOpt.textContent = "Generic Fallback Template";
      sel.appendChild(genOpt);
    }

    for (const item of savedAircraft) {
      if (item.aircraftRelativePath === draftConfig.aircraft_relative_path) {
        continue;
      }
      const opt = document.createElement("option");
      opt.value = item.aircraftRelativePath;
      opt.textContent = item.aircraftName || item.aircraftRelativePath;
      sel.appendChild(opt);
    }

    if (prev && Array.from(sel.options).some((o) => o.value === prev)) {
      sel.value = prev;
    }
  }

  function getMappingsForMode(modeKey) {
    const modeObj = draftConfig.modes[modeKey];
    if (!modeObj || typeof modeObj !== "object") return [];
    const list = [];
    for (const [ctrl, ctrlObj] of Object.entries(modeObj)) {
      if (ctrl === "description" || !ctrlObj || typeof ctrlObj !== "object") continue;
      for (const [ev, evObj] of Object.entries(ctrlObj)) {
        if (!evObj || typeof evObj !== "object") continue;
        list.push({ control: ctrl, event: ev, data: evObj });
      }
    }
    const order = getControlsForMode(modeKey);
    list.sort((a, b) => {
      const ia = order.indexOf(a.control);
      const ib = order.indexOf(b.control);
      const ra = ia === -1 ? 999 : ia;
      const rb = ib === -1 ? 999 : ib;
      if (ra !== rb) return ra - rb;
      if (a.control !== b.control) return a.control.localeCompare(b.control);
      return a.event.localeCompare(b.event);
    });
    return list;
  }

  function makeActionDefaults(type) {
    if (type === "command") return { type: "command", value: "" };
    if (type === "dataref-set") return { type: "dataref-set", value: "", adjustment: 1 };
    if (type === "dataref-adjust")
      return { type: "dataref-adjust", value: "", adjustment: 1, "limit-type": "clamp" };
    if (type === "dataref-toggle")
      return { type: "dataref-toggle", value: "", "on-value": 1, "off-value": 0 };
    return { type: "sound", value: "" };
  }

  function renderActionItem(action, actionIdx, actionsArr, mappingKey) {
    const box = document.createElement("div");
    box.className = "action-item";

    const mainRow = document.createElement("div");
    mainRow.className = "action-main-row";

    const typeSel = document.createElement("select");
    typeSel.className = "act-type";
    for (const t of ACTION_TYPES) {
      const opt = document.createElement("option");
      opt.value = t.value;
      opt.textContent = t.label;
      typeSel.appendChild(opt);
    }
    typeSel.value = action.type || "command";
    typeSel.addEventListener("change", () => {
      const next = makeActionDefaults(typeSel.value);
      if (action["continue-to-next-action"]) {
        next["continue-to-next-action"] = true;
      }
      if (action.condition) next.condition = action.condition;
      if (action.conditions !== undefined) next.conditions = action.conditions;
      actionsArr[actionIdx] = next;
      markDirty(true, "aircraft");
      renderActionsTab();
    });
    mainRow.appendChild(typeSel);

    const valInput = document.createElement("input");
    valInput.type = "text";
    valInput.className = "act-value";
    valInput.value = action.value || "";
    if (action.type === "command") {
      valInput.placeholder = "sim/command/path";
      attachAutocomplete(valInput, "command", (picked) => {
        action.value = picked;
        markDirty(true, "aircraft");
      });
    } else if (action.type === "sound") {
      valInput.placeholder = "Resources/sounds/systems/click.wav";
    } else {
      valInput.placeholder = "sim/dataref/path";
      attachAutocomplete(valInput, "dataref-writable", (picked) => {
        action.value = picked;
        markDirty(true, "aircraft");
      });
    }
    valInput.addEventListener("input", () => {
      action.value = valInput.value;
      markDirty(true, "aircraft");
    });
    mainRow.appendChild(valInput);

    if (action.type === "command") {
      const lbl = document.createElement("span");
      lbl.className = "sub-label";
      lbl.textContent = "Count:";
      mainRow.appendChild(lbl);

      const countIn = document.createElement("input");
      countIn.type = "number";
      countIn.className = "act-num";
      countIn.value = action["send-count"] !== undefined ? String(action["send-count"]) : "1";
      countIn.addEventListener("input", () => {
        const v = parseInt(countIn.value, 10);
        if (Number.isNaN(v) || v === 1) delete action["send-count"];
        else action["send-count"] = v;
        markDirty(true, "aircraft");
      });
      mainRow.appendChild(countIn);
    } else if (action.type === "dataref-set") {
      const lbl = document.createElement("span");
      lbl.className = "sub-label";
      lbl.textContent = "Value:";
      mainRow.appendChild(lbl);

      const adjIn = document.createElement("input");
      adjIn.type = "number";
      adjIn.step = "any";
      adjIn.className = "act-num";
      adjIn.value = action.adjustment !== undefined ? String(action.adjustment) : "1";
      adjIn.addEventListener("input", () => {
        const v = parseFloat(adjIn.value);
        action.adjustment = Number.isNaN(v) ? 0 : v;
        markDirty(true, "aircraft");
      });
      mainRow.appendChild(adjIn);
    } else if (action.type === "dataref-adjust") {
      const addNum = (labelText, key, placeholder) => {
        const lbl = document.createElement("span");
        lbl.className = "sub-label";
        lbl.textContent = labelText;
        mainRow.appendChild(lbl);
        const inp = document.createElement("input");
        inp.type = "number";
        inp.step = "any";
        inp.className = "act-num";
        inp.placeholder = placeholder || "";
        inp.value = action[key] !== undefined ? String(action[key]) : "";
        inp.addEventListener("input", () => {
          if (inp.value.trim() === "") {
            if (key === "adjustment") action[key] = 0;
            else delete action[key];
          } else {
            const v = parseFloat(inp.value);
            if (!Number.isNaN(v)) action[key] = v;
          }
          markDirty(true, "aircraft");
        });
        mainRow.appendChild(inp);
      };
      addNum("Delta:", "adjustment", "1");
      addNum("Min:", "min", "opt");
      addNum("Max:", "max", "opt");

      const limSel = document.createElement("select");
      limSel.className = "act-limit";
      limSel.innerHTML = '<option value="clamp">clamp</option><option value="wrap">wrap</option>';
      limSel.value = action["limit-type"] || "clamp";
      limSel.addEventListener("change", () => {
        action["limit-type"] = limSel.value;
        markDirty(true, "aircraft");
      });
      mainRow.appendChild(limSel);
    } else if (action.type === "dataref-toggle") {
      const addToggleNum = (labelText, key, defVal) => {
        const lbl = document.createElement("span");
        lbl.className = "sub-label";
        lbl.textContent = labelText;
        mainRow.appendChild(lbl);
        const inp = document.createElement("input");
        inp.type = "number";
        inp.step = "any";
        inp.className = "act-num";
        inp.value = action[key] !== undefined ? String(action[key]) : String(defVal);
        inp.addEventListener("input", () => {
          const v = parseFloat(inp.value);
          action[key] = Number.isNaN(v) ? defVal : v;
          markDirty(true, "aircraft");
        });
        mainRow.appendChild(inp);
      };
      addToggleNum("On:", "on-value", 1);
      addToggleNum("Off:", "off-value", 0);
    }

    const contLbl = document.createElement("label");
    contLbl.className = "checkbox-inline";
    contLbl.title = "Continue evaluating subsequent actions even if this action executes";
    const contChk = document.createElement("input");
    contChk.type = "checkbox";
    contChk.checked = Boolean(
      action["continue-to-next-action"] ||
      (action.condition && action.condition["continue-to-next-action"])
    );
    contChk.addEventListener("change", () => {
      if (contChk.checked) {
        action["continue-to-next-action"] = true;
      } else {
        delete action["continue-to-next-action"];
      }
      if (action.condition && typeof action.condition === "object") {
        delete action.condition["continue-to-next-action"];
      }
      markDirty(true, "aircraft");
    });
    contLbl.appendChild(contChk);
    const contSpan = document.createElement("span");
    contSpan.textContent = "Continue";
    contLbl.appendChild(contSpan);
    mainRow.appendChild(contLbl);

    // Condition toggle & delete action buttons
    const condBtn = document.createElement("button");
    condBtn.type = "button";
    condBtn.className = "btn icon-sm";
    const hasCond = action.condition && typeof action.condition === "object";
    condBtn.textContent = hasCond ? "- Cond" : "+ Cond";
    condBtn.title = "Toggle optional condition on this action";
    condBtn.addEventListener("click", () => {
      if (hasCond) {
        delete action.condition;
      } else {
        action.condition = { dataref: "", min: 0, max: 0 };
      }
      markDirty(true, "aircraft");
      renderActionsTab();
    });
    mainRow.appendChild(condBtn);

    const delActBtn = document.createElement("button");
    delActBtn.type = "button";
    delActBtn.className = "btn danger-icon";
    delActBtn.textContent = "×";
    delActBtn.title = "Remove action";
    delActBtn.disabled = actionsArr.length <= 1;
    delActBtn.addEventListener("click", () => {
      if (actionsArr.length <= 1) return;
      actionsArr.splice(actionIdx, 1);
      markDirty(true, "aircraft");
      renderActionsTab();
    });
    mainRow.appendChild(delActBtn);

    box.appendChild(mainRow);

    if (hasCond) {
      const cond = action.condition;
      const condRow = document.createElement("div");
      condRow.className = "action-cond-row";

      const lbl = document.createElement("span");
      lbl.className = "sub-label";
      lbl.textContent = "If DataRef:";
      condRow.appendChild(lbl);

      const drInput = document.createElement("input");
      drInput.type = "text";
      drInput.className = "cond-dr";
      drInput.placeholder = "sim/dataref/path";
      drInput.value = cond.dataref || "";
      attachAutocomplete(drInput, "dataref-all", (picked) => {
        cond.dataref = picked;
        markDirty(true, "aircraft");
      });
      drInput.addEventListener("input", () => {
        cond.dataref = drInput.value;
        markDirty(true, "aircraft");
      });
      condRow.appendChild(drInput);

      const isBit = cond.bit !== undefined;
      const kindSel = document.createElement("select");
      kindSel.className = "cond-mode";
      kindSel.innerHTML = '<option value="range">Range</option><option value="bit">Bit</option>';
      kindSel.value = isBit ? "bit" : "range";
      kindSel.addEventListener("change", () => {
        if (kindSel.value === "bit") {
          delete cond.min;
          delete cond.max;
          cond.bit = 0;
        } else {
          delete cond.bit;
          cond.min = 0;
          cond.max = 0;
        }
        markDirty(true, "aircraft");
        renderActionsTab();
      });
      condRow.appendChild(kindSel);

      if (isBit) {
        const bitIn = document.createElement("input");
        bitIn.type = "number";
        bitIn.className = "cond-num";
        bitIn.min = "0";
        bitIn.max = "31";
        bitIn.value = String(cond.bit ?? 0);
        bitIn.addEventListener("input", () => {
          const v = parseInt(bitIn.value, 10);
          cond.bit = Number.isNaN(v) ? 0 : v;
          markDirty(true, "aircraft");
        });
        condRow.appendChild(bitIn);
      } else {
        const minIn = document.createElement("input");
        minIn.type = "number";
        minIn.step = "any";
        minIn.className = "cond-num";
        minIn.placeholder = "min";
        minIn.value = cond.min !== undefined ? String(cond.min) : "0";
        minIn.addEventListener("input", () => {
          const v = parseFloat(minIn.value);
          cond.min = Number.isNaN(v) ? 0 : v;
          markDirty(true, "aircraft");
        });
        condRow.appendChild(minIn);

        const toLbl = document.createElement("span");
        toLbl.className = "sub-label";
        toLbl.textContent = "to";
        condRow.appendChild(toLbl);

        const maxIn = document.createElement("input");
        maxIn.type = "number";
        maxIn.step = "any";
        maxIn.className = "cond-num";
        maxIn.placeholder = "max";
        maxIn.value = cond.max !== undefined ? String(cond.max) : "0";
        maxIn.addEventListener("input", () => {
          const v = parseFloat(maxIn.value);
          cond.max = Number.isNaN(v) ? 0 : v;
          markDirty(true, "aircraft");
        });
        condRow.appendChild(maxIn);
      }

      box.appendChild(condRow);
    }

    return box;
  }

  function renderActionsTab() {
    ensureDraftShape();
    const modeKey = getActiveModeKey();
    const pair = MODE_PAIRS[currentModeIndex] || MODE_PAIRS[0];

    const heading = document.getElementById("actions-mode-heading");
    if (heading) {
      heading.textContent =
        "Mode: " + modeKey + (isShifted ? " (" + pair.label + " Shifted)" : " (" + pair.label + ")");
    }

    const modeDescInput = document.getElementById("mode-description");
    if (modeDescInput) {
      const modeObj = draftConfig.modes[modeKey];
      modeDescInput.value = (modeObj && typeof modeObj.description === "string") ? modeObj.description : "";
    }

    const tbody = document.getElementById("mapping-rows");
    if (!tbody) return;
    tbody.innerHTML = "";

    const mappings = getMappingsForMode(modeKey);
    if (mappings.length === 0) {
      const tr = document.createElement("tr");
      tr.className = "empty-row";
      const td = document.createElement("td");
      td.colSpan = 5;
      td.textContent =
        'No mappings in "' + modeKey + '" mode yet. Press or turn an IFR-1 control or click "+ Add Mapping".';
      tr.appendChild(td);
      tbody.appendChild(tr);
      return;
    }

    const controls = getControlsForMode(modeKey);

    for (const item of mappings) {
      const mapKey = modeKey + ":" + item.control + ":" + item.event;
      const isExpanded = expandedMappings.has(mapKey);
      if (!Array.isArray(item.data.actions) || item.data.actions.length === 0) {
        item.data.actions = [makeActionDefaults("command")];
      }

      const tr = document.createElement("tr");
      tr.dataset.mapKey = mapKey;
      if (highlightedKey === mapKey) {
        tr.classList.add("highlighted");
      }

      // Control select
      const tdCtrl = document.createElement("td");
      const ctrlSel = document.createElement("select");
      const ctrlOptions = controls.includes(item.control) ? controls : [item.control, ...controls];
      for (const c of ctrlOptions) {
        const opt = document.createElement("option");
        opt.value = c;
        opt.textContent = c;
        ctrlSel.appendChild(opt);
      }
      ctrlSel.value = item.control;
      ctrlSel.addEventListener("change", () => {
        const newCtrl = ctrlSel.value;
        const validEvents = getEventsForControl(newCtrl);
        const newEvent = validEvents.includes(item.event) ? item.event : validEvents[0];
        const modeObj = ensureModeObject(modeKey);
        if (
          (newCtrl !== item.control || newEvent !== item.event) &&
          modeObj[newCtrl] &&
          modeObj[newCtrl][newEvent]
        ) {
          ctrlSel.value = item.control;
          setValidationBanner(
            `Cannot change to "${newCtrl}" (${newEvent}): a mapping already exists for that control and event.`
          );
          return;
        }
        const oldData = item.data;
        delete modeObj[item.control][item.event];
        if (Object.keys(modeObj[item.control]).length === 0) {
          delete modeObj[item.control];
        }
        if (!modeObj[newCtrl] || typeof modeObj[newCtrl] !== "object") {
          modeObj[newCtrl] = {};
        }
        modeObj[newCtrl][newEvent] = oldData;
        expandedMappings.delete(mapKey);
        expandedMappings.add(modeKey + ":" + newCtrl + ":" + newEvent);
        markDirty(true, "aircraft");
        renderActionsTab();
      });
      tdCtrl.appendChild(ctrlSel);
      tr.appendChild(tdCtrl);

      // Event select
      const tdEv = document.createElement("td");
      const evSel = document.createElement("select");
      const evOptions = getEventsForControl(item.control);
      for (const ev of evOptions) {
        const opt = document.createElement("option");
        opt.value = ev;
        opt.textContent = ev;
        evSel.appendChild(opt);
      }
      evSel.value = item.event;
      evSel.addEventListener("change", () => {
        const newEv = evSel.value;
        if (newEv === item.event) return;
        const modeObj = ensureModeObject(modeKey);
        if (modeObj[item.control] && modeObj[item.control][newEv]) {
          evSel.value = item.event;
          setValidationBanner(
            `Cannot change to "${item.control}" (${newEv}): a mapping already exists for that event.`
          );
          return;
        }
        const oldData = item.data;
        delete modeObj[item.control][item.event];
        modeObj[item.control][newEv] = oldData;
        expandedMappings.delete(mapKey);
        expandedMappings.add(modeKey + ":" + item.control + ":" + newEv);
        markDirty(true, "aircraft");
        renderActionsTab();
      });
      tdEv.appendChild(evSel);
      tr.appendChild(tdEv);

      // Description
      const tdDesc = document.createElement("td");
      const descIn = document.createElement("input");
      descIn.type = "text";
      descIn.placeholder = "Short description";
      descIn.value = item.data.description || "";
      descIn.addEventListener("input", () => {
        if (descIn.value.trim() === "") delete item.data.description;
        else item.data.description = descIn.value;
        markDirty(true, "aircraft");
      });
      tdDesc.appendChild(descIn);
      tr.appendChild(tdDesc);

      // Actions toggle button
      const tdAct = document.createElement("td");
      const actBtn = document.createElement("button");
      actBtn.type = "button";
      actBtn.className = "btn secondary btn-rules-toggle" + (item.data.actions.length > 0 ? " has-rules" : "");
      actBtn.textContent = (isExpanded ? "Hide (" : "Actions (") + item.data.actions.length + ")";
      actBtn.addEventListener("click", () => {
        if (isExpanded) expandedMappings.delete(mapKey);
        else expandedMappings.add(mapKey);
        renderActionsTab();
      });
      tdAct.appendChild(actBtn);
      tr.appendChild(tdAct);

      // Delete mapping button
      const tdDel = document.createElement("td");
      tdDel.className = "col-del";
      const delBtn = document.createElement("button");
      delBtn.type = "button";
      delBtn.className = "btn danger-icon";
      delBtn.textContent = "×";
      delBtn.title = "Delete mapping";
      delBtn.addEventListener("click", () => {
        const modeObj = draftConfig.modes[modeKey];
        if (modeObj && modeObj[item.control]) {
          delete modeObj[item.control][item.event];
          if (Object.keys(modeObj[item.control]).length === 0) {
            delete modeObj[item.control];
          }
        }
        expandedMappings.delete(mapKey);
        markDirty(true, "aircraft");
        renderActionsTab();
      });
      tdDel.appendChild(delBtn);
      tr.appendChild(tdDel);

      tbody.appendChild(tr);

      if (isExpanded) {
        const detailTr = document.createElement("tr");
        detailTr.className = "actions-detail-row";
        const detailTd = document.createElement("td");
        detailTd.colSpan = 5;

        const listDiv = document.createElement("div");
        listDiv.className = "action-list";
        item.data.actions.forEach((act, idx) => {
          listDiv.appendChild(renderActionItem(act, idx, item.data.actions, mapKey));
        });

        const footerRow = document.createElement("div");
        footerRow.className = "action-footer-row";
        const addActBtn = document.createElement("button");
        addActBtn.type = "button";
        addActBtn.className = "btn secondary btn-rules-toggle";
        addActBtn.textContent = "+ Add Action";
        addActBtn.addEventListener("click", () => {
          item.data.actions.push(makeActionDefaults("command"));
          markDirty(true, "aircraft");
          renderActionsTab();
        });
        footerRow.appendChild(addActBtn);
        listDiv.appendChild(footerRow);

        detailTd.appendChild(listDiv);
        detailTr.appendChild(detailTd);
        tbody.appendChild(detailTr);
      }
    }
  }

  function evaluateRulePreview(rule) {
    if (!rule || !rule.dataref) return false;
    const info = liveValues[rule.dataref];
    if (!info || !info.found || info.unsupported) return false;
    const val = Number(info.value);
    if (!Number.isFinite(val)) return false;
    if (rule.bit !== undefined) {
      const bit = parseInt(rule.bit, 10);
      if (Number.isNaN(bit) || bit < 0 || bit > 31) return false;
      return ((Math.trunc(val) >>> 0) & (1 << bit)) !== 0;
    }
    const min = Number(rule.min ?? 0);
    const max = Number(rule.max ?? 0);
    return val >= min && val <= max;
  }

  function updateLiveBadge(liveSpan, dataref) {
    liveSpan.dataset.liveDr = dataref || "";
    liveSpan.classList.remove("found", "missing");
    const info = dataref ? liveValues[dataref] : null;
    if (!dataref) {
      liveSpan.textContent = "—";
    } else if (!info) {
      liveSpan.textContent = "...";
    } else if (!info.found) {
      liveSpan.textContent = "not found";
      liveSpan.classList.add("missing");
    } else if (info.unsupported) {
      liveSpan.textContent = "unsupported";
      liveSpan.classList.add("missing");
    } else {
      liveSpan.textContent = info.isInteger
        ? String(Math.round(info.value))
        : Number(info.value).toFixed(3);
      liveSpan.classList.add("found");
    }
  }

  function updateLedLiveDisplays() {
    ensureDraftShape();
    const grid = document.getElementById("led-grid");
    if (!grid) return;

    const cards = grid.querySelectorAll(".led-card");
    LED_DEFS.forEach((led, ledIdx) => {
      const card = cards[ledIdx];
      if (!card) return;
      const conditions = draftConfig.output[led.key]?.conditions;
      if (!Array.isArray(conditions)) return;

      let matchedIndex = -1;
      for (let i = 0; i < conditions.length; i++) {
        if (evaluateRulePreview(conditions[i])) {
          matchedIndex = i;
          break;
        }
      }

      const dot = card.querySelector(".led-dot");
      if (dot) {
        dot.classList.remove("on", "off", "blinking");
        if (matchedIndex >= 0) {
          dot.classList.add("on");
          if (conditions[matchedIndex].mode === "blink") {
            dot.classList.add("blinking");
          }
        } else {
          dot.classList.add("off");
        }
      }

      const rows = card.querySelectorAll(".rule-row");
      conditions.forEach((cond, idx) => {
        const row = rows[idx];
        if (!row) return;
        row.classList.toggle("matched", idx === matchedIndex);
        const liveSpan = row.querySelector(".live-val");
        if (liveSpan) {
          updateLiveBadge(liveSpan, cond.dataref || "");
        }
      });
    });
  }

  function renderLedsTab() {
    ensureDraftShape();
    const grid = document.getElementById("led-grid");
    if (!grid) return;
    grid.innerHTML = "";

    for (const led of LED_DEFS) {
      if (!draftConfig.output[led.key] || typeof draftConfig.output[led.key] !== "object") {
        draftConfig.output[led.key] = { conditions: [] };
      }
      if (!Array.isArray(draftConfig.output[led.key].conditions)) {
        draftConfig.output[led.key].conditions = [];
      }
      const conditions = draftConfig.output[led.key].conditions;

      const card = document.createElement("div");
      card.className = "led-card";

      let matchedIndex = -1;
      for (let i = 0; i < conditions.length; i++) {
        if (evaluateRulePreview(conditions[i])) {
          matchedIndex = i;
          break;
        }
      }

      const header = document.createElement("div");
      header.className = "led-card-header";

      const lblGroup = document.createElement("div");
      lblGroup.className = "led-label-group";

      const dot = document.createElement("span");
      dot.className = "led-dot";
      if (matchedIndex >= 0) {
        dot.classList.add("on");
        if (conditions[matchedIndex].mode === "blink") {
          dot.classList.add("blinking");
        }
      } else {
        dot.classList.add("off");
      }
      lblGroup.appendChild(dot);

      const title = document.createElement("strong");
      title.textContent = led.label + " LED";
      lblGroup.appendChild(title);
      header.appendChild(lblGroup);

      const addRuleBtn = document.createElement("button");
      addRuleBtn.type = "button";
      addRuleBtn.className = "btn secondary btn-rules-toggle";
      addRuleBtn.textContent = "+ Add Condition";
      addRuleBtn.addEventListener("click", () => {
        conditions.push({ dataref: "", min: 1, max: 1, mode: "solid" });
        markDirty(true, "aircraft");
        renderLedsTab();
        pollLiveDataRefs();
      });
      header.appendChild(addRuleBtn);

      card.appendChild(header);

      if (conditions.length > 0) {
        const table = document.createElement("table");
        table.className = "led-rules-table";
        table.innerHTML =
          "<thead><tr>" +
          '<th class="col-rule-dr">DataRef</th>' +
          '<th class="col-rule-live">Live</th>' +
          '<th class="col-rule-kind">Match</th>' +
          '<th class="col-rule-num">Min / Bit</th>' +
          '<th class="col-rule-num">Max</th>' +
          '<th class="col-rule-mode">Mode</th>' +
          '<th class="col-rule-rate">Hz</th>' +
          '<th class="col-rule-actions"></th>' +
          "</tr></thead>";
        const tbody = document.createElement("tbody");

        conditions.forEach((cond, idx) => {
          const tr = document.createElement("tr");
          tr.className = "rule-row" + (idx === matchedIndex ? " matched" : "");

          // DataRef input
          const tdDr = document.createElement("td");
          const drIn = document.createElement("input");
          drIn.type = "text";
          drIn.placeholder = "sim/dataref/path";
          drIn.value = cond.dataref || "";
          attachAutocomplete(drIn, "dataref-all", (picked) => {
            cond.dataref = picked;
            markDirty(true, "aircraft");
            pollLiveDataRefs();
          });
          drIn.addEventListener("input", () => {
            cond.dataref = drIn.value;
            markDirty(true, "aircraft");
            updateLedLiveDisplays();
          });
          tdDr.appendChild(drIn);
          tr.appendChild(tdDr);

          // Live value badge
          const tdLive = document.createElement("td");
          const liveSpan = document.createElement("span");
          liveSpan.className = "live-val";
          updateLiveBadge(liveSpan, cond.dataref || "");
          tdLive.appendChild(liveSpan);
          tr.appendChild(tdLive);

          // Match kind (Range vs Bit)
          const isBit = cond.bit !== undefined;
          const tdKind = document.createElement("td");
          const kindSel = document.createElement("select");
          kindSel.innerHTML = '<option value="range">Range</option><option value="bit">Bit</option>';
          kindSel.value = isBit ? "bit" : "range";
          kindSel.addEventListener("change", () => {
            if (kindSel.value === "bit") {
              delete cond.min;
              delete cond.max;
              cond.bit = 0;
            } else {
              delete cond.bit;
              cond.min = 1;
              cond.max = 1;
            }
            markDirty(true, "aircraft");
            renderLedsTab();
          });
          tdKind.appendChild(kindSel);
          tr.appendChild(tdKind);

          // Min / Bit
          const tdMin = document.createElement("td");
          const minIn = document.createElement("input");
          minIn.type = "number";
          minIn.step = isBit ? "1" : "any";
          if (isBit) {
            minIn.min = "0";
            minIn.max = "31";
          }
          minIn.value = isBit ? String(cond.bit ?? 0) : String(cond.min ?? 0);
          minIn.addEventListener("input", () => {
            if (isBit) {
              const v = parseInt(minIn.value, 10);
              cond.bit = Number.isNaN(v) ? 0 : v;
            } else {
              const v = parseFloat(minIn.value);
              cond.min = Number.isNaN(v) ? 0 : v;
            }
            markDirty(true, "aircraft");
          });
          tdMin.appendChild(minIn);
          tr.appendChild(tdMin);

          // Max
          const tdMax = document.createElement("td");
          const maxIn = document.createElement("input");
          maxIn.type = "number";
          maxIn.step = "any";
          maxIn.disabled = isBit;
          maxIn.value = isBit ? "" : String(cond.max ?? 0);
          maxIn.addEventListener("input", () => {
            const v = parseFloat(maxIn.value);
            cond.max = Number.isNaN(v) ? 0 : v;
            markDirty(true, "aircraft");
          });
          tdMax.appendChild(maxIn);
          tr.appendChild(tdMax);

          // Mode (solid / blink)
          const tdMode = document.createElement("td");
          const modeSel = document.createElement("select");
          modeSel.innerHTML = '<option value="solid">solid</option><option value="blink">blink</option>';
          modeSel.value = cond.mode === "blink" ? "blink" : "solid";
          modeSel.addEventListener("change", () => {
            cond.mode = modeSel.value;
            if (cond.mode === "blink" && cond["blink-rate"] === undefined) {
              cond["blink-rate"] = 1.0;
            } else if (cond.mode === "solid") {
              delete cond["blink-rate"];
            }
            markDirty(true, "aircraft");
            renderLedsTab();
          });
          tdMode.appendChild(modeSel);
          tr.appendChild(tdMode);

          // Blink rate
          const tdRate = document.createElement("td");
          const rateIn = document.createElement("input");
          rateIn.type = "number";
          rateIn.step = "0.1";
          rateIn.min = "0.1";
          rateIn.disabled = cond.mode !== "blink";
          rateIn.value = cond.mode === "blink" ? String(cond["blink-rate"] ?? 1.0) : "";
          rateIn.addEventListener("input", () => {
            const v = parseFloat(rateIn.value);
            cond["blink-rate"] = Number.isNaN(v) ? 1.0 : v;
            markDirty(true, "aircraft");
          });
          tdRate.appendChild(rateIn);
          tr.appendChild(tdRate);

          // Row actions (up / down / delete)
          const tdAct = document.createElement("td");
          tdAct.className = "col-rule-actions";

          const upBtn = document.createElement("button");
          upBtn.type = "button";
          upBtn.className = "btn icon-sm";
          upBtn.textContent = "▲";
          upBtn.disabled = idx === 0;
          upBtn.addEventListener("click", () => {
            const tmp = conditions[idx - 1];
            conditions[idx - 1] = conditions[idx];
            conditions[idx] = tmp;
            markDirty(true, "aircraft");
            renderLedsTab();
          });
          tdAct.appendChild(upBtn);

          const dnBtn = document.createElement("button");
          dnBtn.type = "button";
          dnBtn.className = "btn icon-sm";
          dnBtn.textContent = "▼";
          dnBtn.disabled = idx === conditions.length - 1;
          dnBtn.addEventListener("click", () => {
            const tmp = conditions[idx + 1];
            conditions[idx + 1] = conditions[idx];
            conditions[idx] = tmp;
            markDirty(true, "aircraft");
            renderLedsTab();
          });
          tdAct.appendChild(dnBtn);

          const delBtn = document.createElement("button");
          delBtn.type = "button";
          delBtn.className = "btn danger-icon";
          delBtn.textContent = "×";
          delBtn.addEventListener("click", () => {
            conditions.splice(idx, 1);
            markDirty(true, "aircraft");
            renderLedsTab();
          });
          tdAct.appendChild(delBtn);

          tr.appendChild(tdAct);
          tbody.appendChild(tr);
        });

        table.appendChild(tbody);
        card.appendChild(table);
      }

      grid.appendChild(card);
    }
  }

  function renderIndicatorTab() {
    const osdSel = document.getElementById("osd-position");
    if (osdSel) {
      osdSel.value = draftGlobal.osd_position || "disabled";
    }
    const dbgChk = document.getElementById("aircraft-debug");
    if (dbgChk) {
      dbgChk.checked = Boolean(draftConfig.debug);
    }
  }

  function renderAll() {
    updateTopbarStatus();
    renderCopyFromDropdown();
    renderActionsTab();
    renderLedsTab();
    renderIndicatorTab();
  }

  // ---- Autocomplete ----
  function hideAutocomplete() {
    clearTimeout(acTimer);
    const popup = document.getElementById("autocomplete-popup");
    if (popup) popup.classList.add("hidden");
    acActiveInput = null;
    acItems = [];
    acActiveIndex = -1;
    acOnPick = null;
  }

  function positionAutocomplete(input) {
    const popup = document.getElementById("autocomplete-popup");
    if (!popup || !input) return;
    const rect = input.getBoundingClientRect();
    popup.style.left = rect.left + "px";
    popup.style.width = Math.max(rect.width, 380) + "px";
    const spaceBelow = window.innerHeight - rect.bottom - 12;
    if (spaceBelow < 180 && rect.top > 200) {
      popup.style.top = "auto";
      popup.style.bottom = window.innerHeight - rect.top + 4 + "px";
    } else {
      popup.style.bottom = "auto";
      popup.style.top = rect.bottom + 4 + "px";
    }
  }

  function renderAutocompletePopup() {
    const popup = document.getElementById("autocomplete-popup");
    if (!popup) return;
    if (!acItems.length || !acActiveInput) {
      popup.classList.add("hidden");
      return;
    }
    popup.innerHTML = "";
    acItems.forEach((item, idx) => {
      const div = document.createElement("div");
      div.className = "ac-item" + (idx === acActiveIndex ? " active" : "");

      const pathDiv = document.createElement("div");
      pathDiv.className = "ac-path";
      const pathSpan = document.createElement("span");
      pathSpan.textContent = item.path;
      pathDiv.appendChild(pathSpan);
      if (item.type) {
        const typeSpan = document.createElement("span");
        typeSpan.className = "ac-type";
        typeSpan.textContent = item.type;
        pathDiv.appendChild(typeSpan);
      }
      div.appendChild(pathDiv);

      if (item.description) {
        const descDiv = document.createElement("div");
        descDiv.className = "ac-desc";
        descDiv.textContent = item.description;
        div.appendChild(descDiv);
      }

      div.addEventListener("mousedown", (e) => {
        e.preventDefault();
        pickAutocompleteItem(idx);
      });
      popup.appendChild(div);
    });
    positionAutocomplete(acActiveInput);
    popup.classList.remove("hidden");
  }

  function pickAutocompleteItem(idx) {
    const item = acItems[idx];
    if (!item || !acActiveInput) return;
    acActiveInput.value = item.path;
    if (acOnPick) acOnPick(item.path);
    hideAutocomplete();
  }

  async function queryCatalog(mode, query) {
    if (!hasBridge()) return [];
    try {
      if (mode === "command") {
        const res = normalizeBridgeResponse(
          await window.xplane.searchCommands({ query, limit: 40 })
        );
        return (res && res.items) || [];
      }
      const writableOnly = mode === "dataref-writable";
      const res = normalizeBridgeResponse(
        await window.xplane.searchDataRefs({ query, limit: 40, writableOnly })
      );
      return (res && res.items) || [];
    } catch {
      return [];
    }
  }

  function attachAutocomplete(input, mode, onPick) {
    input.addEventListener("input", () => {
      acActiveInput = input;
      acOnPick = onPick;
      clearTimeout(acTimer);
      acTimer = setTimeout(async () => {
        const items = await queryCatalog(mode, input.value);
        if (acActiveInput !== input) return;
        acItems = items;
        acActiveIndex = items.length > 0 ? 0 : -1;
        renderAutocompletePopup();
      }, 90);
    });

    input.addEventListener("keydown", (e) => {
      if (acActiveInput !== input || !acItems.length) return;
      if (e.key === "ArrowDown") {
        e.preventDefault();
        acActiveIndex = (acActiveIndex + 1) % acItems.length;
        renderAutocompletePopup();
      } else if (e.key === "ArrowUp") {
        e.preventDefault();
        acActiveIndex = (acActiveIndex - 1 + acItems.length) % acItems.length;
        renderAutocompletePopup();
      } else if (e.key === "Enter" && acActiveIndex >= 0) {
        e.preventDefault();
        pickAutocompleteItem(acActiveIndex);
      } else if (e.key === "Escape") {
        hideAutocomplete();
      }
    });

    input.addEventListener("blur", () => {
      setTimeout(() => {
        if (!acPointerInPopup && acActiveInput === input) {
          hideAutocomplete();
        }
      }, 120);
    });
  }

  // ---- Live DataRef Polling (LEDs tab) ----
  async function pollLiveDataRefs() {
    if (activeTab !== "leds" || !hasBridge() || livePollInFlight) return;
    const refs = new Set();
    for (const led of LED_DEFS) {
      const conds = draftConfig.output?.[led.key]?.conditions;
      if (Array.isArray(conds)) {
        for (const c of conds) {
          if (c && c.dataref) refs.add(c.dataref);
        }
      }
    }
    if (refs.size === 0) return;
    livePollInFlight = true;
    try {
      const parsed = normalizeBridgeResponse(
        await window.xplane.readDataRefs({ datarefs: Array.from(refs) })
      );
      if (parsed && parsed.values) {
        liveValues = parsed.values;
        updateLedLiveDisplays();
      }
    } catch {
      // ignore transient poll errors
    } finally {
      livePollInFlight = false;
    }
  }

  function startLivePolling() {
    stopLivePolling();
    pollLiveDataRefs();
    livePollTimer = setInterval(pollLiveDataRefs, 500);
  }

  function stopLivePolling() {
    if (livePollTimer) {
      clearInterval(livePollTimer);
      livePollTimer = null;
    }
  }

  // ---- Validation & Save/Discard ----
  function validateBeforeSave() {
    if (!draftConfig.modes || typeof draftConfig.modes !== "object") return "";
    for (const [modeKey, modeObj] of Object.entries(draftConfig.modes)) {
      if (!modeObj || typeof modeObj !== "object") continue;
      for (const [ctrl, ctrlObj] of Object.entries(modeObj)) {
        if (ctrl === "description" || !ctrlObj || typeof ctrlObj !== "object") continue;
        for (const [ev, evObj] of Object.entries(ctrlObj)) {
          if (!evObj || !Array.isArray(evObj.actions)) continue;
          for (const act of evObj.actions) {
            if (!act.value || String(act.value).trim() === "") {
              return `Mode "${modeKey}" -> ${ctrl} (${ev}) has an action with an empty Command / DataRef / Sound value.`;
            }
            if (act.condition && (!act.condition.dataref || String(act.condition.dataref).trim() === "")) {
              return `Mode "${modeKey}" -> ${ctrl} (${ev}) has a condition with an empty DataRef.`;
            }
            if (act.conditions !== undefined) {
              const condList = Array.isArray(act.conditions) ? act.conditions : [act.conditions];
              for (const c of condList) {
                if (!c || !c.dataref || String(c.dataref).trim() === "") {
                  return `Mode "${modeKey}" -> ${ctrl} (${ev}) has a condition with an empty DataRef.`;
                }
              }
            }
          }
        }
      }
    }
    if (draftConfig.output && typeof draftConfig.output === "object") {
      for (const led of LED_DEFS) {
        const conds = draftConfig.output[led.key]?.conditions;
        if (!Array.isArray(conds)) continue;
        for (const c of conds) {
          if (!c.dataref || String(c.dataref).trim() === "") {
            return `${led.label} LED has a condition with an empty DataRef.`;
          }
        }
      }
    }
    return "";
  }

  async function saveChanges() {
    const err = validateBeforeSave();
    if (err) {
      setValidationBanner(err);
      return;
    }
    if (!hasBridge()) {
      markDirty(false);
      setStatusText("Saved (preview mode — no simulator bridge).", false);
      return;
    }
    try {
      const payload = {};
      if (isAircraftDirty) payload.aircraftConfig = draftConfig;
      if (isGlobalDirty) payload.globalSettings = draftGlobal;
      const res = normalizeBridgeResponse(
        await window.xplane.saveConfig(payload)
      );
      if (!res.ok) {
        setStatusText(res.error || "Save failed.", true);
        if (res.aircraftConfig) {
          draftConfig = res.aircraftConfig;
          renderAll();
        }
        return;
      }
      if (res.aircraftConfig) draftConfig = res.aircraftConfig;
      if (res.globalSettings) draftGlobal = res.globalSettings;
      if (Array.isArray(res.savedAircraft)) savedAircraft = res.savedAircraft;
      markDirty(false);
      renderAll();
      setStatusText("Configuration saved.", false);
    } catch (e) {
      setStatusText("Save failed: " + e, true);
    }
  }

  async function discardChanges() {
    if (!hasBridge()) {
      markDirty(false);
      renderAll();
      return;
    }
    try {
      const res = normalizeBridgeResponse(await window.xplane.discardConfig({}));
      if (res && res.ok) {
        if (res.aircraftConfig) draftConfig = res.aircraftConfig;
        if (res.globalSettings) draftGlobal = res.globalSettings;
        markDirty(false);
        renderAll();
        setStatusText("Changes discarded.", false);
      }
    } catch (e) {
      setStatusText("Discard failed: " + e, true);
    }
  }

  // ---- About Tab ----
  async function loadLegalTextIfNeeded() {
    if (legalTextLoaded || legalTextLoading) return;
    const viewer = document.getElementById("about-legal-text");
    if (!hasBridge()) {
      if (viewer) viewer.value = "Legal text available when running inside X-Plane.";
      return;
    }
    legalTextLoading = true;
    try {
      const res = normalizeBridgeResponse(await window.xplane.getLegalText({}));
      if (viewer) {
        viewer.value = res && res.ok ? res.text : ((res && res.error) || "Failed to load legal text.");
      }
      legalTextLoaded = Boolean(res && res.ok);
    } catch {
      if (viewer) viewer.value = "Failed to load legal text.";
    } finally {
      legalTextLoading = false;
    }
  }

  function openExternalUrl(url) {
    if (window.xplane && typeof window.xplane.openExternalUrl === "function") {
      window.xplane.openExternalUrl({ url });
    }
  }

  // ---- Hardware Event Handling ----
  function handleHardwareEvent(ev) {
    if (typeof ev.modeIndex === "number" && ev.modeIndex >= 0 && ev.modeIndex < MODE_PAIRS.length) {
      currentModeIndex = ev.modeIndex;
    }
    if (typeof ev.shifted === "boolean") {
      isShifted = ev.shifted;
    }
    updateTopbarStatus();

    const modeKey = ev.modeKey || getActiveModeKey();
    const banner = document.getElementById("last-event");
    if (ev.event === "mode-change") {
      if (banner) {
        banner.textContent = "Switched to mode: " + modeKey;
      }
      renderActionsTab();
      return;
    }

    if (!ev.control || !ev.event) return;
    if (banner) {
      banner.textContent = `Hardware event: [${modeKey}] ${ev.control} -> ${ev.event}`;
    }

    const modeObj = ensureModeObject(modeKey);
    if (!modeObj[ev.control] || typeof modeObj[ev.control] !== "object") {
      modeObj[ev.control] = {};
    }
    if (!modeObj[ev.control][ev.event]) {
      modeObj[ev.control][ev.event] = {
        description: "",
        actions: [makeActionDefaults("command")],
      };
      markDirty(true, "aircraft");
    }

    const mapKey = modeKey + ":" + ev.control + ":" + ev.event;
    highlightedKey = mapKey;
    expandedMappings.add(mapKey);
    renderActionsTab();

    const row = document.querySelector(`tr[data-map-key="${CSS.escape(mapKey)}"]`);
    if (row) {
      row.scrollIntoView({ block: "nearest", behavior: "smooth" });
    }
  }

  function applyInitialStatePayload(data) {
    if (!data || typeof data !== "object") return;
    isControllerConnected = Boolean(data.connected);
    if (typeof data.modeIndex === "number") currentModeIndex = data.modeIndex;
    if (typeof data.shifted === "boolean") isShifted = data.shifted;
    if (data.aircraftConfig) draftConfig = data.aircraftConfig;
    if (data.globalSettings) draftGlobal = data.globalSettings;
    if (Array.isArray(data.savedAircraft)) savedAircraft = data.savedAircraft;
    hasGenericTemplate = Boolean(data.hasGenericTemplate);

    initialStateLoaded = true;
    markDirty(false);
    renderAll();

    const stats = data.catalogStats;
    if (stats) {
      setStatusText(
        `Catalog ready (${stats.commands || 0} commands, ${stats.dataRefs || 0} datarefs).`,
        false
      );
    } else {
      setStatusText("Ready.", false);
    }
  }

  window.ifr1OnEvent = function (ev) {
    if (!ev || typeof ev !== "object") return;
    if (ev.type === "initialState") {
      applyInitialStatePayload(ev);
    } else if (ev.type === "status") {
      const prevMode = getActiveModeKey();
      isControllerConnected = Boolean(ev.connected);
      if (typeof ev.modeIndex === "number") currentModeIndex = ev.modeIndex;
      if (typeof ev.shifted === "boolean") isShifted = ev.shifted;
      updateTopbarStatus();
      if (getActiveModeKey() !== prevMode) {
        renderActionsTab();
      }
    } else if (ev.type === "aircraftChanged") {
      const discardedEdits = isAircraftDirty;
      if (ev.aircraftConfig) draftConfig = ev.aircraftConfig;
      if (Array.isArray(ev.savedAircraft)) savedAircraft = ev.savedAircraft;
      liveValues = {};
      markDirty(false);
      renderAll();
      if (discardedEdits) {
        setStatusText("Aircraft changed; unsaved edits to the previous aircraft were discarded.", true);
      }
    } else if (ev.type === "windowVisibility") {
      if (ev.visible) {
        if (!isAircraftDirty && ev.aircraftConfig) draftConfig = ev.aircraftConfig;
        if (!isGlobalDirty && ev.globalSettings) draftGlobal = ev.globalSettings;
        if (Array.isArray(ev.savedAircraft)) savedAircraft = ev.savedAircraft;
        renderAll();
        if (activeTab === "leds") startLivePolling();
      } else {
        stopLivePolling();
        hideAutocomplete();
      }
    } else if (ev.type === "hardwareEvent") {
      handleHardwareEvent(ev);
    }
  };

  // ---- Initialization ----
  async function init() {
    // Tab switching
    document.querySelectorAll(".tab").forEach((btn) => {
      btn.addEventListener("click", () => {
        const target = btn.dataset.tab;
        if (!target) return;
        activeTab = target;
        document.querySelectorAll(".tab").forEach((t) => t.classList.toggle("active", t === btn));
        document.querySelectorAll(".tab-panel").forEach((p) => {
          p.classList.toggle("active", p.id === "tab-" + target);
        });
        hideAutocomplete();
        if (target === "leds") startLivePolling();
        else stopLivePolling();
        if (target === "about") loadLegalTextIfNeeded();
      });
    });

    // Offline mode & shift controls
    document.getElementById("offline-mode-select")?.addEventListener("change", (e) => {
      currentModeIndex = parseInt(e.target.value, 10) || 0;
      highlightedKey = "";
      updateTopbarStatus();
      renderActionsTab();
    });

    document.getElementById("shift-badge")?.addEventListener("click", () => {
      if (isControllerConnected) return;
      isShifted = !isShifted;
      highlightedKey = "";
      updateTopbarStatus();
      renderActionsTab();
    });

    // Mode description
    document.getElementById("mode-description")?.addEventListener("input", (e) => {
      const modeKey = getActiveModeKey();
      const modeObj = ensureModeObject(modeKey);
      const val = e.target.value;
      if (val.trim() === "") delete modeObj.description;
      else modeObj.description = val;
      markDirty(true, "aircraft");
    });

    // Add Mapping
    document.getElementById("btn-add-row")?.addEventListener("click", () => {
      const modeKey = getActiveModeKey();
      const modeObj = ensureModeObject(modeKey);
      const controls = getControlsForMode(modeKey);
      let chosenCtrl = "";
      let chosenEv = "";
      for (const c of controls) {
        for (const ev of getEventsForControl(c)) {
          if (!modeObj[c] || !modeObj[c][ev]) {
            chosenCtrl = c;
            chosenEv = ev;
            break;
          }
        }
        if (chosenCtrl) break;
      }
      if (!chosenCtrl) {
        setValidationBanner("All controls and events already have mappings in this mode.");
        return;
      }
      if (!modeObj[chosenCtrl]) modeObj[chosenCtrl] = {};
      modeObj[chosenCtrl][chosenEv] = {
        description: "",
        actions: [makeActionDefaults("command")],
      };
      const mapKey = modeKey + ":" + chosenCtrl + ":" + chosenEv;
      highlightedKey = mapKey;
      expandedMappings.add(mapKey);
      markDirty(true, "aircraft");
      renderActionsTab();
    });

    // Copy From
    document.getElementById("btn-copy-from")?.addEventListener("click", async () => {
      const sel = document.getElementById("copy-source");
      if (!sel || !sel.value) {
        setStatusText("Select a source aircraft to copy from.", true);
        return;
      }
      const sourcePath = sel.value;
      const sourceLabel = sel.options[sel.selectedIndex]?.textContent || sourcePath;
      const includeLeds = Boolean(document.getElementById("copy-include-leds")?.checked);
      const currentName = draftConfig.aircraft_name || draftConfig.name || "this aircraft";

      const confirmed = await showConfirmDialog({
        title: "Overwrite Configuration?",
        message: `Are you sure you want to copy ${includeLeds ? "actions and LEDs" : "actions"} from "${sourceLabel}"? This will overwrite the current ${includeLeds ? "actions and LEDs" : "actions"} for "${currentName}".`,
      });
      if (!confirmed) return;

      if (!hasBridge()) {
        setStatusText("Copy From requires the simulator bridge.", true);
        return;
      }

      try {
        const res = normalizeBridgeResponse(
          await window.xplane.copyFromAircraft({
            sourceRelativePath: sourcePath,
            includeLeds,
          })
        );
        if (!res || !res.ok) {
          setStatusText((res && res.error) || "Copy failed.", true);
          return;
        }
        if (res.aircraftConfig) {
          draftConfig = res.aircraftConfig;
        }
        expandedMappings.clear();
        highlightedKey = "";
        markDirty(true, "aircraft");
        renderAll();
        setStatusText(`Copied from "${sourceLabel}". Click Save to keep changes.`, false);
      } catch (e) {
        setStatusText("Copy failed: " + e, true);
      }
    });

    // Indicator tab controls
    document.getElementById("osd-position")?.addEventListener("change", (e) => {
      draftGlobal.osd_position = e.target.value;
      markDirty(true, "global");
    });

    document.getElementById("aircraft-debug")?.addEventListener("change", (e) => {
      draftConfig.debug = Boolean(e.target.checked);
      markDirty(true, "aircraft");
    });

    // Save & Discard
    document.getElementById("btn-save")?.addEventListener("click", saveChanges);
    document.getElementById("btn-discard")?.addEventListener("click", discardChanges);

    // About tab external links
    document.getElementById("about-donate-link")?.addEventListener("click", (e) => {
      e.preventDefault();
      openExternalUrl(DONATE_URL);
    });
    document.getElementById("about-qr-button")?.addEventListener("click", () => {
      openExternalUrl(DONATE_URL);
    });

    // Confirm modal handlers
    document.getElementById("confirm-modal-yes")?.addEventListener("click", () => closeConfirmDialog(true));
    document.getElementById("confirm-modal-no")?.addEventListener("click", () => closeConfirmDialog(false));
    document.getElementById("confirm-modal-close")?.addEventListener("click", () => closeConfirmDialog(false));
    document.getElementById("confirm-modal")?.addEventListener("click", (e) => {
      if (e.target.id === "confirm-modal") closeConfirmDialog(false);
    });
    document.addEventListener("keydown", (e) => {
      if (e.key === "Escape" && isConfirmDialogOpen()) {
        closeConfirmDialog(false);
      }
    });

    // Autocomplete popup pointer tracking
    const acPopup = document.getElementById("autocomplete-popup");
    if (acPopup) {
      acPopup.addEventListener("mouseenter", () => { acPointerInPopup = true; });
      acPopup.addEventListener("mouseleave", () => { acPointerInPopup = false; });
    }

    // Request initial state if bridge is already present
    if (hasBridge() && !initialStateLoaded && !initialStateInFlight) {
      initialStateInFlight = true;
      try {
        const data = normalizeBridgeResponse(await window.xplane.getInitialState({}));
        if (data) {
          applyInitialStatePayload(data);
        }
      } catch {
        // will be pushed via ifr1OnEvent("initialState")
      } finally {
        initialStateInFlight = false;
      }
    } else if (!hasBridge()) {
      renderAll();
      setStatusText("Preview mode (no simulator bridge).", false);
    }
  }

  document.addEventListener("DOMContentLoaded", init);
})();
