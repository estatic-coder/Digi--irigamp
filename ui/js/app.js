// VOLTARA Studio Controller (Shape Your Sound. — Hardware & DSP Bridge)

const pedalsMeta = [
    { id: 0,  name: 'Noise Gate',   color: '#27ae60', knobs: [{l:'Thresh',min:-80,max:-10,def:-52}, {l:'Attack',min:0.5,max:20,def:1}, {l:'Hold',min:5,max:100,def:20}, {l:'Rel',min:10,max:300,def:60}] },
    { id: 1,  name: 'Compressor',   color: '#2980b9', knobs: [{l:'Thresh',min:-40,max:0,def:-20}, {l:'Ratio',min:1,max:12,def:3}, {l:'Attack',min:1,max:50,def:10}, {l:'Rel',min:20,max:400,def:100}, {l:'Makeup',min:0,max:12,def:2}] },
    { id: 2,  name: 'Wah / Auto',   color: '#34495e', knobs: [{l:'Pos',min:0,max:10,def:4}, {l:'Sens',min:0,max:10,def:5}, {l:'Q-Res',min:0,max:10,def:5}] },
    { id: 3,  name: 'Tube OD',      color: '#2ecc71', knobs: [{l:'Drive',min:0,max:10,def:3.5}, {l:'Tone',min:0,max:10,def:5.5}, {l:'Level',min:0,max:10,def:5}] },
    { id: 4,  name: 'Distortion',   color: '#e67e22', knobs: [{l:'Gain',min:0,max:10,def:5}, {l:'Filter',min:0,max:10,def:5}, {l:'Level',min:0,max:10,def:5}] },
    { id: 5,  name: 'Fuzz Face',    color: '#8e44ad', knobs: [{l:'Fuzz',min:0,max:10,def:6}, {l:'Bias',min:0,max:10,def:5}, {l:'Level',min:0,max:10,def:5}] },
    { id: 6,  name: '5-Band EQ',    color: '#5c6670', knobs: [{l:'100Hz',min:-12,max:12,def:0}, {l:'250Hz',min:-12,max:12,def:0}, {l:'630Hz',min:-12,max:12,def:0}, {l:'1.6k',min:-12,max:12,def:0}, {l:'4kHz',min:-12,max:12,def:0}] },
    { id: 7,  name: 'Stereo Chorus',color: '#16a085', knobs: [{l:'Rate',min:0.1,max:10,def:1.5}, {l:'Depth',min:0,max:10,def:5}, {l:'Mix',min:0,max:10,def:4.5}] },
    { id: 8,  name: 'Jet Flanger',  color: '#0e6251', knobs: [{l:'Rate',min:0.1,max:10,def:1}, {l:'Depth',min:0,max:10,def:5}, {l:'Fdbk',min:0,max:10,def:4}, {l:'Mix',min:0,max:10,def:4.5}] },
    { id: 9,  name: '4-Stg Phaser', color: '#d35400', knobs: [{l:'Rate',min:0.1,max:10,def:1.2}, {l:'Depth',min:0,max:10,def:6}, {l:'Fdbk',min:0,max:10,def:4}, {l:'Mix',min:0,max:10,def:4.5}] },
    { id: 10, name: 'Analog Delay', color: '#1f618d', knobs: [{l:'Time',min:20,max:1000,def:340}, {l:'Fdbk',min:0,max:10,def:4}, {l:'Tone',min:0,max:10,def:5}, {l:'Mix',min:0,max:10,def:3.5}] },
    { id: 11, name: 'Hall Reverb',  color: '#6c7a89', knobs: [{l:'Size',min:0,max:10,def:4.5}, {l:'Damp',min:0,max:10,def:3}, {l:'Decay',min:0,max:10,def:5}, {l:'Mix',min:0,max:10,def:2.5}] }
];

const ampModelNames = [
    "FENDER TWIN REVERB (CLEAN)",
    "FENDER TWEED 5F6-A (BLUES)",
    "MARSHALL 1959 PLEXI (CRUNCH)",
    "MARSHALL JCM800 (CLASSIC OD)",
    "VOX AC30 TOP BOOST (BRITISH)",
    "SOLDANO SLO-100 (HIGH GAIN)",
    "MESA DUAL RECTIFIER (METAL)"
];

const presetCatalog = [
    "Clean Fender Chime", "Texas Blues Breakup", "1959 British Plexi",
    "JCM800 Roar", "AC30 Chime & Chorus", "Soldano SLO Lead",
    "Modern Metal 5150", "Ambient Dreamscape", "Jazz Hollowbody Clean",
    "Funk Auto-Wah Groove", "Stoner Fuzz Wall", "80s Chorus Lead"
];

let currentOrder = [0,1,2,3,4,5,6,7,8,9,10,11];
let currentAmpSplit = 7;
let currentPedalEnabled = new Array(12).fill(false);
let liveScopeSamples = new Array(64).fill(0);
let isRecording = false;
let isMetronome = false;
let isFeedbackGuard = true;
let tapTimes = [];

document.addEventListener('DOMContentLoaded', () => {
    initTabs();
    initKnobs();
    initAmpModels();
    initPedalboard();
    initSignalChain();
    initCabinetBrowser();
    initPresets();
    initTunerGuide();
    initAudioControls();
    initLooperBackingRecMetro();
    initScopeCanvas();
    initKeyboardShortcuts();

    sendEngineMessage({ action: 'request_init' });
});

function sendEngineMessage(msg) {
    if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.ampBridge) {
        window.webkit.messageHandlers.ampBridge.postMessage(JSON.stringify(msg));
    }
}

function switchTab(tabId) {
    document.querySelectorAll('.tab-btn').forEach(t => t.classList.toggle('active', t.getAttribute('data-tab') === tabId));
    document.querySelectorAll('.tab-pane').forEach(p => p.classList.toggle('active', p.id === tabId));
}

function initTabs() {
    document.querySelectorAll('.tab-btn').forEach(btn => {
        btn.addEventListener('click', () => switchTab(btn.getAttribute('data-tab')));
    });
}

function updateKnobVisual(element, val) {
    const min = parseFloat(element.getAttribute('data-min') || '0.0');
    const max = parseFloat(element.getAttribute('data-max') || '10.0');
    const norm = Math.max(0, Math.min(1, (val - min) / (max - min)));
    element.setAttribute('data-val', val.toString());
    element.style.transform = `rotate(${-135 + norm * 270}deg)`;
}

function setupRotaryKnob(element, onChange) {
    let startY = 0;
    const defVal = parseFloat(element.getAttribute('data-val') || '5.0');
    element.setAttribute('data-def', defVal.toString());
    let startVal = defVal;
    updateKnobVisual(element, startVal);

    element.addEventListener('mousedown', (e) => {
        e.preventDefault();
        startY = e.clientY;
        startVal = parseFloat(element.getAttribute('data-val') || '5.0');
        const min = parseFloat(element.getAttribute('data-min') || '0.0');
        const max = parseFloat(element.getAttribute('data-max') || '10.0');
        element.classList.add('dragging');

        function onMouseMove(moveEvent) {
            const deltaY = startY - moveEvent.clientY;
            let newVal = Math.max(min, Math.min(max, startVal + (deltaY / 120.0) * (max - min)));
            updateKnobVisual(element, newVal);
            if (onChange) onChange(newVal);
        }
        function onMouseUp() {
            element.classList.remove('dragging');
            window.removeEventListener('mousemove', onMouseMove);
            window.removeEventListener('mouseup', onMouseUp);
        }
        window.addEventListener('mousemove', onMouseMove);
        window.addEventListener('mouseup', onMouseUp);
    });

    // Smooth mouse-wheel fine tuning
    element.addEventListener('wheel', (e) => {
        e.preventDefault();
        const cur = parseFloat(element.getAttribute('data-val') || '5.0');
        const min = parseFloat(element.getAttribute('data-min') || '0.0');
        const max = parseFloat(element.getAttribute('data-max') || '10.0');
        const step = (max - min) / 40.0;
        const next = Math.max(min, Math.min(max, cur + (e.deltaY < 0 ? step : -step)));
        updateKnobVisual(element, next);
        if (onChange) onChange(next);
    }, { passive: false });

    // Double-click to reset to default
    element.addEventListener('dblclick', () => {
        const d = parseFloat(element.getAttribute('data-def') || '5.0');
        updateKnobVisual(element, d);
        if (onChange) onChange(d);
    });
}

