/*
 * NFC Portal: use the phone like a real Portal of Power.
 *
 *  - Put a figure on the back of the phone -> it's read, saved to the
 *    library (one copy per physical figure) and placed on the portal.
 *  - Take it off -> it's removed from the portal (progress is synced first).
 *  - With "Save progress back to the figure" on, new progress from the game
 *    is written to the figure while it's on the phone, like a real portal.
 *
 * app.js wires it up with NfcPortal.init({ summon, findSlot, clearSlot }).
 */
(function () {
    const AUTO_WRITE_KEY = 'nfcAutoWrite';

    let hooks = null;
    let active = false;
    let current = null;          // { uid, file, name, figureBytes }
    let queue = Promise.resolve(); // handles NFC events one at a time
    let writing = false;
    let pendingWrite = null;
    let autoWrite = readAutoWrite();
    let bar = null;

    const H = () => NfcImport.helpers;

    const NfcPortal = {
        init(h) {
            hooks = h;
        },

        isAvailable() {
            return !!(window.SkylanderNfc && window.NfcImport);
        },

        isActive() {
            return active;
        },

        /** Menu opened from the header button. */
        menu() {
            if (!NfcPortal.isAvailable()) {
                alert('NFC is only available in the Android app.');
                return;
            }
            const esc = H().esc;
            NfcImport.showPanel(`
                <div class="nfc-pulse nfc-pulse-small"><div class="nfc-pulse-core">${Icons.svg('nfc', 20)}</div></div>
                <p class="nfc-lead">NFC Portal</p>
                <p class="nfc-hint">Use your phone like a real Portal of Power. Put a figure on the back of your phone to bring it into the game, and take it off to remove it.</p>
                <label class="nfc-check">
                    <input type="checkbox" id="nfc-autowrite" ${autoWrite ? 'checked' : ''}>
                    <span>Save progress back to the figure</span>
                </label>
                <p class="nfc-hint nfc-small">While the figure is on the phone, new levels, gold and upgrades from the game are written to it every few seconds.</p>
                ${active ? `<p class="nfc-status">${esc(current ? current.name + ' is on the portal.' : 'Running: waiting for a figure.')}</p>` : ''}
            `, [
                active
                    ? { label: 'Stop NFC Portal', cls: 'nfc-danger', onClick: () => { NfcPortal.stop(); NfcImport.close(); } }
                    : { label: 'Start NFC Portal', cls: 'nfc-primary', onClick: () => { NfcImport.close(); NfcPortal.start(); } },
                { label: 'Import a figure instead', onClick: () => NfcImport.open() },
                { label: 'Close', onClick: () => NfcImport.close() }
            ]);
            const box = document.getElementById('nfc-autowrite');
            if (box) {
                box.onchange = () => {
                    autoWrite = box.checked;
                    try { localStorage.setItem(AUTO_WRITE_KEY, autoWrite ? '1' : '0'); } catch (e) { /* non-fatal */ }
                    if (autoWrite && current) NfcPortal.writeNow();
                    updateBar();
                };
            }
        },

        start() {
            if (active) return;
            SkylanderNfc.getStatus((status) => {
                if (!status.supported) return alert("This phone doesn't have an NFC reader.");
                if (!status.enabled) {
                    if (confirm('NFC is turned off. Open settings to turn it on?')) SkylanderNfc.openSettings();
                    return;
                }
                if (!status.mifareClassic &&
                    !confirm("This phone may not be able to read Skylanders figures (they need an NXP NFC chip, which most Samsung phones have). Try anyway?")) {
                    return;
                }
                active = true;
                updateBar('Waiting for a figure. Put one on the back of your phone.');
                H().loadBlock0s().then((known) => {
                    if (!active) return;
                    SkylanderNfc.startLive((ev) => {
                        queue = queue.then(() => onEvent(ev)).catch((e) => {
                            console.error('NFC portal error', e);
                            updateBar('Error: ' + (e && e.message ? e.message : e));
                        });
                    }, (err) => {
                        const wasActive = active;
                        active = false;
                        current = null;
                        updateBar();
                        if (wasActive && err && err.code !== 'CANCELLED') {
                            alert('NFC Portal stopped: ' + (err.message || err));
                        }
                    }, known);
                });
            }, (err) => alert('Could not check the NFC reader: ' + (err && err.message ? err.message : err)));
        },

        stop() {
            if (!active) return;
            active = false;
            current = null;
            SkylanderNfc.stopLive();
            updateBar();
        },

        /** app.js calls this whenever it pulls a fresh save for a slot from Cemu. */
        onSlotSynced(file, blob) {
            if (!active || !autoWrite || !current || current.file !== file) return;
            blob.arrayBuffer().then((buf) => {
                const bytes = new Uint8Array(buf);
                if (current && current.file === file && !sameData(bytes, current.figureBytes)) {
                    writeToFigure(bytes);
                }
            });
        },

        /** Write the library copy of the figure on the phone to it right now. */
        async writeNow() {
            if (!current) return;
            const blob = await StorageManager.getFileBlob(current.file);
            writeToFigure(new Uint8Array(await blob.arrayBuffer()));
        }
    };

    // ------------------------------------------------------------- events

    async function onEvent(ev) {
        if (!active || !ev) return;
        if (ev.event === 'placed') return onPlaced(ev);
        if (ev.event === 'removed') return onRemoved(ev);
        if (ev.event === 'retry') return updateBar(ev.message);
    }

    async function onPlaced(ev) {
        const h = H();
        const bytes = h.base64ToBytes(ev.data);
        if (bytes.length !== 1024) return updateBar('Read error, try again.');
        updateBar('Figure detected, loading...');

        await h.ensureStorage();
        const { file, keepAppCopy } = await libraryFileFor(ev.uid, bytes);
        if (!file || !active) return;

        const name = h.displayName(file);
        current = { uid: ev.uid, file, name, figureBytes: bytes, keepAppCopy };

        // Already on the portal (e.g. placed by hand earlier)? Just attach to it.
        if (hooks.findSlot(file) === -1) {
            updateBar('Placing ' + name + '...');
            await hooks.summon(file, name, h.imagePath(file));
        }
        if (!current || current.uid !== ev.uid) return; // removed while summoning
        if (hooks.findSlot(file) === -1) {
            updateBar(name + " couldn't be placed on the portal.");
            return;
        }
        updateBar();

        // If the app copy is newer than the figure and auto-save is on, catch the figure up.
        if (autoWrite && current.keepAppCopy) NfcPortal.writeNow();
    }

    async function onRemoved(ev) {
        if (!current || current.uid !== ev.uid) return;
        const file = current.file;
        const name = current.name;
        current = null;
        pendingWrite = null;
        const idx = hooks.findSlot(file);
        updateBar(name + ' removed.');
        if (idx !== -1) await hooks.clearSlot(idx);
        updateBar();
    }

    /**
     * Finds (or creates) the library file for this physical figure and makes
     * sure it holds the right data. keepAppCopy means the player chose the
     * app's progress over the figure's.
     */
    async function libraryFileFor(uid, bytes) {
        const h = H();
        const uidMap = h.loadUidMap();
        const known = uidMap[uid];

        if (known && StorageManager.fileList.includes(known)) {
            const libBytes = new Uint8Array(await (await StorageManager.getFileBlob(known)).arrayBuffer());
            if (sameData(libBytes, bytes)) return { file: known, keepAppCopy: false };

            // Both changed independently: let the player choose.
            const useFigure = confirm(
                h.displayName(known) + ': the app has different progress saved than the figure.\n\n' +
                "OK = use the figure's progress\nCancel = keep the app's progress" +
                (autoWrite ? ' (and save it to the figure)' : ''));
            if (useFigure) await StorageManager.saveFromServer(known, toBlob(bytes));
            return { file: known, keepAppCopy: !useFigure };
        }

        // First time this figure is seen: give it its own copy in the library.
        const charId = bytes[0x10] | (bytes[0x11] << 8);
        const variant = bytes[0x1C] | (bytes[0x1D] << 8);
        const index = await h.loadIndex();
        const candidates = index[charId + ':' + variant] || index[charId + ':0'] || [];

        let path;
        if (candidates.length === 0) {
            path = h.UNKNOWN_FOLDER + '/Figure ' + charId + '-' + variant + ' (' + uid + ').dump';
        } else {
            let base = candidates[0];
            if (candidates.length > 1) {
                const list = candidates.map((c, i) => (i + 1) + ': ' + h.displayName(c)).join('\n');
                const pick = parseInt(prompt('Which figure is this?\n\n' + list + '\n\nEnter the number:', '1'), 10);
                if (pick >= 1 && pick <= candidates.length) base = candidates[pick - 1];
            }
            const stats = await h.readStats(toBlob(bytes), base);
            const suffix = h.sanitize(stats && stats.nickname) || ('NFC ' + uid);
            path = h.uniqueClonePath(base, suffix);
        }
        await StorageManager.saveFromServer(path, toBlob(bytes));
        h.rememberUid(uid, path);
        if (hooks.onLibraryChanged) hooks.onLibraryChanged();
        return { file: path, keepAppCopy: false };
    }

    // ------------------------------------------------------------- writing

    function writeToFigure(bytes) {
        if (!current) return;
        // Sector 0 holds the UID/character ID and keys the encryption. A save
        // from another figure must never be written.
        for (let i = 0; i < 32; i++) {
            if (bytes[i] !== current.figureBytes[i]) {
                updateBar("This save doesn't belong to the figure on the phone; not writing it.");
                return;
            }
        }
        if (writing) {
            pendingWrite = bytes;
            return;
        }
        writing = true;
        const target = current;
        updateBar('Saving to figure... keep it on the phone.');
        SkylanderNfc.writeFigure(target.uid, H().bytesToBase64(bytes), () => {
            if (current === target) {
                target.figureBytes = bytes;
                target.keepAppCopy = false;
                target.savedAt = new Date();
            }
            finishWrite();
        }, (err) => {
            updateBar("Couldn't save to figure: " + (err && err.message ? err.message : err));
            finishWrite(true);
        });
    }

    function finishWrite(failed) {
        writing = false;
        const next = pendingWrite;
        pendingWrite = null;
        if (next && current) writeToFigure(next);
        else if (!failed) updateBar();
    }

    // ------------------------------------------------------------- helpers

    /** Compares only the blocks that get written (sectors 1-15, data blocks). */
    function sameData(a, b) {
        if (!a || !b || a.length !== 1024 || b.length !== 1024) return false;
        for (let block = 4; block < 64; block++) {
            if (block % 4 === 3) continue; // sector trailer
            for (let i = block * 16; i < block * 16 + 16; i++) {
                if (a[i] !== b[i]) return false;
            }
        }
        return true;
    }

    function toBlob(bytes) {
        return new Blob([bytes], { type: 'application/octet-stream' });
    }

    function readAutoWrite() {
        try { return localStorage.getItem(AUTO_WRITE_KEY) === '1'; } catch (e) { return false; }
    }

    // ------------------------------------------------------------- status bar

    function ensureBar() {
        if (bar) return bar;
        const container = document.getElementById('portal-container');
        if (!container) return null;
        bar = document.createElement('div');
        bar.id = 'nfc-live-bar';
        bar.innerHTML = `
            <span class="nfc-live-dot"></span>
            <span id="nfc-live-text"></span>
            <button id="nfc-live-save" class="nfc-live-btn">${Icons.svg('save', 14)}Save to figure</button>
            <button id="nfc-live-menu" class="nfc-live-btn icon-only" aria-label="NFC settings">${Icons.svg('settings', 15)}</button>`;
        container.insertBefore(bar, container.firstChild);
        bar.querySelector('#nfc-live-save').onclick = () => NfcPortal.writeNow();
        bar.querySelector('#nfc-live-menu').onclick = () => NfcPortal.menu();
        return bar;
    }

    function updateBar(message) {
        const btn = document.getElementById('nfc-btn');
        if (btn) btn.classList.toggle('nfc-btn-live', active);
        const b = ensureBar();
        if (!b) return;
        b.style.display = active ? 'flex' : 'none';
        if (!active) return;

        let text = message;
        if (!text) {
            if (!current) {
                text = 'NFC Portal on: put a figure on your phone';
            } else if (current.savedAt) {
                text = current.name + ' · saved to figure ' + current.savedAt.toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });
            } else {
                text = current.name + ' on portal' + (autoWrite ? ' · auto-save on' : '');
            }
        }
        b.querySelector('#nfc-live-text').textContent = text;
        b.classList.toggle('nfc-live-present', !!current);
        b.querySelector('#nfc-live-save').style.display = current ? '' : 'none';
    }

    window.NfcPortal = NfcPortal;
})();
