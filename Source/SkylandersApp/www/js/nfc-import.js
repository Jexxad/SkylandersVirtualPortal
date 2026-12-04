/*
 * NFC import: tap a real Skylanders figure on the back of the phone, read it
 * with the SkylanderNfc plugin, work out which library entry it is from the
 * character/variant ID in block 1, and save its progress into the library.
 *
 * Needs: StorageManager (storage.js), SkylanderDecoder (decoder.js).
 * Pages can set NfcImport.onImported(path) to refresh their UI and
 * NfcImport.isFileInUse(path) to protect files currently on the portal.
 */
(function () {
    const INDEX_URL = 'assets/dump/figure_index.json';
    const BLOCK0_URL = 'assets/dump/figure_block0.json';
    const UID_MAP_KEY = 'nfcFigureMap'; // tag UID -> library path it was last saved to
    const UNKNOWN_FOLDER = 'Scanned';

    let figureIndex = null;
    let block0s = null;
    let overlay = null;
    let body = null;
    let scanning = false;
    let scanToken = 0; // ignores callbacks from scans that were replaced/cancelled
    let backListener = null;

    const NfcImport = {
        onImported: null,
        isFileInUse: null,

        isAvailable() {
            return !!window.SkylanderNfc;
        },

        isOpen() {
            return !!overlay && !overlay.classList.contains('overlay-hidden');
        },

        async open() {
            if (!window.SkylanderNfc) {
                alert('NFC scanning is only available in the Android app.');
                return;
            }
            // The reader can only do one thing at a time.
            if (window.NfcPortal && NfcPortal.isActive()) NfcPortal.stop();
            ensureOverlay();
            setTitle('Import a real figure');
            stopScan();
            overlay.classList.remove('overlay-hidden');
            if (!backListener) {
                backListener = (e) => { e.preventDefault(); NfcImport.close(); };
                document.addEventListener('backbutton', backListener, false);
            }

            let status;
            try {
                status = await call('getStatus');
            } catch (e) {
                return showError('Could not check the NFC reader: ' + errText(e));
            }
            if (!status.supported) {
                return showError("This phone doesn't have an NFC reader.");
            }
            if (!status.enabled) {
                return showError('NFC is turned off.', [
                    { label: 'Open NFC Settings', cls: 'nfc-primary', onClick: () => SkylanderNfc.openSettings() },
                    { label: 'Try Again', onClick: () => NfcImport.open() }
                ]);
            }
            startScan(status.mifareClassic);
        },

        /** Opens the overlay with arbitrary content (used by the NFC portal menu). */
        showPanel(html, actions, title) {
            ensureOverlay();
            setTitle(title || 'NFC portal');
            stopScan();
            overlay.classList.remove('overlay-hidden');
            if (!backListener) {
                backListener = (e) => { e.preventDefault(); NfcImport.close(); };
                document.addEventListener('backbutton', backListener, false);
            }
            render(html, actions);
        },

        close() {
            stopScan();
            if (overlay) overlay.classList.add('overlay-hidden');
            if (backListener) {
                document.removeEventListener('backbutton', backListener, false);
                backListener = null;
            }
        }
    };

    // ---------------------------------------------------------------- scan

    function startScan(mifareSupported) {
        render(`
            <div class="nfc-pulse"><div class="nfc-pulse-core">${Icons.svg('nfc', 24)}</div></div>
            <p class="nfc-lead">Hold your Skylander flat against the back of your phone</p>
            <p class="nfc-hint">Keep it still for a second or two while it reads.</p>
            ${mifareSupported ? '' : `<p class="nfc-warn">Heads up: this phone may not support the tag type Skylanders use (MIFARE Classic). Most Samsung phones do; many Pixels don't. You can still try.</p>`}
            <p id="nfc-status" class="nfc-status"></p>
        `, [{ label: 'Cancel', onClick: () => NfcImport.close() }]);

        scanning = true;
        const token = ++scanToken;
        loadBlock0s().then((known) => {
            if (token !== scanToken) return;
            SkylanderNfc.startScan(onResult, onError, known);
        });
        const onResult = (res) => {
            if (token !== scanToken) return;
            if (res && res.retry) {
                setStatus(res.message, true);
                return;
            }
            scanning = false;
            handleRead(res).catch((e) => showError('Import failed: ' + errText(e)));
        };
        const onError = (err) => {
            if (token !== scanToken) return;
            scanning = false;
            if (err && err.code === 'CANCELLED') return;
            showError(errText(err), [
                { label: 'Try Again', cls: 'nfc-primary', onClick: () => NfcImport.open() }
            ]);
        };
    }

    function stopScan() {
        scanToken++;
        if (scanning && window.SkylanderNfc) SkylanderNfc.stopScan();
        scanning = false;
    }

    // ------------------------------------------------------- identify & save

    async function handleRead(res) {
        setStatus('Figure read! Identifying...');
        const bytes = base64ToBytes(res.data);
        if (bytes.length !== 1024) throw new Error('Unexpected data size (' + bytes.length + ' bytes).');

        const charId = bytes[0x10] | (bytes[0x11] << 8);
        const variant = bytes[0x1C] | (bytes[0x1D] << 8);
        const uid = res.uid || toHex(bytes.slice(0, 4));
        const blob = new Blob([bytes], { type: 'application/octet-stream' });

        await ensureStorage();
        const index = await loadIndex();
        const candidates = index[charId + ':' + variant] || index[charId + ':0'] || [];

        const scan = { uid, charId, variant, blob, bytes, remapped: !!res.remapped };
        if (candidates.length === 0) {
            return showUnknown(scan);
        }
        if (candidates.length === 1) {
            return showResult(scan, candidates[0]);
        }
        showPicker(scan, candidates);
    }

    function showPicker(scan, candidates) {
        render(`
            <p class="nfc-lead">Which figure is this?</p>
            <p class="nfc-hint">This ID is shared by more than one figure.</p>
        `, candidates.map((path) => ({
            label: displayName(path),
            onClick: () => showResult(scan, path)
        })).concat([{ label: 'Cancel', onClick: () => NfcImport.close() }]));
    }

    async function showResult(scan, basePath) {
        const stats = await readStats(scan.blob, basePath);
        const uidMap = loadUidMap();
        const remembered = uidMap[scan.uid];
        const rememberedExists = remembered && StorageManager.fileList.includes(remembered);
        const baseName = displayName(basePath);
        const defaultSuffix = (stats && stats.nickname) ? sanitize(stats.nickname) : 'My Figure';

        const actions = [];
        if (rememberedExists && remembered !== basePath) {
            actions.push({
                label: 'Update "' + displayName(remembered) + '"',
                cls: 'nfc-primary',
                onClick: () => save(scan, remembered)
            });
        }
        actions.push({
            label: 'Save as new copy',
            cls: actions.length ? '' : 'nfc-primary',
            onClick: () => {
                const input = document.getElementById('nfc-copy-name');
                const suffix = sanitize(input ? input.value : '') || defaultSuffix;
                save(scan, uniqueClonePath(basePath, suffix));
            }
        });
        actions.push({
            label: 'Replace ' + baseName,
            cls: 'nfc-danger',
            onClick: () => {
                if (confirm('Replace the progress on your library copy of ' + baseName + ' with this figure?')) {
                    save(scan, basePath);
                }
            }
        });
        actions.push({ label: 'Scan Another', onClick: () => NfcImport.open() });

        render(`
            <div class="nfc-figure">
                <img class="nfc-figure-img" src="${esc(imagePath(basePath))}" onerror="this.style.visibility='hidden'">
                <div class="nfc-figure-name">${esc(stats && stats.nickname ? stats.nickname : baseName)}</div>
                ${stats && stats.nickname ? `<div class="nfc-figure-sub">${esc(baseName)}</div>` : ''}
                ${stats ? `<div class="nfc-figure-stats">
                    <span class="stat-badge stat-lvl">Level ${stats.level}</span>
                    <span class="stat-badge stat-gold">${Number(stats.gold).toLocaleString()}</span>
                    <span class="stat-badge">${Number(stats.xp).toLocaleString()} XP</span>
                </div>` : ''}
                <div class="nfc-figure-uid">Tag ${esc(scan.uid)}</div>
                ${scan.remapped ? `<p class="nfc-hint">This card is a copy that kept its own ID, so the app is using the original figure's ID instead. It works in the app, but a real portal won't read it.</p>` : ''}
            </div>
            <label class="nfc-label" for="nfc-copy-name">Name for a new copy</label>
            <input id="nfc-copy-name" class="nfc-input" type="text" maxlength="30" value="${esc(defaultSuffix)}">
        `, actions);
    }

    function showUnknown(scan) {
        const name = 'Figure ' + scan.charId + '-' + scan.variant + ' (' + scan.uid + ')';
        const path = UNKNOWN_FOLDER + '/' + name + '.dump';
        render(`
            <p class="nfc-lead">Figure not in the library</p>
            <p class="nfc-hint">Character ID ${scan.charId}, variant ${scan.variant}. You can still save it; it will show up in the "${UNKNOWN_FOLDER}" folder and can be placed on the portal like any other figure.</p>
        `, [
            { label: 'Save to ' + UNKNOWN_FOLDER, cls: 'nfc-primary', onClick: () => save(scan, path) },
            { label: 'Scan Another', onClick: () => NfcImport.open() },
            { label: 'Close', onClick: () => NfcImport.close() }
        ]);
    }

    async function save(scan, path) {
        if (typeof NfcImport.isFileInUse === 'function' && NfcImport.isFileInUse(path)) {
            alert(displayName(path) + ' is on the portal right now. Remove it from the portal first, then import again.');
            return;
        }
        try {
            render('<div class="spinner"></div><p class="nfc-lead">Saving...</p>', []);
            await StorageManager.saveFromServer(path, scan.blob);
            rememberUid(scan.uid, path);

            if (typeof NfcImport.onImported === 'function') {
                try { NfcImport.onImported(path); } catch (e) { console.error(e); }
            }
            render(`
                <div class="nfc-done">${Icons.svg('check', 26)}</div>
                <p class="nfc-lead">Imported ${esc(displayName(path))}</p>
                <p class="nfc-hint">Its level, gold, upgrades and hat are now in your library.</p>
            `, [
                { label: 'Scan Another', cls: 'nfc-primary', onClick: () => NfcImport.open() },
                { label: 'Done', onClick: () => NfcImport.close() }
            ]);
        } catch (e) {
            showError('Could not save the figure: ' + errText(e));
        }
    }

    // ------------------------------------------------------------- helpers

    async function readStats(blob, path) {
        if (!window.SkylanderDecoder) return null;
        const lower = path.toLowerCase();
        const statable = path.includes('Skylanders') || path.includes('Creation Crystal');
        if (!statable) return null;
        const isCrystal = lower.includes('crystal') || lower.includes('claw');
        try {
            return await SkylanderDecoder.decodeStats(blob, isCrystal);
        } catch (e) {
            return null;
        }
    }

    async function ensureStorage() {
        if (!StorageManager.fileList || StorageManager.fileList.length === 0) {
            await StorageManager.init();
        }
    }

    async function loadIndex() {
        if (figureIndex) return figureIndex;
        const res = await fetch(INDEX_URL);
        if (!res.ok) throw new Error('figure index missing');
        figureIndex = await res.json();
        return figureIndex;
    }

    /** Block 0s of every shipped dump, for reading copied cards. Never fails. */
    async function loadBlock0s() {
        if (block0s) return block0s;
        try {
            const res = await fetch(BLOCK0_URL);
            if (res.ok) block0s = await res.json();
        } catch (e) { /* copied-card lookups just won't run */ }
        return block0s;
    }

    function loadUidMap() {
        try {
            return JSON.parse(localStorage.getItem(UID_MAP_KEY)) || {};
        } catch (e) {
            return {};
        }
    }

    function rememberUid(uid, path) {
        const uidMap = loadUidMap();
        uidMap[uid] = path;
        try { localStorage.setItem(UID_MAP_KEY, JSON.stringify(uidMap)); } catch (e) { /* non-fatal */ }
    }

    function bytesToBase64(bytes) {
        let bin = '';
        for (let i = 0; i < bytes.length; i += 0x8000) {
            bin += String.fromCharCode.apply(null, bytes.subarray(i, i + 0x8000));
        }
        return btoa(bin);
    }

    function uniqueClonePath(basePath, suffix) {
        const stem = basePath.replace(/\.dump$/, '');
        let candidate = stem + ' - ' + suffix + '.dump';
        let n = 2;
        while (StorageManager.fileList.includes(candidate)) {
            candidate = stem + ' - ' + suffix + ' ' + n + '.dump';
            n++;
        }
        return candidate;
    }

    function displayName(path) {
        return path.substring(path.lastIndexOf('/') + 1).replace(/\.dump$/, '');
    }

    function imagePath(path) {
        const parts = path.split('/');
        const file = parts.pop().replace(/\.dump$/, '');
        const original = file.includes(' - ') ? file.split(' - ')[0].trim() : file;
        if (original.endsWith(' Top') || original.endsWith(' Bottom')) {
            const base = original.replace(/ (Top|Bottom)$/, '').replace(/\s+/g, '');
            return 'assets/SwapForceImage/' + encodeURIComponent(base) + '.png';
        }
        return 'assets/SkylandersImages/' + [...parts, original + '.png'].map(encodeURIComponent).join('/');
    }

    // Keep names safe for file paths and for the " - " clone convention.
    function sanitize(s) {
        return String(s || '').replace(/[\/\\:*?"<>|]/g, '').replace(/\s+-\s+/g, ' ').trim().slice(0, 30);
    }

    function base64ToBytes(b64) {
        const bin = atob(b64);
        const out = new Uint8Array(bin.length);
        for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
        return out;
    }

    function toHex(bytes) {
        return Array.from(bytes, (b) => b.toString(16).padStart(2, '0')).join('').toUpperCase();
    }

    function esc(s) {
        return String(s).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
    }

    function errText(e) {
        if (!e) return 'Unknown error';
        if (typeof e === 'string') return e;
        return e.message || JSON.stringify(e);
    }

    function call(action) {
        return new Promise((resolve, reject) => SkylanderNfc[action](resolve, reject));
    }

    // ------------------------------------------------------------------ UI

    function ensureOverlay() {
        if (overlay) return;
        overlay = document.createElement('div');
        overlay.id = 'nfc-overlay';
        overlay.className = 'overlay-hidden';
        overlay.innerHTML = `
            <div class="nfc-card">
                <div class="nfc-card-header">
                    <span class="nfc-title">Import a real figure</span>
                    <button class="nfc-x" aria-label="Close">${Icons.svg('x')}</button>
                </div>
                <div id="nfc-body"></div>
                <div id="nfc-actions"></div>
            </div>`;
        document.body.appendChild(overlay);
        overlay.querySelector('.nfc-x').onclick = () => NfcImport.close();
        body = overlay.querySelector('#nfc-body');
    }

    function setTitle(text) {
        overlay.querySelector('.nfc-title').textContent = text;
    }

    function render(html, actions) {
        body.innerHTML = html;
        const bar = overlay.querySelector('#nfc-actions');
        bar.innerHTML = '';
        (actions || []).forEach((a) => {
            const btn = document.createElement('button');
            btn.className = 'action-btn nfc-action ' + (a.cls || '');
            btn.textContent = a.label;
            btn.onclick = a.onClick;
            bar.appendChild(btn);
        });
    }

    function setStatus(text, isError) {
        const el = document.getElementById('nfc-status');
        if (!el) return;
        el.textContent = text;
        el.classList.toggle('nfc-status-error', !!isError);
    }

    function showError(message, actions) {
        stopScan();
        render(`<div class="nfc-error-icon">${Icons.svg('alert', 24)}</div><p class="nfc-lead">${esc(message)}</p>`,
            (actions || [{ label: 'Try Again', cls: 'nfc-primary', onClick: () => NfcImport.open() }])
                .concat([{ label: 'Close', onClick: () => NfcImport.close() }]));
    }

    // Shared with nfc-portal.js
    NfcImport.helpers = {
        base64ToBytes, bytesToBase64, toHex, loadIndex, loadBlock0s, ensureStorage, readStats,
        loadUidMap, rememberUid, uniqueClonePath, displayName, imagePath, sanitize, esc,
        UNKNOWN_FOLDER
    };

    window.NfcImport = NfcImport;
})();