function initKnobs() {
    document.querySelectorAll('.knob').forEach(knob => {
        setupRotaryKnob(knob, (val) => {
            const param = knob.getAttribute('data-param');
            const valSpan = document.getElementById(`val-${param}`);
            if (valSpan) valSpan.innerText = val.toFixed(1);
            sendEngineMessage({ action: 'set_amp_param', param: param, value: val });
        });
    });
}

function applyAmpSkin(modelId) {
    const chassis = document.getElementById('amp-chassis');
    const title = document.getElementById('amp-badge-title');
    if (chassis) chassis.className = `amp-head-chassis skin-${modelId}`;
    if (title && ampModelNames[modelId]) title.innerText = ampModelNames[modelId];
}

function initAmpModels() {
    const btns = document.querySelectorAll('.model-btn');
    btns.forEach(btn => {
        btn.addEventListener('click', () => {
            btns.forEach(b => b.classList.remove('active'));
            btn.classList.add('active');
            const modelId = parseInt(btn.getAttribute('data-model'), 10);
            applyAmpSkin(modelId);
            sendEngineMessage({ action: 'set_amp_model', model: modelId });
        });
    });

    const tubeSel = document.getElementById('power-tube-select');
    if (tubeSel) {
        tubeSel.addEventListener('change', () => {
            sendEngineMessage({ action: 'set_power_tube', tube: parseInt(tubeSel.value, 10) });
        });
    }

    const ampChk = document.getElementById('amp-enable-check');
    const jewel = document.getElementById('amp-power-jewel');
    function syncBypass(en) {
        if (ampChk) ampChk.checked = en;
        if (jewel) jewel.classList.toggle('active', en);
        sendEngineMessage({ action: 'set_amp_bypass', enabled: en });
    }
    if (ampChk) ampChk.addEventListener('change', () => syncBypass(ampChk.checked));
    if (jewel) jewel.addEventListener('click', () => syncBypass(!(ampChk ? ampChk.checked : true)));

    const cabDeck = document.getElementById('amp-cab-deck-click');
    if (cabDeck) cabDeck.addEventListener('click', () => switchTab('tab-cab'));
    const btnPedals = document.getElementById('btn-open-pedals');
    if (btnPedals) btnPedals.addEventListener('click', () => switchTab('tab-pedals'));
    const btnCab = document.getElementById('btn-stage-open-cab');
    if (btnCab) btnCab.addEventListener('click', () => switchTab('tab-cab'));
    const btnAud = document.getElementById('btn-stage-open-audio');
    if (btnAud) btnAud.addEventListener('click', () => switchTab('tab-audio'));
}

function initPedalboard() {
    const gridPre = document.getElementById('pedal-grid-pre');
    const gridPost = document.getElementById('pedal-grid-post');
    if (!gridPre || !gridPost) return;
    gridPre.innerHTML = '';
    gridPost.innerHTML = '';

    pedalsMeta.forEach(p => {
        const box = document.createElement('div');
        box.className = 'stompbox';
        box.style.background = p.color;
        box.id = `pedal-${p.id}`;

        let knobsHtml = '';
        p.knobs.forEach((k, idx) => {
            knobsHtml += `
                <div style="display:flex; flex-direction:column; align-items:center;">
                    <div class="mini-knob" id="pknob-${p.id}-${idx}" data-pedal="${p.id}" data-param="${idx}" data-min="${k.min}" data-max="${k.max}" data-val="${k.def}">
                        <div class="knob-pointer"></div>
                    </div>
                    <span style="font-size:0.65rem; color:#fff; font-weight:bold; margin-top:3px;">${k.l}</span>
                    <span class="mini-knob-val" id="pval-${p.id}-${idx}">${k.def.toFixed(k.max >= 50 ? 0 : 1)}</span>
                </div>
            `;
        });

        box.innerHTML = `
            <div class="stomp-led" id="led-pedal-${p.id}"></div>
            <div class="stomp-title">${p.name}</div>
            <div class="stomp-knobs">${knobsHtml}</div>
            <button class="stomp-switch-btn" data-pedal="${p.id}"></button>
        `;
        if (p.id <= 6) gridPre.appendChild(box);
        else gridPost.appendChild(box);

        box.querySelectorAll('.mini-knob').forEach((mk, idx) => {
            const kMeta = p.knobs[idx];
            setupRotaryKnob(mk, (val) => {
                const vEl = document.getElementById(`pval-${p.id}-${idx}`);
                if (vEl) vEl.innerText = val.toFixed(kMeta.max >= 50 ? 0 : 1);
                sendEngineMessage({ action: 'set_pedal_param', pedal: p.id, param: idx, value: val });
            });
        });

        box.querySelector('.stomp-switch-btn').addEventListener('click', () => {
            box.classList.toggle('active');
            const isActive = box.classList.contains('active');
            currentPedalEnabled[p.id] = isActive;
            sendEngineMessage({ action: 'toggle_pedal', pedal: p.id, enabled: isActive });
            renderSignalChain();
        });
    });

    const tapBtn = document.getElementById('btn-tap-tempo');
    if (tapBtn) {
        tapBtn.addEventListener('click', () => {
            const now = performance.now();
            if (tapTimes.length > 0 && now - tapTimes[tapTimes.length - 1] > 2000) tapTimes = [];
            tapTimes.push(now);
            if (tapTimes.length > 4) tapTimes.shift();
            if (tapTimes.length >= 2) {
                let sum = 0;
                for (let i = 1; i < tapTimes.length; i++) sum += tapTimes[i] - tapTimes[i - 1];
                let avgMs = Math.max(80, Math.min(1000, sum / (tapTimes.length - 1)));
                let bpm = Math.round(60000 / avgMs);
                if (bpm < 40) bpm = 40; else if (bpm > 240) bpm = 240;

                // Update Delay pedal Time knob
                const mk = document.getElementById('pknob-10-0');
                const mv = document.getElementById('pval-10-0');
                if (mk) updateKnobVisual(mk, avgMs);
                if (mv) mv.innerText = Math.round(avgMs).toString();
                sendEngineMessage({ action: 'set_pedal_param', pedal: 10, param: 0, value: avgMs });

                // Update Metronome BPM slider
                const bpmSl = document.getElementById('bpm-slider');
                if (bpmSl) {
                    bpmSl.value = bpm.toString();
                    document.getElementById('bpm-val').innerText = bpm.toString();
                    sendEngineMessage({ action: 'set_metronome', enabled: isMetronome, bpm: bpm, beats: parseInt(document.getElementById('metro-beats').value, 10) });
                }
                tapBtn.innerText = `⏱️ TAP: ${bpm} BPM (${Math.round(avgMs)}ms)`;
            }
        });
    }
}

function initSignalChain() {
    const splitSlider = document.getElementById('amp-split-slider');
    if (splitSlider) {
        splitSlider.addEventListener('input', () => {
            currentAmpSplit = parseInt(splitSlider.value, 10);
            document.getElementById('amp-split-val').innerText = `${currentAmpSplit} Pre / ${12 - currentAmpSplit} Post`;
            sendOrderToEngine();
            renderSignalChain();
        });
    }
    renderSignalChain();
}

function sendOrderToEngine() {
    sendEngineMessage({ action: 'set_effect_order', order: currentOrder, amp_pos: currentAmpSplit });
}

window.moveChainEffect = function(idx, dir) {
    const newIdx = idx + dir;
    if (newIdx < 0 || newIdx >= currentOrder.length) return;
    const tmp = currentOrder[idx];
    currentOrder[idx] = currentOrder[newIdx];
    currentOrder[newIdx] = tmp;
    sendOrderToEngine();
    renderSignalChain();
};

function renderQuickStomps() {
    const qGrid = document.getElementById('amp-quick-stomps');
    if (!qGrid) return;
    const featured = [0, 1, 3, 4, 6, 7, 10, 11];
    qGrid.innerHTML = featured.map(pid => {
        const meta = pedalsMeta[pid];
        const on = currentPedalEnabled[pid];
        return `<button class="quick-stomp-btn ${on ? 'active' : ''}" onclick="toggleChainPedal(${pid})">
            <span class="q-led"></span>
            <span>${meta.name}</span>
        </button>`;
    }).join('');
}

function renderSignalChain() {
    renderQuickStomps();
    const container = document.getElementById('signal-chain-flow');
    if (!container) return;

    let html = `<div class="chain-node amp-node" style="border-color:#2ecc71; background:#143622;"><span>1. iRig Jack In</span><small style="color:#9ef2bf;">48kHz F32</small></div>`;
    for (let i = 0; i < currentOrder.length; i++) {
        if (i === currentAmpSplit) {
            html += ` ➔ <div class="chain-node amp-node"><span>⚡ AMP + DUAL-MIC CAB</span><small style="color:#ffd88c;">Tube + FIR</small></div>`;
        }
        const pid = currentOrder[i];
        const meta = pedalsMeta[pid];
        const enabled = currentPedalEnabled[pid];
        html += ` ➔ <div class="chain-node ${enabled ? '' : 'bypassed'}">
            <span style="font-size:0.78rem; font-weight:700; cursor:pointer;" onclick="toggleChainPedal(${pid})">${meta.name}</span>
            <small style="font-size:0.68rem; color:${enabled ? '#2ecc71' : '#888'};">${enabled ? 'ACTIVE' : 'BYPASS'}</small>
            <div class="chain-node-btns">
                <button onclick="moveChainEffect(${i}, -1)">◀</button>
                <button onclick="moveChainEffect(${i}, 1)">▶</button>
            </div>
        </div>`;
    }
    if (currentAmpSplit >= currentOrder.length) {
        html += ` ➔ <div class="chain-node amp-node"><span>⚡ AMP + DUAL-MIC CAB</span><small style="color:#ffd88c;">Tube + FIR</small></div>`;
    }
    html += ` ➔ <div class="chain-node amp-node" style="border-color:#3498db; background:#152c3f;"><span>Looper + Out</span><small style="color:#9ad2ff;">Stereo Out</small></div>`;
    container.innerHTML = html;
}

window.toggleChainPedal = function(pid) {
    currentPedalEnabled[pid] = !currentPedalEnabled[pid];
    const box = document.getElementById(`pedal-${pid}`);
    if (box) box.classList.toggle('active', currentPedalEnabled[pid]);
    sendEngineMessage({ action: 'toggle_pedal', pedal: pid, enabled: currentPedalEnabled[pid] });
    renderSignalChain();
};

function updateCabVisual(irIndex, m1t, m1a, m1d, m2t, m2a, m2d) {
    const cones = document.getElementById('cab-cones');
    const stCones = document.getElementById('amp-stage-cones');
    let count = 4, cls = 'cone-grid grid-4', stCls = 'stage-cones grid-4';
    if (irIndex === 3) { count = 1; cls = 'cone-grid'; stCls = 'stage-cones'; }
    else if (irIndex === 2) { count = 2; cls = 'cone-grid grid-2'; stCls = 'stage-cones grid-2'; }
    if (cones) {
        cones.className = cls;
        cones.innerHTML = Array(count).fill('<div class="speaker-cone"></div>').join('');
    }
    if (stCones) {
        stCones.className = stCls;
        stCones.innerHTML = Array(count).fill('<div class="speaker-cone stage-cone"></div>').join('');
    }
    const names = ['SM57', 'R121', 'U87', 'MD421'];
    const stBadge = document.getElementById('amp-stage-mic-badge');
    if (stBadge) stBadge.innerText = `DUAL MIC: ${names[m1t] || 'SM57'} + ${names[m2t] || 'R121'}`;
    const m1 = document.getElementById('mic1-capsule-visual');
    const m2 = document.getElementById('mic2-capsule-visual');
    const l1 = document.getElementById('mic1-capsule-label');
    const l2 = document.getElementById('mic2-capsule-label');
    if (l1) l1.innerText = `M1: ${names[m1t] || 'SM57'}`;
    if (l2) l2.innerText = `M2: ${names[m2t] || 'R121'}`;
    if (m1) {
        m1.style.left = `${44 - m1a * 24}%`;
        m1.style.top = '42%';
        m1.style.transform = `translate(-50%, -50%) scale(${(1.12 - m1d * 0.35).toFixed(2)})`;
    }
    if (m2) {
        m2.style.left = `${56 + m2a * 24}%`;
        m2.style.top = '62%';
        m2.style.transform = `translate(-50%, -50%) scale(${(1.12 - m2d * 0.35).toFixed(2)})`;
    }
}

function sendDualMics() {
    const m1t = parseInt(document.getElementById('cab-m1-type').value, 10);
    const m1a = parseFloat(document.getElementById('cab-m1-axis').value);
    const m1d = parseFloat(document.getElementById('cab-m1-dist').value);
    const m1l = parseFloat(document.getElementById('cab-m1-lvl').value);
    const m1p = parseFloat(document.getElementById('cab-m1-pan').value);

    const m2t = parseInt(document.getElementById('cab-m2-type').value, 10);
    const m2a = parseFloat(document.getElementById('cab-m2-axis').value);
    const m2d = parseFloat(document.getElementById('cab-m2-dist').value);
    const m2l = parseFloat(document.getElementById('cab-m2-lvl').value);
    const m2p = parseFloat(document.getElementById('cab-m2-pan').value);
    const room = parseFloat(document.getElementById('cab-room-mix').value);

    document.getElementById('m1-axis-v').innerText = `${Math.round(m1a * 100)}%`;
    document.getElementById('m1-dist-v').innerText = `${Math.round(m1d * 100)}%`;
    document.getElementById('m1-lvl-v').innerText = `${Math.round(m1l * 100)}%`;
    document.getElementById('m1-pan-v').innerText = m1p.toFixed(2);
    document.getElementById('m2-axis-v').innerText = `${Math.round(m2a * 100)}%`;
    document.getElementById('m2-dist-v').innerText = `${Math.round(m2d * 100)}%`;
    document.getElementById('m2-lvl-v').innerText = `${Math.round(m2l * 100)}%`;
    document.getElementById('m2-pan-v').innerText = m2p.toFixed(2);
    document.getElementById('cab-room-val').innerText = `${Math.round(room * 100)}%`;

    const activeItem = document.querySelector('.cab-item.active');
    const irIdx = activeItem ? parseInt(activeItem.getAttribute('data-ir'), 10) : 3;
    updateCabVisual(irIdx, m1t, m1a, m1d, m2t, m2a, m2d);
    sendEngineMessage({
        action: 'set_dual_mics',
        m1_type: m1t, m1_axis: m1a, m1_dist: m1d, m1_lvl: m1l, m1_pan: m1p,
        m2_type: m2t, m2_axis: m2a, m2_dist: m2d, m2_lvl: m2l, m2_pan: m2p,
        room_mix: room
    });
}

function initCabinetBrowser() {
    const items = document.querySelectorAll('.cab-item');
    items.forEach(item => {
        item.addEventListener('click', () => {
            items.forEach(i => i.classList.remove('active'));
            item.classList.add('active');
            const irId = parseInt(item.getAttribute('data-ir'), 10);
            sendEngineMessage({ action: 'set_cab_ir', ir_index: irId });
            document.getElementById('loaded-ir-name').innerText = `Active IR: ${item.innerText}`;
            const stCab = document.getElementById('amp-stage-cab-name');
            if (stCab) stCab.innerText = `CABINET: ${item.innerText}`;
            sendDualMics();
        });
    });

    const bypass = document.getElementById('cab-bypass-check');
    if (bypass) {
        bypass.addEventListener('change', () => sendEngineMessage({ action: 'set_cab_bypass', bypass: bypass.checked }));
    }

    ['cab-m1-type','cab-m1-axis','cab-m1-dist','cab-m1-lvl','cab-m1-pan',
     'cab-m2-type','cab-m2-axis','cab-m2-dist','cab-m2-lvl','cab-m2-pan','cab-room-mix'].forEach(id => {
        const el = document.getElementById(id);
        if (el) el.addEventListener('input', sendDualMics);
    });

    const importBtn = document.getElementById('btn-import-ir');
    if (importBtn) importBtn.addEventListener('click', () => sendEngineMessage({ action: 'browse_custom_ir' }));
}

function initPresets() {
    const dropdown = document.getElementById('preset-dropdown');
    if (dropdown) dropdown.addEventListener('change', () => selectPreset(parseInt(dropdown.value, 10)));

    const saveBtn = document.getElementById('btn-save-preset');
    if (saveBtn) {
        saveBtn.addEventListener('click', () => {
            sendEngineMessage({ action: 'save_preset' });
            saveBtn.innerText = '✅ Saved!';
            setTimeout(() => { saveBtn.innerText = '💾 Save to Current Slot'; }, 1400);
        });
    }
    const expBtn = document.getElementById('btn-export-rig');
    if (expBtn) expBtn.addEventListener('click', () => sendEngineMessage({ action: 'export_rig' }));
    const impBtn = document.getElementById('btn-import-rig');
    if (impBtn) impBtn.addEventListener('click', () => sendEngineMessage({ action: 'import_rig' }));

    const grid = document.getElementById('preset-full-grid');
    if (!grid) return;
    grid.innerHTML = presetCatalog.map((name, idx) => `
        <div class="preset-card" id="preset-card-${idx}" onclick="selectPreset(${idx})">
            <h3 style="color:#ebb75a; font-size:0.95rem; margin-bottom:4px;">${idx + 1}. ${name}</h3>
            <p style="font-size:0.75rem; color:#8892a4;">Click to Load Rig</p>
        </div>
    `).join('');
}

window.selectPreset = function(idx) {
    const dropdown = document.getElementById('preset-dropdown');
    if (dropdown) dropdown.value = idx.toString();
    sendEngineMessage({ action: 'select_preset', index: idx });
};

function initTunerGuide() {
    const sel = document.getElementById('tuner-mode-sel');
    const guide = document.getElementById('tuner-string-guide');
    function renderGuide() {
        if (!sel || !guide) return;
        const notes = sel.value.split(' ');
        guide.innerHTML = notes.map(n => `<div class="tuner-str-chip" data-note="${n}">${n}</div>`).join('');
    }
    if (sel) sel.addEventListener('change', renderGuide);
    renderGuide();
}

function initAudioControls() {
    const profSel = document.getElementById('audio-latency-profile');
    const bufSel = document.getElementById('audio-buffer-size');
    if (profSel && bufSel) {
        profSel.addEventListener('change', () => {
            const p = parseInt(profSel.value, 10);
            if (p === 0) bufSel.value = '512';
            else if (p === 1) bufSel.value = '256';
            else if (p === 2) bufSel.value = '128';
            else if (p === 3) bufSel.value = '64';
        });
        bufSel.addEventListener('change', () => {
            if (bufSel.value === '512') profSel.value = '0';
            else if (bufSel.value === '256') profSel.value = '1';
            else if (bufSel.value === '128') profSel.value = '2';
            else if (bufSel.value === '64') profSel.value = '3';
            else profSel.value = '4';
        });
    }

    function applyAudioSettingsNow() {
        sendEngineMessage({
            action: 'set_audio_config',
            backend: parseInt(document.getElementById('audio-backend-type').value, 10),
            latency_profile: profSel ? parseInt(profSel.value, 10) : 2,
            input_device: document.getElementById('audio-in-dev').value,
            output_device: document.getElementById('audio-out-dev').value,
            output_port: parseInt(document.getElementById('audio-out-port')?.value ?? '0', 10),
            buffer_size: parseInt(document.getElementById('audio-buffer-size').value, 10),
            sample_rate: parseInt(document.getElementById('audio-sample-rate').value, 10),
            auto_detect: document.getElementById('chk-auto-detect-jack')?.checked ?? true
        });
    }

    const applyBtn = document.getElementById('btn-apply-audio');
    if (applyBtn) {
        applyBtn.addEventListener('click', applyAudioSettingsNow);
    }

    const outPortSel = document.getElementById('audio-out-port');
    if (outPortSel) {
        outPortSel.addEventListener('change', applyAudioSettingsNow);
    }

    const headsetBtn = document.getElementById('btn-select-headset-jack');
    if (headsetBtn) {
        headsetBtn.addEventListener('click', () => sendEngineMessage({ action: 'select_headset_jack' }));
    }

    const audioRefBtn = document.getElementById('btn-audio-refresh');
    if (audioRefBtn) {
        audioRefBtn.addEventListener('click', () => sendEngineMessage({ action: 'refresh_devices' }));
    }

    const inGain = document.getElementById('input-gain-slider');
    if (inGain) inGain.addEventListener('input', () => {
        const val = parseFloat(inGain.value);
        document.getElementById('input-gain-val').innerText = `${val.toFixed(1)} dB`;
        sendEngineMessage({ action: 'set_input_gain', value: val });
    });

    const masterVol = document.getElementById('master-vol-slider');
    if (masterVol) masterVol.addEventListener('input', () => {
        const val = parseFloat(masterVol.value);
        document.getElementById('master-vol-val').innerText = `${val.toFixed(1)} dB`;
        sendEngineMessage({ action: 'set_master_vol', value: val });
    });

    const h50 = document.getElementById('chk-hum-50');
    const h60 = document.getElementById('chk-hum-60');
    function syncHum() {
        sendEngineMessage({
            action: 'set_hum_reduction',
            hz50: h50 ? h50.checked : false,
            hz60: h60 ? h60.checked : false
        });
    }
    if (h50) h50.addEventListener('change', syncHum);
    if (h60) h60.addEventListener('change', syncHum);

    const dirMon = document.getElementById('chk-direct-mon');
    if (dirMon) {
        dirMon.addEventListener('change', () => {
            sendEngineMessage({ action: 'set_direct_monitor', enabled: dirMon.checked, gain: 0.45 });
        });
    }

    // 2-Stage Input Calibration Wizard
    let calTimer = null;
    const calInputBtn = document.getElementById('btn-calibrate-input');
    const calPanel = document.getElementById('cal-wizard-panel');
    const calMsg = document.getElementById('cal-wizard-msg');
    const calFill = document.getElementById('cal-progress-fill');
    const calRes = document.getElementById('cal-wizard-results');
    const calCancel = document.getElementById('btn-cal-cancel');

    function stopCalWizard() {
        if (calTimer) { clearInterval(calTimer); calTimer = null; }
        sendEngineMessage({ action: 'cancel_calibration' });
    }
    if (calCancel) {
        calCancel.addEventListener('click', () => {
            stopCalWizard();
            if (calPanel) calPanel.style.display = 'none';
        });
    }
    if (calInputBtn) {
        calInputBtn.addEventListener('click', () => {
            stopCalWizard();
            if (calPanel) calPanel.style.display = 'block';
            if (calRes) calRes.innerText = '';
            if (calFill) calFill.style.width = '5%';
            if (calMsg) calMsg.innerText = 'Step 1/2 (2s): Keep guitar strings SILENT to measure noise floor & DC offset...';
            sendEngineMessage({ action: 'start_cal_noise' });

            let ticks = 0;
            calTimer = setInterval(() => {
                ticks++;
                if (ticks < 20) {
                    if (calFill) calFill.style.width = `${(ticks / 60) * 100}%`;
                } else if (ticks === 20) {
                    if (calMsg) calMsg.innerText = 'Step 2/2 (4s): Play INDIVIDUAL guitar notes clearly now (single notes & normal strumming)...';
                    sendEngineMessage({ action: 'start_cal_play' });
                } else if (ticks < 60) {
                    if (calFill) calFill.style.width = `${(ticks / 60) * 100}%`;
                } else {
                    clearInterval(calTimer);
                    calTimer = null;
                    if (calFill) calFill.style.width = '100%';
                    if (calMsg) calMsg.innerText = 'Computing optimal capture gain...';
                    sendEngineMessage({ action: 'finish_calibration' });
                }
            }, 100);
        });
    }

    const testInBtn = document.getElementById('btn-test-input');
    if (testInBtn) {
        testInBtn.addEventListener('click', () => {
            const ban = document.getElementById('test-input-banner');
            if (ban) ban.innerText = 'Recording 2.0s clean DI from iRig input (output temporarily muted to prevent feedback)...';
            sendEngineMessage({ action: 'test_input' });
        });
    }

    const testOutBtn = document.getElementById('btn-test-output');
    if (testOutBtn) {
        testOutBtn.addEventListener('click', () => {
            const ban = document.getElementById('test-input-banner');
            if (ban) ban.innerText = 'Checking PipeWire/ALSA unmute & playing 1.5s stereo test chime...';
            sendEngineMessage({ action: 'test_output' });
        });
    }

    const lbBtn = document.getElementById('btn-loopback-lat');
    if (lbBtn) {
        lbBtn.addEventListener('click', () => {
            const ban = document.getElementById('test-input-banner');
            if (ban) ban.innerText = 'Measuring end-to-end loopback latency (listening 450 ms for return impulse)...';
            sendEngineMessage({ action: 'test_loopback_latency' });
        });
    }

    const calBtn = document.getElementById('btn-calibrate-gate');
    if (calBtn) calBtn.addEventListener('click', () => sendEngineMessage({ action: 'calibrate_noise_gate' }));

    const refBtn = document.getElementById('btn-refresh-hw');
    if (refBtn) refBtn.addEventListener('click', () => sendEngineMessage({ action: 'refresh_devices' }));

    const fbBtn = document.getElementById('btn-fb-guard');
    if (fbBtn) {
        fbBtn.addEventListener('click', () => {
            isFeedbackGuard = !isFeedbackGuard;
            fbBtn.classList.toggle('active-guard', isFeedbackGuard);
            fbBtn.innerText = isFeedbackGuard ? '🛡️ iRig Anti-Feedback: ON' : '⚠️ iRig Anti-Feedback: OFF';
            sendEngineMessage({ action: 'set_feedback_guard', enabled: isFeedbackGuard });
        });
    }
}

function initLooperBackingRecMetro() {
    // Looper
    const lpMain = document.getElementById('looper-main-btn');
    const lpFooter = document.getElementById('footer-loop-btn');
    const lpStop = document.getElementById('looper-stop-btn');
    const lpUndo = document.getElementById('looper-undo-btn');
    const lpClear = document.getElementById('looper-clear-btn');
    const lpLvl = document.getElementById('looper-lvl-slider');

    if (lpMain) lpMain.addEventListener('click', () => sendEngineMessage({ action: 'looper_action', cmd: 'rec_play' }));
    if (lpFooter) lpFooter.addEventListener('click', () => sendEngineMessage({ action: 'looper_action', cmd: 'rec_play' }));
    if (lpStop) lpStop.addEventListener('click', () => sendEngineMessage({ action: 'looper_action', cmd: 'stop' }));
    if (lpUndo) lpUndo.addEventListener('click', () => sendEngineMessage({ action: 'looper_action', cmd: 'undo' }));
    if (lpClear) lpClear.addEventListener('click', () => sendEngineMessage({ action: 'looper_action', cmd: 'clear' }));
    if (lpLvl) lpLvl.addEventListener('input', () => {
        const v = parseFloat(lpLvl.value);
        document.getElementById('looper-lvl-val').innerText = `${Math.round(v * 100)}%`;
        sendEngineMessage({ action: 'looper_action', cmd: 'level', value: v });
    });

    // Backing Track SpeedTrainer
    const bkLoad = document.getElementById('backing-load-btn');
    const bkPlay = document.getElementById('backing-play-btn');
    const bkRestart = document.getElementById('backing-restart-btn');
    const bkSeek = document.getElementById('backing-seek-slider');
    const bkSpeed = document.getElementById('backing-speed-slider');
    const bkGain = document.getElementById('backing-gain-slider');
    const bkLoop = document.getElementById('backing-loop-chk');

    function syncBackingParams() {
        const sp = parseFloat(bkSpeed.value);
        const gn = parseFloat(bkGain.value);
        document.getElementById('backing-speed-val').innerText = `${sp.toFixed(2)}x`;
        document.getElementById('backing-gain-val').innerText = `${Math.round(gn * 100)}%`;
        sendEngineMessage({ action: 'backing_action', cmd: 'params', gain: gn, speed: sp, loop: bkLoop.checked });
    }
    if (bkLoad) bkLoad.addEventListener('click', () => sendEngineMessage({ action: 'backing_action', cmd: 'load' }));
    if (bkPlay) bkPlay.addEventListener('click', () => sendEngineMessage({ action: 'backing_action', cmd: 'play_pause' }));
    if (bkRestart) bkRestart.addEventListener('click', () => sendEngineMessage({ action: 'backing_action', cmd: 'restart' }));
    if (bkSeek) bkSeek.addEventListener('change', () => sendEngineMessage({ action: 'backing_action', cmd: 'seek', value: parseFloat(bkSeek.value) }));
    if (bkSpeed) bkSpeed.addEventListener('input', syncBackingParams);
    if (bkGain) bkGain.addEventListener('input', syncBackingParams);
    if (bkLoop) bkLoop.addEventListener('change', syncBackingParams);

    // Recorder
    const recBtn = document.getElementById('rec-btn');
    const footerRecBtn = document.getElementById('footer-rec-btn');
    const dryChk = document.getElementById('rec-dry-di-chk');
    function toggleRec() {
        isRecording = !isRecording;
        const dry = dryChk ? dryChk.checked : false;
        sendEngineMessage({ action: 'toggle_recording', enable: isRecording, dry_di: dry });
        if (recBtn) {
            recBtn.classList.toggle('recording', isRecording);
            recBtn.innerText = isRecording ? '⏹️ Stop Recording' : '⏺️ Start Recording';
        }
        if (footerRecBtn) footerRecBtn.innerText = isRecording ? '⏹️ Stop WAV' : '⏺️ Rec WAV';
        document.getElementById('rec-path').innerText = dry ? '/tmp/guitar_dry_di.wav' : '/tmp/guitar_amp_recording.wav';
        document.getElementById('rec-status').innerText = isRecording ? 'RECORDING...' : 'IDLE';
    }
    if (recBtn) recBtn.addEventListener('click', toggleRec);
    if (footerRecBtn) footerRecBtn.addEventListener('click', toggleRec);

    // Metronome
    const metroBtn = document.getElementById('metro-btn');
    const footerMetroBtn = document.getElementById('footer-metro-btn');
    const bpmSlider = document.getElementById('bpm-slider');
    const beatsSel = document.getElementById('metro-beats');

    function syncMetro() {
        const bpm = parseInt(bpmSlider.value, 10);
        const beats = parseInt(beatsSel.value, 10);
        document.getElementById('bpm-val').innerText = bpm.toString();
        if (footerMetroBtn) footerMetroBtn.innerText = isMetronome ? `⏹️ Metro (${bpm})` : `▶️ Metro (${bpm})`;
        sendEngineMessage({ action: 'set_metronome', enabled: isMetronome, bpm: bpm, beats: beats });
    }
    function toggleMetro() {
        isMetronome = !isMetronome;
        if (metroBtn) metroBtn.innerText = isMetronome ? '⏹️ Stop Metronome' : '▶️ Start Metronome';
        syncMetro();
    }
    if (metroBtn) metroBtn.addEventListener('click', toggleMetro);
    if (footerMetroBtn) footerMetroBtn.addEventListener('click', toggleMetro);
    if (bpmSlider) bpmSlider.addEventListener('input', syncMetro);
    if (beatsSel) beatsSel.addEventListener('change', syncMetro);
}

function initKeyboardShortcuts() {
    window.addEventListener('keydown', (e) => {
        if (e.target.tagName === 'INPUT' || e.target.tagName === 'SELECT') return;
        if (e.key >= '1' && e.key <= '9') {
            selectPreset(parseInt(e.key, 10) - 1);
        } else if (e.code === 'Space') {
            e.preventDefault();
            sendEngineMessage({ action: 'looper_action', cmd: 'rec_play' });
        } else if (e.key === 't' || e.key === 'T') {
            switchTab('tab-tuner');
        }
    });
}

function initScopeCanvas() {
    const canvas = document.getElementById('scope-canvas');
    if (!canvas) return;
    const ctx = canvas.getContext('2d');

    function draw() {
        ctx.fillStyle = '#08090c';
        ctx.fillRect(0, 0, canvas.width, canvas.height);

        ctx.strokeStyle = '#1b2029';
        ctx.lineWidth = 1;
        for (let x = 0; x < canvas.width; x += 45) {
            ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, canvas.height); ctx.stroke();
        }
        ctx.beginPath(); ctx.moveTo(0, canvas.height / 2); ctx.lineTo(canvas.width, canvas.height / 2); ctx.stroke();

        const n = liveScopeSamples.length;
        // Subtle ambient amber afterglow echo
        ctx.strokeStyle = 'rgba(255, 119, 0, 0.25)';
        ctx.lineWidth = 4;
        ctx.beginPath();
        for (let i = 0; i < n; i++) {
            const x = (i / (n - 1)) * canvas.width;
            const s = Math.max(-1, Math.min(1, liveScopeSamples[i]));
            const y = canvas.height / 2 - s * (canvas.height * 0.44);
            if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
        }
        ctx.stroke();

        ctx.shadowColor = 'rgba(255, 152, 26, 0.85)';
        ctx.shadowBlur = 10;
        ctx.strokeStyle = '#ff981a';
        ctx.lineWidth = 2;
        ctx.beginPath();
        for (let i = 0; i < n; i++) {
            const x = (i / (n - 1)) * canvas.width;
            const s = Math.max(-1, Math.min(1, liveScopeSamples[i]));
            const y = canvas.height / 2 - s * (canvas.height * 0.44);
            if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
        }
        ctx.stroke();
        ctx.shadowBlur = 0;
        requestAnimationFrame(draw);
    }
    requestAnimationFrame(draw);
}

window.syncDevices = function(endpoints, curBackend, curLatProfile, curIn, resolvedIn, activePort,
                              curOut, curRate, curBuf, inCh, theoLatMs, measLatMs, autoDetect, jackAvail,
                              outPortMode, playStatus) {
    const inSel = document.getElementById('audio-in-dev');
    const outSel = document.getElementById('audio-out-dev');
    if (inSel && outSel) {
        inSel.innerHTML = '';
        outSel.innerHTML = '';
        endpoints.forEach(ep => {
            const opt = document.createElement('option');
            opt.value = ep.id;
            opt.innerText = ep.name;
            if (ep.is_input) inSel.appendChild(opt);
            else outSel.appendChild(opt);
        });
        inSel.value = curIn;
        outSel.value = curOut;
    }
    const backSel = document.getElementById('audio-backend-type');
    const profSel = document.getElementById('audio-latency-profile');
    const outPortSel = document.getElementById('audio-out-port');
    const rateSel = document.getElementById('audio-sample-rate');
    const bufSel = document.getElementById('audio-buffer-size');
    const autoChk = document.getElementById('chk-auto-detect-jack');
    const jackBtn = document.getElementById('btn-select-headset-jack');

    if (backSel) backSel.value = curBackend.toString();
    if (profSel && typeof curLatProfile === 'number') profSel.value = curLatProfile.toString();
    if (outPortSel && typeof outPortMode === 'number') outPortSel.value = outPortMode.toString();
    if (rateSel) rateSel.value = curRate.toString();
    if (bufSel) bufSel.value = curBuf.toString();
    if (autoChk && typeof autoDetect === 'boolean') autoChk.checked = autoDetect;
    if (jackBtn) {
        jackBtn.disabled = !jackAvail;
        jackBtn.style.opacity = jackAvail ? '1' : '0.45';
        jackBtn.title = jackAvail ? 'Switch capture directly to built-in 3.5 mm headset microphone port'
                                  : '3.5 mm headset jack not currently exposed by OS / codec offline';
    }

    const stCapDev = document.getElementById('st-cap-dev');
    const stCapPort = document.getElementById('st-cap-port');
    const stPlayRoute = document.getElementById('st-play-route');
    const stFmt = document.getElementById('st-fmt');
    if (stCapDev) stCapDev.innerText = (resolvedIn && resolvedIn.length > 0) ? resolvedIn : curIn;
    if (stCapPort) stCapPort.innerText = (activePort && activePort.length > 0) ? activePort : 'Default';
    if (stPlayRoute) {
        stPlayRoute.innerText = (playStatus && playStatus.length > 0) ? playStatus : curOut;
        stPlayRoute.style.color = (playStatus && (playStatus.includes('MUTED') || playStatus.includes('UNLINKED')))
                                  ? '#ff6b57' : '#a7f2ae';
    }
    if (stFmt) stFmt.innerText = `${(curRate / 1000).toFixed(1)} kHz / ${inCh || 2}ch → Mono (${curBuf}f)`;

    const hwText = document.getElementById('hw-status-text');
    if (hwText) {
        const latTag = (typeof measLatMs === 'number' && measLatMs > 0)
                       ? `${measLatMs.toFixed(1)}ms meas`
                       : `${theoLatMs.toFixed(1)}ms buf`;
        hwText.innerText = `${curBackend === 0 ? 'PipeWire' : 'ALSA'} | ${(curRate/1000).toFixed(1)}kHz / ${curBuf}f (${latTag})`;
    }
};

window.syncPresetState = function(p) {
    const dd = document.getElementById('preset-dropdown');
    if (dd && typeof p.preset_idx === 'number') dd.value = p.preset_idx.toString();
    document.querySelectorAll('.preset-card').forEach((c, idx) => c.classList.toggle('active-preset', idx === p.preset_idx));

    document.querySelectorAll('.model-btn').forEach(b => b.classList.toggle('active', parseInt(b.getAttribute('data-model'), 10) === p.model));
    applyAmpSkin(p.model);
    if (typeof p.tube === 'number') document.getElementById('power-tube-select').value = p.tube.toString();
    if (typeof p.amp_enabled === 'boolean') {
        document.getElementById('amp-enable-check').checked = p.amp_enabled;
        document.getElementById('amp-power-jewel').classList.toggle('active', p.amp_enabled);
    }

    const knobMap = { gain: p.gain, bass: p.bass, mid: p.mid, treble: p.treble, presence: p.presence, master: p.master, volume: p.volume };
    Object.keys(knobMap).forEach(k => {
        const el = document.getElementById(`knob-${k}`);
        const vEl = document.getElementById(`val-${k}`);
        if (el) updateKnobVisual(el, knobMap[k]);
        if (vEl) vEl.innerText = knobMap[k].toFixed(1);
    });

    document.querySelectorAll('.cab-item').forEach(c => c.classList.toggle('active', parseInt(c.getAttribute('data-ir'), 10) === p.cab_ir));
    document.getElementById('cab-bypass-check').checked = p.cab_bypass;
    if (p.cab_name) {
        document.getElementById('loaded-ir-name').innerText = `Active IR: ${p.cab_name}`;
        const stCab = document.getElementById('amp-stage-cab-name');
        if (stCab) stCab.innerText = `CABINET: ${p.cab_name}${p.cab_bypass ? ' [BYPASSED]' : ''}`;
    }

    if (typeof p.m1_type === 'number') {
        document.getElementById('cab-m1-type').value = p.m1_type.toString();
        document.getElementById('cab-m1-axis').value = p.m1_axis.toString();
        document.getElementById('cab-m1-dist').value = p.m1_dist.toString();
        document.getElementById('cab-m1-lvl').value  = p.m1_lvl.toString();
        document.getElementById('cab-m1-pan').value  = p.m1_pan.toString();
        document.getElementById('cab-m2-type').value = p.m2_type.toString();
        document.getElementById('cab-m2-axis').value = p.m2_axis.toString();
        document.getElementById('cab-m2-dist').value = p.m2_dist.toString();
        document.getElementById('cab-m2-lvl').value  = p.m2_lvl.toString();
        document.getElementById('cab-m2-pan').value  = p.m2_pan.toString();
        document.getElementById('cab-room-mix').value = p.room_mix.toString();

        document.getElementById('m1-axis-v').innerText = `${Math.round(p.m1_axis * 100)}%`;
        document.getElementById('m1-dist-v').innerText = `${Math.round(p.m1_dist * 100)}%`;
        document.getElementById('m1-lvl-v').innerText  = `${Math.round(p.m1_lvl * 100)}%`;
        document.getElementById('m1-pan-v').innerText  = p.m1_pan.toFixed(2);
        document.getElementById('m2-axis-v').innerText = `${Math.round(p.m2_axis * 100)}%`;
        document.getElementById('m2-dist-v').innerText = `${Math.round(p.m2_dist * 100)}%`;
        document.getElementById('m2-lvl-v').innerText  = `${Math.round(p.m2_lvl * 100)}%`;
        document.getElementById('m2-pan-v').innerText  = p.m2_pan.toFixed(2);
        document.getElementById('cab-room-val').innerText = `${Math.round(p.room_mix * 100)}%`;

        updateCabVisual(p.cab_ir, p.m1_type, p.m1_axis, p.m1_dist, p.m2_type, p.m2_axis, p.m2_dist);
    }

    if (typeof p.feedback_guard === 'boolean') {
        isFeedbackGuard = p.feedback_guard;
        const fbBtn = document.getElementById('btn-fb-guard');
        if (fbBtn) {
            fbBtn.classList.toggle('active-guard', isFeedbackGuard);
            fbBtn.innerText = isFeedbackGuard ? '🛡️ iRig Anti-Feedback: ON' : '⚠️ iRig Anti-Feedback: OFF';
        }
    }
    if (typeof p.input_gain === 'number') {
        const ig = document.getElementById('input-gain-slider');
        const igv = document.getElementById('input-gain-val');
        if (ig) ig.value = p.input_gain.toString();
        if (igv) igv.innerText = `${p.input_gain.toFixed(1)} dB`;
    }
    if (typeof p.output_master === 'number') {
        const mv = document.getElementById('master-vol-slider');
        const mvv = document.getElementById('master-vol-val');
        if (mv) mv.value = p.output_master.toString();
        if (mvv) mvv.innerText = `${p.output_master.toFixed(1)} dB`;
    }
    if (typeof p.hum50 === 'boolean') {
        const h50 = document.getElementById('chk-hum-50');
        if (h50) h50.checked = p.hum50;
    }
    if (typeof p.hum60 === 'boolean') {
        const h60 = document.getElementById('chk-hum-60');
        if (h60) h60.checked = p.hum60;
    }
    if (typeof p.direct_mon === 'boolean') {
        const dm = document.getElementById('chk-direct-mon');
        if (dm) dm.checked = p.direct_mon;
    }

    if (p.pedals) {
        p.pedals.forEach((ped, idx) => {
            currentPedalEnabled[idx] = ped.enabled;
            const box = document.getElementById(`pedal-${idx}`);
            if (box) box.classList.toggle('active', ped.enabled);
            if (ped.params) {
                ped.params.forEach((val, kIdx) => {
                    const mk = document.getElementById(`pknob-${idx}-${kIdx}`);
                    const mv = document.getElementById(`pval-${idx}-${kIdx}`);
                    if (mk) {
                        updateKnobVisual(mk, val);
                        const kMeta = pedalsMeta[idx].knobs[kIdx];
                        if (mv && kMeta) mv.innerText = val.toFixed(kMeta.max >= 50 ? 0 : 1);
                    }
                });
            }
        });
    }
    if (p.order) currentOrder = p.order;
    if (typeof p.amp_pos === 'number') {
        currentAmpSplit = p.amp_pos;
        const sl = document.getElementById('amp-split-slider');
        if (sl) sl.value = currentAmpSplit.toString();
        document.getElementById('amp-split-val').innerText = `${currentAmpSplit} Pre / ${12 - currentAmpSplit} Post`;
    }
    renderSignalChain();
};

window.updateHardwareStatus = function(statusCode, message, jackPlugged, codecName, activeRoute) {
    const banner = document.getElementById('jack-banner');
    const txt = document.getElementById('jack-banner-text');
    const dot = document.getElementById('hw-status-dot');
    const badge = document.getElementById('audio-jack-badge');
    const stConn = document.getElementById('st-jack-conn');
    if (!banner || !txt) return;

    txt.innerText = message;
    if (badge) badge.innerText = message;
    if (stConn) {
        const tag = statusCode === 0 ? 'PLUGGED' : (statusCode === 2 ? 'CODEC WEDGED' : 'UNPLUGGED');
        stConn.innerText = `${tag}${codecName ? ' (' + codecName + ')' : ''}`;
        stConn.style.color = statusCode === 0 ? '#58c964' : (statusCode === 2 ? '#e84c3d' : '#f2a93b');
    }
    banner.classList.remove('ok', 'warn', 'err');
    if (dot) dot.classList.remove('green', 'orange', 'red');

    if (statusCode === 0) {
        banner.classList.add('ok');
        if (dot) dot.classList.add('green');
    } else if (statusCode === 1) {
        banner.classList.add('warn');
        if (dot) dot.classList.add('orange');
    } else {
        banner.classList.add('err');
        if (dot) dot.classList.add('red');
    }
};

window.updateAudioTelemetry = function(inPeak, inRms, dcOffset, inClip, sigPresent,
                                       xruns, theoLat, measLat, cbAvgUs, cbMaxUs,
                                       inCh, testState, testPeak, testRms, running) {
    const stLvl = document.getElementById('st-lvl');
    const stDc = document.getElementById('st-dc');
    const stClip = document.getElementById('st-clip');
    const rtStats = document.getElementById('audio-runtime-stats');
    const testBan = document.getElementById('test-input-banner');

    if (stLvl) stLvl.innerText = `${inRms.toFixed(1)} / ${inPeak.toFixed(1)} dBFS`;
    if (stDc) stDc.innerText = `${dcOffset >= 0 ? '+' : ''}${dcOffset.toFixed(4)}`;
    if (stClip) {
        if (inClip) {
            stClip.innerText = 'CLIPPING!';
            stClip.style.color = '#ff4a38';
        } else if (sigPresent) {
            stClip.innerText = 'SIGNAL OK';
            stClip.style.color = '#58c964';
        } else {
            stClip.innerText = 'IDLE / QUIET';
            stClip.style.color = '#a69780';
        }
    }
    if (rtStats) {
        const measStr = (measLat > 0) ? `${measLat.toFixed(2)} ms` : 'Unmeasured (PW time n/a)';
        rtStats.innerText = `Stream: ${running ? 'LIVE' : 'STOPPED'} | In Ch: ${inCh}→Mono | XRUNs: ${xruns} | Theoretical Buffer: ${theoLat.toFixed(2)} ms | Measured Graph/LB: ${measStr} | DSP Callback: ${cbAvgUs.toFixed(1)} / ${cbMaxUs.toFixed(1)} µs`;
    }
    if (testBan) {
        if (testState === 1) {
            testBan.innerText = '⏺️ Recording 2.0s clean guitar DI (muted output to isolate capture)...';
        } else if (testState === 2) {
            testBan.innerText = `▶️ Playing back captured DI! Measured Peak: ${testPeak.toFixed(1)} dBFS | RMS: ${testRms.toFixed(1)} dBFS`;
        }
    }
};

window.onCalibrationResult = function(res) {
    const msg = document.getElementById('cal-wizard-msg');
    const box = document.getElementById('cal-wizard-results');
    if (!msg || !box) return;
    if (!res.signal_present) {
        msg.innerText = 'Calibration incomplete: No guitar signal detected above noise floor. Pluck strings louder & retry.';
        box.style.color = '#ffb3aa';
        box.innerText = `Idle Noise: ${res.noise_db.toFixed(1)} dBFS | Peak: ${res.peak_db.toFixed(1)} dBFS | Raw DC Bias: ${res.dc_offset.toFixed(4)}`;
        return;
    }
    msg.innerText = res.applied
        ? 'Calibration COMPLETE & Saved! Optimal capture gain applied cleanly.'
        : 'Measurement complete (hardware gain untouched — codec offline or direct trim mode).';
    box.style.color = res.clipped ? '#ffe0a3' : '#9ef2bf';
    box.innerText = `Noise Floor: ${res.noise_db.toFixed(1)} dBFS | Peak: ${res.peak_db.toFixed(1)} dBFS | RMS: ${res.rms_db.toFixed(1)} dBFS | DC Bias: ${res.dc_offset.toFixed(4)} | Clipping: ${res.clipped ? 'YES (reduced gain)' : 'NO'} | ALSA Step: ${res.rec_step} | Trim: ${res.rec_trim_db.toFixed(1)} dB`;
};

window.onLoopbackResult = function(ms, text) {
    const ban = document.getElementById('test-input-banner');
    if (ban) ban.innerText = text;
};

const looperStateNames = ['EMPTY', 'RECORDING ●', 'PLAYING ▶', 'OVERDUBBING ⊕', 'STOPPED ⏹'];

window.updateTelemetry = function(inPeak, outPeak, inClip, outClip, note, octave, freq, cents, isTuned,
                                  xruns, latencyMs, recActive, recSecs,
                                  lpState, lpProg, lpDur,
                                  bkPlaying, bkProg, bkDur, bkName, scopeArr) {
    const inFill = document.getElementById('meter-in-fill');
    const outFill = document.getElementById('meter-out-fill');
    if (inFill) {
        inFill.style.width = `${Math.max(0, Math.min(100, (inPeak + 60.0) / 60.0 * 100))}%`;
        document.getElementById('meter-in-val').innerText = inPeak.toFixed(1);
    }
    if (outFill) {
        outFill.style.width = `${Math.max(0, Math.min(100, (outPeak + 60.0) / 60.0 * 100))}%`;
        document.getElementById('meter-out-val').innerText = outPeak.toFixed(1);
    }

    document.getElementById('clip-in-led').classList.toggle('active', inClip);
    document.getElementById('clip-out-led').classList.toggle('active', outClip);

    if (Array.isArray(scopeArr) && scopeArr.length > 0) liveScopeSamples = scopeArr;

    // Modulate vacuum tube filament warmth & speaker cone excursion dynamically with output level
    const glow = Math.max(0.45, Math.min(1.0, (outPeak + 55.0) / 50.0));
    document.querySelectorAll('.tube-filament').forEach(el => { el.style.opacity = glow.toFixed(2); });
    const punch = 1.0 + Math.max(0, (outPeak + 45.0) / 45.0) * 0.035;
    document.querySelectorAll('.stage-cone').forEach(c => { c.style.transform = `scale(${punch.toFixed(3)})`; });

    document.getElementById('footer-stats').innerText = `XRUNs: ${xruns} | ${latencyMs.toFixed(1)} ms RT`;

    if (recActive) {
        const mins = Math.floor(recSecs / 60);
        const secs = (recSecs % 60).toFixed(1).padStart(4, '0');
        document.getElementById('rec-timer').innerText = `${mins.toString().padStart(2, '0')}:${secs}`;
    }

    // Looper telemetry
    const lpName = looperStateNames[lpState] || 'EMPTY';
    const lpLbl = document.getElementById('looper-state-lbl');
    const lpDurEl = document.getElementById('looper-dur-lbl');
    const lpFill = document.getElementById('looper-progress-fill');
    const lpFoot = document.getElementById('footer-loop-btn');
    if (lpLbl) lpLbl.innerText = lpName;
    if (lpDurEl) lpDurEl.innerText = `${lpDur.toFixed(1)} s`;
    if (lpFill) lpFill.style.width = `${Math.max(0, Math.min(100, lpProg * 100))}%`;
    if (lpFoot) lpFoot.innerText = `🔁 Loop: ${lpName}`;

    // Backing Track telemetry
    const bkLbl = document.getElementById('backing-track-name');
    const bkSeek = document.getElementById('backing-seek-slider');
    const bkTime = document.getElementById('backing-time-lbl');
    if (bkLbl && bkName) bkLbl.innerText = `${bkPlaying ? '▶ ' : ''}${bkName}`;
    if (bkSeek && bkDur > 0 && document.activeElement !== bkSeek) bkSeek.value = bkProg.toString();
    if (bkTime) bkTime.innerText = `${(bkProg * bkDur).toFixed(1)} / ${bkDur.toFixed(1)} s`;

    // Tuner & String Guide
    if (note) {
        const noteEl = document.getElementById('tuner-big-note');
        const miniNote = document.getElementById('mini-tuner-note');
        const miniDot = document.getElementById('mini-tuner-dot');
        if (noteEl) {
            noteEl.innerText = note;
            document.getElementById('tuner-octave').innerText = `OCT: ${octave}`;
            document.getElementById('tuner-freq-hz').innerText = `${freq.toFixed(1)} Hz`;
            document.getElementById('tuner-cents-val').innerText = `${cents > 0 ? '+' : ''}${cents.toFixed(1)} Cents`;
            document.getElementById('tuner-needle').style.left = `${Math.max(5, Math.min(95, 50 + cents))}%`;
            const badge = document.getElementById('tuner-tune-badge');
            badge.classList.toggle('tuned', isTuned);
            badge.innerText = isTuned ? "IN TUNE!" : (cents > 0 ? "SHARP (#)" : "FLAT (b)");
        }
        if (miniNote) {
            miniNote.innerText = note;
            miniNote.style.color = isTuned ? '#5de86f' : '#ff981a';
            document.getElementById('mini-tuner-hz').innerText = `${freq.toFixed(1)} Hz`;
            if (miniDot) {
                miniDot.style.left = `${Math.max(5, Math.min(95, 50 + cents))}%`;
                miniDot.style.background = isTuned ? '#5de86f' : '#ff981a';
            }
        }
        const fullNote = `${note}${octave}`;
        document.querySelectorAll('.tuner-str-chip').forEach(ch => {
            ch.classList.toggle('matched', ch.getAttribute('data-note') === fullNote && isTuned);
        });
    }
};
