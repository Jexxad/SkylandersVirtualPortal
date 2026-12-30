let serverIp = localStorage.getItem('serverIp');
if (!serverIp) {
    window.location.href = 'index.html';
}

const API_BASE = 'http://' + serverIp + ':5678';
let activeSlotCount = 8;
let serverInfo = {}; // GET /info
const isBattlegrounds = () => serverInfo.emulator === 'Battlegrounds';
// Battlegrounds Swapper Mode: slots 3 and 4 hold the other half of the Swap Force figure in slot 0 / 1
let bgSwapperMode = localStorage.getItem('bgSwapperMode') === '1';
const bgSwapperOn = () => isBattlegrounds() && activeSlotCount > 3;

// Generate a unique, persistent device ID for multi-player slot ownership
let deviceId = localStorage.getItem('deviceId');
if (!deviceId) {
    deviceId = 'dev_' + Math.random().toString(36).substr(2, 9) + '_' + Date.now().toString(36);
    localStorage.setItem('deviceId', deviceId);
}

// top: the Swap Force top paired with the bottom in this slot
let slots = Array.from({length: 8}, () => ({ file: null, name: '', top: null, syncInterval: null, isSyncing: false }));

// slotOwners[slotIndex] = deviceId string ('' = free)
let slotOwners = Array(8).fill('');

// The seams in the portal's stone light up in the elements of the figures on it.
const ELEMENT_COLORS = {
    Air: '#7fd3ea', Earth: '#d98a3d', Fire: '#f0633a', Life: '#5fc46a',
    Magic: '#b56be6', Tech: '#e8bd3a', Undead: '#a9b1d6', Water: '#4a86f0',
    Light: '#f2e9a0', Dark: '#7d5bd0', Kaos: '#e0559a'
};

// The element is a folder in the library path, e.g. "Giants/Skylanders/Fire/Eruptor.dump".
function elementOf(file) {
    return (file && file.split('/').find((part) => ELEMENT_COLORS[part])) || null;
}

function elementColor(file) {
    const el = elementOf(file);
    return el ? ELEMENT_COLORS[el] : null;
}

// Magic moment: when a figure lands, its element symbol bursts in over a dimmed
// screen, then a ripple in its colour spreads from its slot. About 2s, like the
// figure arriving in the game.
const MOMENT_MAGIC_ITEM = { symbol: 'Magic Item', color: '#2fd3c5' };
let momentBusy = false;

function magicMoment(file, name, slotIndex) {
    const element = elementOf(file);
    const look = element ? { symbol: element, color: ELEMENT_COLORS[element] }
        : (file.includes('Magic Item') ? MOMENT_MAGIC_ITEM : null);
    if (!look || momentBusy) return; // a Swap Force top half lands right after its bottom: one moment
    momentBusy = true;
    setTimeout(() => { momentBusy = false; }, 1500);

    const calm = window.matchMedia && matchMedia('(prefers-reduced-motion: reduce)').matches;
    const ease = 'cubic-bezier(0.22, 1, 0.36, 1)';
    const el = document.createElement('div');
    el.className = 'moment';
    el.style.setProperty('--c', look.color);
    el.innerHTML = `
        <div class="moment-ring"></div><div class="moment-ring"></div><div class="moment-ring"></div>
        <img class="moment-symbol" src="assets/elements/${look.symbol}.png" alt="">
        <div class="moment-name"></div>`;
    el.querySelector('.moment-name').textContent = name.replace(/\s*\d+$/, '');
    document.body.appendChild(el);
    document.getElementById('loading-overlay').classList.remove('show');

    const symbol = el.querySelector('.moment-symbol');
    const label = el.querySelector('.moment-name');
    const total = 2100;

    el.animate([{ opacity: 0 }, { opacity: 1, offset: 0.1 }, { opacity: 1, offset: 0.8 }, { opacity: 0 }],
        { duration: total, easing: 'linear', fill: 'forwards' }).onfinish = () => el.remove();
    if (calm) return;

    symbol.animate([
        { transform: 'scale(0.2) rotate(-180deg)', opacity: 0 },
        { transform: 'scale(1.15) rotate(0deg)', opacity: 1, offset: 0.24 },
        { transform: 'scale(1)', opacity: 1, offset: 0.34 },
        { transform: 'scale(1)', opacity: 1, offset: 0.74 },
        { transform: 'scale(1.35)', opacity: 0 }
    ], { duration: total, easing: ease, fill: 'forwards' });
    el.querySelectorAll('.moment-ring').forEach((ring, i) => {
        ring.animate([
            { transform: 'scale(0.4)', opacity: 0.9 },
            { transform: 'scale(2.6)', opacity: 0 }
        ], { duration: 1000, delay: 250 + i * 200, easing: ease, fill: 'both' });
    });
    label.animate([
        { transform: 'translateY(8px)', opacity: 0 },
        { transform: 'translateY(0)', opacity: 1, offset: 0.3 },
        { transform: 'translateY(0)', opacity: 1, offset: 0.74 },
        { opacity: 0 }
    ], { duration: total, delay: 150, easing: ease, fill: 'both' });

}

function updateAmbient() {
    slots.forEach((s, i) => {
        const el = document.getElementById('slot-' + i);
        if (!el) return;
        el.style.setProperty('--slot-glow', (s.file && elementColor(s.file)) || '');
        el.setAttribute('aria-label', 'Portal spot ' + (i + 1) + ', ' + (s.file ? s.name : slotIsFree(i) ? 'empty' : 'used by another player'));
        let badge = el.querySelector('.slot-element');
        const element = s.file && elementOf(s.file);
        if (element && !badge) {
            badge = document.createElement('img');
            badge.className = 'slot-element';
            badge.alt = '';
            el.appendChild(badge);
        }
        if (badge) {
            badge.style.display = element ? '' : 'none';
            if (element) badge.src = 'assets/elements/' + element + '.png';
        }
    });
    lightSeams();
}

const VILLAIN_MAP = {
    1: 'ChompyMage', 2: 'DrKrankcase', 3: 'Wolfgang', 4: 'ChefPepperJack',  
    5: 'Nightshade', 6: 'Luminous', 7: 'GoldenQueen', 8: 'Dreamcatcher',  
    9: 'Gulper', 10: 'Kaos', 11: 'CuckooClocker', 12: 'BuzzerBeak', 
    13: 'ShieldShredder', 14: 'CrossCrow', 15: 'BoneChompy', 16: 'BrawlAndChain',
    17: 'BombShell', 18: 'MaskerMind', 19: 'ChillBill', 20: 'SheepCreep',
    21: 'Shrednaught', 22: 'ChompChest', 23: 'BroccoliGuy', 24: 'RageMage',
    25: 'LobGoblin', 26: 'Chompy', 27: 'Fisticuffs', 28: 'TrollingThunder',
    29: 'HoodSickle', 30: 'BruiserCruiser', 31: 'Brawlrus', 32: 'TussleSprout',
    33: 'Krankenstein', 34: 'ScrapShooter', 35: 'SlobberTrap', 36: 'Grinnade',
    37: 'BadJuju', 38: 'BlasterTron', 39: 'TaeKwonCrow', 40: 'Painyatta',
    41: 'SmokeScream', 42: 'EyeFive', 43: 'GraveClobber', 44: 'ThreatPack',
    45: 'MadLobs', 46: 'EyeScream'
};

function statsHtml(stats) {
    return `<span class="stat-badge stat-lvl">Lv ${stats.level}</span><span class="stat-badge stat-gold">${Number(stats.gold).toLocaleString()}</span>`;
}

function setScrollingName(element, nameText) {
    if (!element) return;
    element.textContent = nameText;
    element.title = nameText;
}

let filePaths = {}; // originalName -> ["Giants", "Skylanders", "Air"]
let allFiles = [];

document.addEventListener('deviceready', init, false);
if (!window.cordova) {
    window.onload = init;
}

let initialized = false;
async function init() {
    if (initialized) return;
    initialized = true;

    // Native enhancements
    if (window.AndroidFullScreen) {
        window.AndroidFullScreen.immersiveMode(null, null);
    }
    if (window.plugins && window.plugins.insomnia) {
        window.plugins.insomnia.keepAwake();
    }
    document.addEventListener("backbutton", onBackKeyDown, false);

    const infoController = new AbortController();
    const infoTimeout = setTimeout(() => infoController.abort(), 1500);
    try {
        const infoResponse = await fetch(API_BASE + '/info', {
            cache: 'no-store',
            signal: infoController.signal
        });
        if (infoResponse.ok) {
            const info = await infoResponse.json();
            serverInfo = info || {};
            const count = isBattlegrounds() && bgSwapperMode ? info.swapperSlotCount : info.slotCount;
            if (Number.isInteger(count) && count >= 1 && count <= 8) {
                activeSlotCount = count;
            }
        }
    } catch (e) {
        console.warn("Emulator does not provide portal info; using the 8-slot layout.", e);
    } finally {
        clearTimeout(infoTimeout);
    }

    drawPortal();
    layoutPortal();
    updateAmbient();

    // Game Map Tree is no longer needed because structures are identical!
    
    if (window.StorageManager) {
        await StorageManager.init();
    } else {
        alert('Could not open your figures. Close the app and open it again.');
    }

    allFiles = StorageManager.fileList;
    renderGrid();

    // NFC import of real figures
    const nfcBtn = document.getElementById('nfc-btn');
    if (window.NfcImport && NfcImport.isAvailable()) {
        NfcImport.isFileInUse = (path) => slots.some(s => s.file === path);
        NfcImport.onImported = () => {
            allFiles = StorageManager.fileList;
            renderGrid();
        };
        if (window.NfcPortal) {
            NfcPortal.init({
                summon: (file, name, img) => changePortal(async () => { if (await make3dsRoom({ file, name }, -1)) await summon(file, name, img); }),
                clearSlot: (i) => changePortal(() => clearSlot(i)),
                findSlot: (path) => slots.findIndex(s => s.file === path),
                onLibraryChanged: NfcImport.onImported
            });
        }
    } else if (nfcBtn) {
        nfcBtn.style.display = 'none';
    }

    // Connection failure tracking
    let consecutiveFailures = 0;
    const MAX_FAILURES = 3;

    let connectionPollInterval = null;

    function handlePortalDisconnect() {
        if (window.NfcPortal) NfcPortal.stop();
        if (connectionPollInterval) {
            clearInterval(connectionPollInterval);
            connectionPollInterval = null;
        }
        // Stop all slot sync intervals
        slots.forEach((slot, i) => {
            if (slot.syncInterval) {
                clearInterval(slot.syncInterval);
                slot.syncInterval = null;
            }
            slot.file = null;
            slot.isSyncing = false;
        });
        slotOwners.fill('');
        updateAmbient();
        // Show disconnection message then go back to portal search
        const overlay = document.getElementById('loading-overlay');
        const txt = document.getElementById('loading-text');
        if (overlay && txt) {
            txt.textContent = 'Lost the emulator. Searching…';
            overlay.classList.add('show');
        }
        setTimeout(() => { window.location.href = 'index.html'; }, 2000);
    }

    // Heartbeat + slot status polling (every 2 seconds)
    connectionPollInterval = setInterval(async () => {
        const controller = new AbortController();
        const timeoutId = setTimeout(() => controller.abort(), 1500);
        
        try {
            await fetch(API_BASE + '/heartbeat?deviceId=' + encodeURIComponent(deviceId), { signal: controller.signal });
        } catch(e) {}
        
        try {
            const r = await fetch(API_BASE + '/slots', { cache: 'no-store', signal: controller.signal });
            if (r.ok) {
                consecutiveFailures = 0;
                const data = await r.json();
                let changed = false;
                data.slots.forEach(s => {
                    if (slotOwners[s.slot] !== s.owner) {
                        slotOwners[s.slot] = s.owner;
                        changed = true;
                    }
                });
                if (changed) updateAllSlotLockUI();
            } else if (r.status !== 400 && r.status !== 404) {
                consecutiveFailures++;
                if (consecutiveFailures >= MAX_FAILURES) handlePortalDisconnect();
            }
        } catch(e) {
            consecutiveFailures++;
            if (consecutiveFailures >= MAX_FAILURES) handlePortalDisconnect();
        } finally {
            clearTimeout(timeoutId);
        }
    }, 2000);

    // Add Stats overlay to slots (Battlegrounds: also the Swapper slots, so Swapper Mode can switch on later)
    const statSlotCount = isBattlegrounds() ? Math.max(activeSlotCount, Math.min(serverInfo.swapperSlotCount || 0, 8)) : activeSlotCount;
    for (let i = 0; i < statSlotCount; i++) {
        const slotEl = document.getElementById('slot-' + i);
        if (slotEl) {
            const statsDiv = document.createElement('div');
            statsDiv.className = 'slot-stats';
            statsDiv.id = 'slot-' + i + '-stats';
            statsDiv.style.display = 'none';
            statsDiv.innerHTML = `<span id="slot-${i}-lvl" class="stat-badge stat-lvl"></span><span id="slot-${i}-gold" class="stat-badge stat-gold"></span>`;
            
            // Append to slot-wrapper so it appears under the slot
            const wrapper = slotEl.closest('.slot-wrapper');
            if (wrapper) wrapper.appendChild(statsDiv);
        }
    }

    if (isBattlegrounds()) setupBattlegrounds();

    // Hide overlay
    document.getElementById('loading-overlay').classList.remove('show');

    // Search event
    document.getElementById('search-bar').addEventListener('input', renderGrid);
}

function getOriginalName(name) {
    let base = name.substring(name.lastIndexOf('/') + 1).trim();
    if (base.includes(' - ')) {
        return base.split(' - ')[0].trim();
    }
    return base;
}

let currentNavPath = [];

function goBack() {
    if (currentNavPath.length > 0) {
        currentNavPath.pop();
        renderGrid();
    }
}

function onBackKeyDown(e) {
    if (window.NfcImport && NfcImport.isOpen()) {
        e.preventDefault(); // the NFC overlay handles its own back press
        return;
    }
    if (!document.getElementById('card-menu').classList.contains('overlay-hidden')) {
        e.preventDefault();
        return closeCardMenu();
    }
    if (currentNavPath.length > 0) {
        e.preventDefault();
        goBack();
    } else {
        // At root, prevent exiting if user accidentally presses back twice
        e.preventDefault(); 
    }
}

function renderGrid() {
    const drillContainer = document.getElementById('drill-down-container');
    const gridContainer = document.getElementById('skylanders-grid');
    const backBtn = document.getElementById('back-btn');
    const breadcrumb = document.getElementById('breadcrumb');
    
    const searchTerm = document.getElementById('search-bar').value.toLowerCase();

    // Build a dynamic N-level tree
    const rootTree = { children: {}, items: [] };
    
    allFiles.forEach(file => {
        let normalizedFile = file.replace(/\\/g, '/');
        let parts = normalizedFile.split('/');
        let fileBaseName = parts.pop(); // Remove the .dump filename
        
        let name = fileBaseName.replace('.dump', '').replace(/\uFFFD/g, "'");
        let baseName = name.trim();
        
        const originalName = getOriginalName(name);
        
        // Path is now directly derived from the file's own directory structure
        let path = parts;
        if (!path || path.length === 0) path = ["Uncategorized"];

        if (searchTerm) {
            if (baseName.toLowerCase().includes(searchTerm)) {
                // Prevent duplicates in search results
                if (!rootTree.items.find(i => i.originalName === originalName && i.file === file)) {
                    rootTree.items.push({ file, name: baseName, originalName, path });
                }
            }
            return;
        }

        // Traverse the tree dynamically
        let currentNode = rootTree;
        path.forEach(segment => {
            if (!currentNode.children[segment]) {
                currentNode.children[segment] = { children: {}, items: [] };
            }
            currentNode = currentNode.children[segment];
        });
        
        // Add item to the leaf node, preventing exact duplicates
        if (!currentNode.items.find(i => i.originalName === originalName && i.file === file)) {
            currentNode.items.push({ file, name: baseName, originalName, path });
        }
    });

    let displayNode = rootTree;

    if (!searchTerm) {
        // Navigate to current path
        for (let segment of currentNavPath) {
            if (displayNode.children[segment]) {
                displayNode = displayNode.children[segment];
            } else {
                break;
            }
        }
    }

    const hasFolders = Object.keys(displayNode.children).length > 0;
    const hasItems = displayNode.items.length > 0;

    if (drillContainer) {
        drillContainer.style.display = hasFolders ? 'grid' : 'none';
        drillContainer.innerHTML = '';
    }
    if (gridContainer) {
        gridContainer.style.display = hasItems ? 'grid' : 'none';
        gridContainer.innerHTML = '';
    }

    if (backBtn) {
        backBtn.style.display = (currentNavPath.length > 0 && !searchTerm) ? 'inline-flex' : 'none';
    }

    if (breadcrumb) {
        breadcrumb.textContent = searchTerm ? 'Results'
            : (currentNavPath.length ? currentNavPath[currentNavPath.length - 1] : 'Library');
    }

    // Render Folders
    if (hasFolders && !searchTerm) {
        const gameLogos = {
            "Spyro's Adventure": "1.png",
            "Giants": "2.png",
            "Swap Force": "3.png",
            "Trap Team": "4.png",
            "SuperChargers": "5.png",
            "Imaginators": "6.png"
        };
        const isRoot = currentNavPath.length === 0;
        const gameOrder = [
            "Spyro's Adventure",
            "Giants",
            "Swap Force",
            "Trap Team",
            "SuperChargers",
            "Imaginators"
        ];

        const folders = Object.keys(displayNode.children).sort((a, b) => {
            if (isRoot) {
                const indexA = gameOrder.indexOf(a);
                const indexB = gameOrder.indexOf(b);
                if (indexA !== -1 && indexB !== -1) return indexA - indexB;
            }
            return a.localeCompare(b);
        });
        
        folders.forEach(folderName => {
            const btn = document.createElement('div');
            btn.className = 'drill-btn';
            
            const logoSrc = isRoot ? gameLogos[folderName] : null;

            if (logoSrc) {
                const img = document.createElement('img');
                img.src = 'assets/logos/' + logoSrc;
                img.alt = folderName;
                btn.appendChild(img);
            } else {
                if (ELEMENT_COLORS[folderName] || folderName === 'Magic Item') {
                    const icon = document.createElement('img');
                    icon.className = 'drill-icon';
                    icon.src = 'assets/elements/' + folderName + '.png';
                    icon.alt = '';
                    btn.appendChild(icon);
                }
                const text = document.createElement('span');
                text.className = 'drill-label';
                text.textContent = folderName;
                btn.appendChild(text);
            }
            
            btn.onclick = () => {
                currentNavPath.push(folderName);
                renderGrid();
            };
            drillContainer.appendChild(btn);
        });
    }

    // Render Items
    if (hasItems) {
        displayNode.items.sort((a, b) => a.name.localeCompare(b.name)).forEach(item => {
            gridContainer.appendChild(createCard(item));
        });
    }
}



function createCard(item) {
    const card = document.createElement('div');
    card.className = 'sky-card';

    const imgContainer = document.createElement('div');
    imgContainer.className = 'circle-img-container';
    
    const color = elementColor(item.file);
    if (color) imgContainer.style.setProperty('--ring-color', color);

    const img = document.createElement('img');
    let imgPath = [...item.path, item.originalName + '.png'].map(encodeURIComponent).join('/');
    img.src = 'assets/SkylandersImages/' + imgPath;
    
    // Swap Force specific logic
    const isTop = item.originalName.endsWith(' Top');
    const isBottom = item.originalName.endsWith(' Bottom');
    const isSF = isTop || isBottom;
    let sfBaseName = item.originalName;
    
    if (isSF) {
        if (isTop) sfBaseName = sfBaseName.replace(' Top', '');
        if (isBottom) sfBaseName = sfBaseName.replace(' Bottom', '');
        const unifiedImageName = sfBaseName.replace(/\s+/g, ''); // e.g. Blast Zone -> BlastZone
        img.src = 'assets/SwapForceImage/' + unifiedImageName + '.png';
    }

    img.onerror = () => { img.src = 'data:image/gif;base64,R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7'; };

    imgContainer.appendChild(img);

    const nameEl = document.createElement('div');
    nameEl.className = 'sky-name';
    // Format name: Add spaces before uppercase letters and remove numbers
    setScrollingName(nameEl, item.name.replace(/([a-z])([A-Z])/g, '$1 $2').replace(/\s*\d+$/, ''));

    // Tap version of dragging this card onto the portal
    const placeBtn = document.createElement('button');
    placeBtn.className = 'card-btn place-btn';
    placeBtn.innerHTML = Icons.svg('place', 18);
    placeBtn.setAttribute('aria-label', 'Place ' + item.name + ' on portal');
    card.appendChild(placeBtn);

    const moreBtn = document.createElement('button');
    moreBtn.className = 'card-btn more-btn';
    moreBtn.innerHTML = Icons.svg('more', 18);
    moreBtn.setAttribute('aria-label', 'More for ' + item.name);
    moreBtn.onclick = () => openCardMenu(item);
    card.appendChild(moreBtn);

    if (isSF) {
        const part = document.createElement('div');
        part.className = 'part-badge';
        part.textContent = isTop ? 'Top' : 'Bottom';
        card.appendChild(part);
    }

    card.appendChild(imgContainer);
    card.appendChild(nameEl);

    const isStatable = item.file.includes('Skylanders') || item.file.includes('Creation Crystal');
    const isTrap = item.file.includes('Trap Team/Trap') || item.file.includes('Special Villain');

    if (isStatable) {
        const statsDiv = document.createElement('div');
        statsDiv.className = 'slot-stats';
        statsDiv.dataset.file = item.file; // Added so it can be updated on sync
        card.appendChild(statsDiv);

        // Load stats asynchronously from local device storage
        StorageManager.getFileBlob(item.file).then(blob => {
            if (blob && window.SkylanderDecoder) {
                const isCrystal = item.file.toLowerCase().includes('crystal') || item.name.toLowerCase().includes('claw');
                window.SkylanderDecoder.decodeStats(blob, isCrystal).then(stats => {
                    if (stats) {
                        statsDiv.innerHTML = statsHtml(stats);
                        if (stats.nickname && stats.nickname.length > 0) {
                            setScrollingName(nameEl, stats.nickname);
                        }
                    }
                }).catch(err => console.error("Failed to decode stats for", item.name, err));
            }
        }).catch(err => console.error("Failed to load blob for", item.name, err));
    } else if (isTrap) {
        // Load villain asynchronously
        StorageManager.getFileBlob(item.file).then(blob => {
            if (blob && window.SkylanderDecoder) {
                window.SkylanderDecoder.decodeVillainId(blob).then(vid => {
                    if (vid > 0) {
                        const villainName = VILLAIN_MAP[vid];
                        if (villainName) {
                            img.src = 'assets/TrappedVillain/' + villainName + '.png';
                            setScrollingName(nameEl, villainName.replace(/([a-z])([A-Z])/g, '$1 $2').replace(/[0-9]/g, ''));
                        } else {
                            console.warn("Unknown Villain ID:", vid, "for file", item.file);
                            img.src = '';
                            setScrollingName(nameEl, 'Unknown (ID ' + vid + ')');
                        }
                    }
                }).catch(err => console.error("Failed to decode trap villain for", item.name, err));
            }
        }).catch(err => console.error("Failed to load trap blob for", item.name, err));
    }

    card.dataset.file = item.file; // Tag the card with the file path for real-time updates
    
    card.item = { file: item.file, name: item.name };
    markArmed(card);
    return card;
}

/* Copy, reset and delete live in a sheet behind each card's More button */
function openCardMenu(item) {
    const isCopy = item.name !== item.originalName;
    const remove = document.getElementById('card-menu-remove');
    document.getElementById('card-menu-title').textContent = item.name;
    remove.textContent = isCopy ? 'Delete this copy' : 'Reset to level 1';
    remove.onclick = () => { closeCardMenu(); showResetOverlay(item.file, item.name, isCopy ? 'delete' : 'reset'); };
    document.getElementById('card-menu-copy').onclick = () => { closeCardMenu(); copyFigure(item); };
    document.getElementById('card-menu').classList.remove('overlay-hidden');
}

function closeCardMenu() {
    document.getElementById('card-menu').classList.add('overlay-hidden');
}

async function copyFigure(item) {
    const suffix = prompt('Name for the copy', 'Copy');
    if (!suffix) return;
    const keepProgress = confirm("Keep this figure's progress?\n\nOK: the copy has the same level and gold\nCancel: the copy starts at level 1");
    await StorageManager.cloneFile([...item.path, item.originalName + '.dump'].join('/'), suffix, keepProgress ? item.file : null);
    allFiles = StorageManager.fileList;
    renderGrid();
}

const slotOf = (file) => slots.findIndex((s) => s.file === file);

async function summonSwapForce(bFile, bName, bImg, tFile, tName, tImg, slot = -1) {
    if (slotOf(bFile) === -1) await summon(bFile, bName, bImg, slot);
    const b = slotOf(bFile);
    if (b === -1) return; // the bottom could not be placed; summon() said why
    if (tFile && activeSlotCount > 1) {
        // small delay to ensure slot locking works smoothly
        await new Promise(r => setTimeout(r, 500));
        await summon(tFile, tName, tImg, bgSwapperOn() ? BG_PARTNER[b] : -1);
        if (slotOf(tFile) !== -1) slots[b].top = tFile;
    }
}

// Update all slot visuals to reflect multi-player ownership
function updateAllSlotLockUI() {
    for (let i = 0; i < activeSlotCount; i++) {
        const slotEl = document.getElementById('slot-' + i);
        if (!slotEl) continue;
        const owner = slotOwners[i];
        const isMine = !owner || owner === deviceId;
        const isOther = owner && owner !== deviceId;

        // Lock indicator element
        let lockEl = document.getElementById('slot-' + i + '-lock');
        if (!lockEl) {
            lockEl = document.createElement('div');
            lockEl.id = 'slot-' + i + '-lock';
            lockEl.className = 'slot-lock';
            lockEl.innerHTML = Icons.svg('lock', 18);
            slotEl.appendChild(lockEl);
        }

        // Show lock only if slot is owned by another player AND not already showing our skylander
        if (isOther && !slots[i].file) {
            lockEl.style.display = 'flex';
            slotEl.style.opacity = '0.45';
            slotEl.style.pointerEvents = 'none';
        } else {
            lockEl.style.display = 'none';
            slotEl.style.opacity = '1';
            slotEl.style.pointerEvents = '';
        }
    }
    updateAmbient();
}

/** Returns whether the phone now has the emulator's copy. */
async function forceManualSync(slotIndex) {
    const slot = slots[slotIndex];
    if (!slot.file) return true;

    while (slot.isSyncing) {
        await new Promise(r => setTimeout(r, 100));
    }
    slot.isSyncing = true;

    try {
        console.log("Final Sync for " + slot.file + " on slot " + slotIndex);
        const res = await fetch(API_BASE + '/download?slot=' + slotIndex);
        if (res.ok) {
            const blob = await res.blob();
            await StorageManager.saveFromServer(slot.file, blob, true);
            return true;
        }
    } catch (e) {
        console.error("Final sync error", e);
    } finally {
        slot.isSyncing = false;
    }
    return false;
}

/** Same chip and figure: the first two blocks (UID, figure ID) match. */
async function sameFigure(a, b) {
    if (a.size !== 1024 || b.size !== 1024) return false;
    const x = new Uint8Array(await a.slice(0, 32).arrayBuffer());
    const y = new Uint8Array(await b.slice(0, 32).arrayBuffer());
    return x.every((v, i) => v === y[i]);
}

// Android pauses timers while the phone is locked; catch up as soon as the app is back.
document.addEventListener('resume', () => {
    slots.slice(0, activeSlotCount).forEach((slot, i) => { if (slot.file) forceManualSync(i); });
});

/** preferSlot: the spot the figure was dropped on; used when it is free. */
async function summon(file, name, imgSrc, preferSlot = -1) {
    if (slots.slice(0, activeSlotCount).some(slot => slot.file === file)) {
        alert('This figure is already on the portal. To place two of the same, make a copy first: open More on its card.');
        return;
    }

    const overlay = document.getElementById('loading-overlay');
    document.getElementById('loading-text').textContent = 'Placing…';
    overlay.classList.add('show');

    try {
        // Swapper Mode: slots 3 and 4 are only for Swap Force halves
        const pickCount = bgSwapperOn() && !swapHalf(file) ? 3 : activeSlotCount;
        const preferOk = preferSlot >= 0 && preferSlot < pickCount && slotIsFree(preferSlot)
            && !(bgSwapperOn() && preferSlot === 2 && swapHalf(file)); // the chest has no spot for the other half
        let targetSlot = activeSlotCount === 1 && slots[0].file ? 0 : (preferOk ? preferSlot : bgPartnerSlot(file));
        if (targetSlot === -1) {
            for (let i = 0; i < pickCount; i++) {
                // Skip slots that are locally in use OR owned by another player
                if (!slots[i].file && (!slotOwners[i] || slotOwners[i] === deviceId)) {
                    targetSlot = i;
                    break;
                }
            }
        }
        
        if (targetSlot === -1) {
            alert('The portal is full. Take a figure off first.');
            overlay.classList.remove('show');
            return;
        }

        if (slots[targetSlot].file) {
            if (slots[targetSlot].syncInterval) {
                clearInterval(slots[targetSlot].syncInterval);
                slots[targetSlot].syncInterval = null;
            }
            await forceManualSync(targetSlot);
        }

        let blob = await StorageManager.getFileBlob(file);

        // If this figure was left on this emulator, its copy there may hold saves the phone missed.
        // shortcut: matches by chip ID + figure ID, so a same-character copy another phone later put
        // in that slot would also match; store a per-phone tag in the dump if that turns up.
        const pc = StorageManager.pcSlotOf(file);
        if (pc && pc.ip === serverIp && (!slotOwners[pc.slot] || slotOwners[pc.slot] === deviceId)) {
            try {
                const r = await fetch(API_BASE + '/download?slot=' + pc.slot, { cache: 'no-store' });
                if (r.ok) {
                    const pcBlob = await r.blob();
                    if (await sameFigure(pcBlob, blob)) {
                        blob = pcBlob;
                        await StorageManager.saveFromServer(file, pcBlob, true);
                    }
                }
            } catch (e) {
                console.warn('Could not check the emulator copy', e);
            }
        }

        // --- ATOMIC CLAIM: prenota lo slot prima di scrivere il file ---
        // Tenta il claim dello slot scelto; se 409, scala al prossimo libero
        let claimRes = await fetch(API_BASE + '/claim?slot=' + targetSlot + '&deviceId=' + encodeURIComponent(deviceId));
        if (claimRes.status === 409) {
            // Trova il prossimo slot libero non occupato da altri
            let fallbackSlot = -1;
            for (let i = 0; i < pickCount; i++) {
                if (i !== targetSlot && !slots[i].file && (!slotOwners[i] || slotOwners[i] === deviceId)) {
                    fallbackSlot = i;
                    break;
                }
            }
            if (fallbackSlot === -1) {
                alert('The other players are using every free spot.');
                overlay.classList.remove('show');
                return;
            }
            targetSlot = fallbackSlot;
            claimRes = await fetch(API_BASE + '/claim?slot=' + targetSlot + '&deviceId=' + encodeURIComponent(deviceId));
        }
        if (!claimRes.ok) {
            alert('Could not reserve a spot on the portal. Try again.');
            overlay.classList.remove('show');
            return;
        }

        const uploadUrl = API_BASE + '/upload?slot=' + targetSlot + '&deviceId=' + encodeURIComponent(deviceId);
        const res = await fetch(uploadUrl, {
            method: 'POST',
            body: blob,
            headers: {
                'Content-Type': 'text/plain'
            }
        });

        // 409: slot taken by another player at the last moment → try next free slot
        if (res.status === 409) {
            let fallbackSlot = -1;
            for (let i = 0; i < pickCount; i++) {
                if (i !== targetSlot && !slots[i].file && (!slotOwners[i] || slotOwners[i] === deviceId)) {
                    fallbackSlot = i;
                    break;
                }
            }
            if (fallbackSlot === -1) {
                alert('The other players are using every free spot.');
                overlay.classList.remove('show');
                return;
            }
            targetSlot = fallbackSlot;
            const retryRes = await fetch(API_BASE + '/upload?slot=' + targetSlot + '&deviceId=' + encodeURIComponent(deviceId), {
                method: 'POST',
                body: blob,
                headers: { 'Content-Type': 'text/plain' }
            });
            if (!retryRes.ok) {
                alert('Could not send ' + name + ' to the emulator. Try again.');
                overlay.classList.remove('show');
                return;
            }
        } else if (!res.ok) {
            alert('Could not send ' + name + ' to the emulator. Try again.');
            overlay.classList.remove('show');
            return;
        }

        if (res.ok || res.status === 409 /* già claimed da noi */) {
            // 409 sull'upload = slot già claimed da questo device = ok procedere col SUMMON
            // Ask the emulator to expose the uploaded figure on its portal.
            const summonUrl = API_BASE + '/?cmd=SUMMON&slot=' + targetSlot + '&file=' + encodeURIComponent('SkylandersDumps/Slot' + targetSlot + '.dump') + '&deviceId=' + encodeURIComponent(deviceId);
            const summonRes = await fetch(summonUrl);
            if (!summonRes.ok) {
                console.warn("Upload succeeded but SUMMON trigger failed.");
            }
            // Mark slot as mine locally
            slotOwners[targetSlot] = deviceId;
            updateAllSlotLockUI();

            slots.forEach((s) => { if (s.top === file) s.top = null; });
            slots[targetSlot].file = file;
            slots[targetSlot].name = name;
            slots[targetSlot].top = null;
            slots[targetSlot].isSyncing = false;

            const slotEl = document.getElementById('slot-' + targetSlot);
            const slotImg = document.getElementById('slot-' + targetSlot + '-img');
            
            // Add Top/Bottom badge if it's a swap force part
            let badge = slotEl.querySelector('.sf-badge');
            if (!badge) {
                badge = document.createElement('div');
                badge.className = 'sf-badge';
                badge.style.display = 'none';
                slotEl.appendChild(badge);
            }
            if (file.includes(' Top.dump') || file.includes(' Top - ')) {
                badge.textContent = 'Top';
                badge.style.display = 'flex';
            } else if (file.includes(' Bottom.dump') || file.includes(' Bottom - ')) {
                badge.textContent = 'Bottom';
                badge.style.display = 'flex';
            } else {
                badge.style.display = 'none';
            }

            slotEl.classList.add('active');
            updateAmbient();
            magicMoment(file, name, targetSlot);
            slotImg.src = imgSrc;
            slotImg.style.display = 'block';

            StorageManager.markPcSlot(file, serverIp, targetSlot);

            slots[targetSlot].syncInterval = setInterval(async () => {
                const slot = slots[targetSlot];
                if (!slot.file || slot.isSyncing) return;
                slot.isSyncing = true;
                try {
                    const r = await fetch(API_BASE + '/download?slot=' + targetSlot, { cache: 'no-store' });
                    if (r.ok) {
                        const b = await r.blob();
                        await StorageManager.saveFromServer(slot.file, b, true);
                        // NFC Portal: write new progress to the real figure if it's on the phone
                        if (window.NfcPortal) NfcPortal.onSlotSynced(slot.file, b);
                        // Decode Stats or Villain
                        const isStatable = slot.file.includes('Skylanders') || slot.file.includes('Creation Crystal') || slot.file.toLowerCase().includes('claw');
                        const isTrap = slot.file.includes('Trap Team/Trap') || slot.file.includes('Special Villain');
                        
                        if (isStatable && window.SkylanderDecoder) {
                            const isCrystal = slot.file.toLowerCase().includes('crystal') || slot.file.toLowerCase().includes('claw');
                            const stats = await window.SkylanderDecoder.decodeStats(b, isCrystal);
                            if (stats) {
                                const statsDiv = document.getElementById('slot-' + targetSlot + '-stats');
                                if (statsDiv) {
                                    statsDiv.style.display = 'flex';
                                    document.getElementById('slot-' + targetSlot + '-lvl').textContent = 'Lv ' + stats.level;
                                    document.getElementById('slot-' + targetSlot + '-gold').textContent = Number(stats.gold).toLocaleString();
                                }
                                
                                // Update the card in the grid without needing to refresh the page
                                const cardStatsDivs = document.querySelectorAll('.slot-stats');
                                cardStatsDivs.forEach(div => {
                                    if (div.dataset.file === slot.file) {
                                        div.innerHTML = statsHtml(stats);
                                    }
                                });
                            }
                        } else if (isTrap && window.SkylanderDecoder) {
                            const vid = await window.SkylanderDecoder.decodeVillainId(b);
                            if (vid !== null) {
                                console.log(`[POLL] Slot ${targetSlot} - Decoded vid: ${vid}`);
                                const villainName = VILLAIN_MAP[vid];
                                const slotImg = document.getElementById('slot-' + targetSlot + '-img');
                                const slotName = document.getElementById('slot-' + targetSlot + '-name');
                                if (villainName) {
                                    if (slotImg) slotImg.src = 'assets/TrappedVillain/' + villainName + '.png';
                                    const displayName = villainName.replace(/([a-z])([A-Z])/g, '$1 $2').replace(/[0-9]/g, '');
                                    setScrollingName(slotName, displayName);
                                    
                                    // Update grid card image if visible
                                    const card = document.querySelector('.sky-card[data-file="' + slot.file.replace(/\\/g, '\\\\') + '"]');
                                    if (card) {
                                        const img = card.querySelector('img');
                                        if (img) img.src = 'assets/TrappedVillain/' + villainName + '.png';
                                        const nameEl = card.querySelector('.sky-name');
                                        setScrollingName(nameEl, displayName);
                                    }
                                } else {
                                    if (slotImg) slotImg.src = '';
                                    setScrollingName(slotName, 'Unknown (ID ' + vid + ')');
                                    
                                    const card = document.querySelector('.sky-card[data-file="' + slot.file.replace(/\\/g, '\\\\') + '"]');
                                    if (card) {
                                        const img = card.querySelector('img');
                                        if (img) img.src = '';
                                        const nameEl = card.querySelector('.sky-name');
                                        setScrollingName(nameEl, 'Unknown (ID ' + vid + ')');
                                    }
                                }
                            }
                        }
                    }
                } catch (e) { 
                } finally {
                    slot.isSyncing = false;
                }
            }, 5000);
        } else {
            alert('Could not send ' + name + ' to the emulator. Try again.');
        }
    } catch (err) {
        alert('Lost the connection to the emulator. Check that the game is still running.');
    } finally {
        setTimeout(() => overlay.classList.remove('show'), 500);
    }
}

async function clearSlot(slotIndex) {
    if (slotIndex < 0 || slotIndex >= activeSlotCount) return;
    const slotEl = document.getElementById('slot-' + slotIndex);
    if (!slotEl.classList.contains('active')) return;

    const slot = slots[slotIndex];
    if (slot.file) {
        document.getElementById('loading-overlay').classList.add('show');
        document.getElementById('loading-text').textContent = 'Removing…';
        
        if (slot.syncInterval) {
            clearInterval(slot.syncInterval);
            slot.syncInterval = null;
        }
        await forceManualSync(slotIndex);
        slot.file = null;
    }

    try {
        await fetch(API_BASE + '/?cmd=CLEAR&slot=' + slotIndex + '&deviceId=' + encodeURIComponent(deviceId));
        slotOwners[slotIndex] = '';
        updateAllSlotLockUI();
        slotEl.classList.remove('active');
        updateAmbient();
        document.getElementById('slot-' + slotIndex + '-img').style.display = 'none';
        const statsDiv = document.getElementById('slot-' + slotIndex + '-stats');
        if (statsDiv) statsDiv.style.display = 'none';
        const badge = slotEl.querySelector('.sf-badge');
        if (badge) badge.style.display = 'none';
    } catch (err) {
        console.error(err);
    } finally {
        document.getElementById('loading-overlay').classList.remove('show');
    }
}

async function disconnect() {
    document.getElementById('loading-overlay').classList.add('show');
    document.getElementById('loading-text').textContent = 'Saving…';

    for (let i = 0; i < activeSlotCount; i++) {
        if (slots[i].syncInterval) clearInterval(slots[i].syncInterval);
    }

    await Promise.all(
        slots.slice(0, activeSlotCount).map((slot, index) => slot.file ? forceManualSync(index) : Promise.resolve())
    );

    if (window.NfcPortal) NfcPortal.stop();
    localStorage.removeItem('serverIp');
    window.location.href = 'index.html';
}

/* Portal layout: where each emulator slot sits on the drawn portal, as [x %, y px] */
function layoutPortal() {
    const row = (count, step, y) => Array.from({ length: count }, (_, i) => [50 + (i - (count - 1) / 2) * step, y]);
    const n = activeSlotCount;
    let spots;
    if (bgSwapperOn()) spots = [[31, 68], [69, 68], [50, 20], [12, 68], [88, 68]];
    else if (isBattlegrounds() && n === 3) spots = [[22, 60], [78, 60], [50, 60]];
    else if (n === 1) spots = [[50, 40]];
    else if (n <= 4) spots = row(n, 21, 64);
    else spots = [...row(Math.floor(n / 2), 20, 16), ...row(Math.ceil(n / 2), 18, 104)];
    const container = document.getElementById('slots-container');
    container.classList.toggle('single-slot', n === 1);
    container.classList.toggle('swapper', bgSwapperOn());
    slots.forEach((_, i) => {
        const wrapper = document.getElementById('slot-' + i).closest('.slot-wrapper');
        wrapper.style.display = i < n ? '' : 'none';
        if (!spots[i]) return;
        wrapper.style.left = spots[i][0] + '%';
        wrapper.style.top = spots[i][1] + 'px';
    });
}

/* The portal: a ring of stone blocks around a carved floor, seen from slightly above.
   Drawn in a 520 x 240 box; on a phone its left and right ends run off the screen. */
const PORTAL = { cx: 260, outer: [256, 104, 110], inner: [226, 88, 106], wall: 24, blocks: 26 };

function drawPortal() {
    const { cx, outer, inner, wall, blocks } = PORTAL;
    const at = ([rx, ry, cy], a, dy = 0) => [cx + rx * Math.cos(a), cy + ry * Math.sin(a) + dy].map((v) => v.toFixed(1)).join(' ');
    const arc = ([rx, ry], sweep) => `A ${rx} ${ry} 0 0 ${sweep} `;
    const jitter = (i) => Math.sin(i * 12.9898) * 0.3; // hand-cut: no two blocks the same width, same every time
    const angle = (i) => ((i % blocks + jitter(i % blocks)) / blocks + (i === blocks ? 1 : 0)) * 2 * Math.PI;
    let walls = '', tops = '', seams = '';
    for (let i = 0; i < blocks; i++) {
        const a = angle(i), b = angle(i + 1);
        const tone = 1 + (i * 7) % 4;
        tops += `<path class="stone-${tone}" d="M ${at(outer, a)} ${arc(outer, 1)}${at(outer, b)} L ${at(inner, b)} ${arc(inner, 0)}${at(inner, a)} Z"/>`;
        const front = Math.sin((a + b) / 2) > 0;
        if (front) walls += `<path class="wall-${tone}" d="M ${at(outer, a)} ${arc(outer, 1)}${at(outer, b)} L ${at(outer, b, wall)} ${arc(outer, 0)}${at(outer, a, wall)} Z"/>`;
        const x = cx + outer[0] * Math.cos(a), y = outer[2] + outer[1] * Math.sin(a);
        seams += `<path class="seam" data-x="${x.toFixed(0)}" data-y="${y.toFixed(0)}" d="M ${at(inner, a)} L ${at(outer, a)}${Math.sin(a) > 0.05 ? ' L ' + at(outer, a, wall) : ''}"/>`;
        const mid = (a + b) / 2;
        seams += `<path class="seam groove" data-x="${(cx + inner[0] * Math.cos(mid)).toFixed(0)}" data-y="${(inner[2] + inner[1] * Math.sin(mid)).toFixed(0)}" d="M ${at(inner, a)} ${arc(inner, 1)}${at(inner, b)}"/>`;
    }
    const ring = (k) => `<ellipse class="carving" cx="${cx}" cy="${inner[2]}" rx="${inner[0] * k}" ry="${inner[1] * k}"/>`;
    document.getElementById('portal-base').innerHTML = `<svg viewBox="0 0 520 240" preserveAspectRatio="none" aria-hidden="true">
        ${walls}<ellipse class="floor" cx="${cx}" cy="${inner[2]}" rx="${inner[0]}" ry="${inner[1]}"/>${ring(0.92)}${ring(0.5)}${tops}${seams}</svg>`;
}

/** Each seam takes the element color of the figure nearest to it. */
function lightSeams() {
    const lights = slots.flatMap((s, i) => {
        const color = i < activeSlotCount && s.file && elementColor(s.file);
        const spot = document.getElementById('slot-' + i).closest('.slot-wrapper').style;
        return color ? [{ color, x: 60 + parseFloat(spot.left) * 4, y: parseFloat(spot.top) + 24 }] : [];
    });
    document.querySelectorAll('#portal-base .seam').forEach((seam) => {
        const away = (l) => Math.hypot(l.x - seam.dataset.x, l.y - seam.dataset.y);
        seam.style.stroke = lights.length ? lights.reduce((a, b) => (away(b) < away(a) ? b : a)).color : '';
    });
}

/* Placing figures: every drag ends in one of these, and so does its tap version */
// One change at a time (drops, the x buttons, NFC), so two figures can't pick the same slot
let portalQueue = Promise.resolve();

function changePortal(action) {
    const done = portalQueue.then(action);
    portalQueue = done.catch((e) => console.error(e));
    return done;
}

async function placeFigure(fig, slot) {
    if (!await make3dsRoom(fig, slot)) return;
    if (swapHalf(fig.file) !== 'Bottom') return summon(fig.file, fig.name, fig.img, slot);
    // A bottom brings its own top along, unless that top is already in use
    const topName = getOriginalName(fig.name).replace(' Bottom', ' Top');
    const topFile = allFiles.find(f => getOriginalName(f.replace('.dump', '').replace(/\uFFFD/g, "'").trim()) === topName && !f.includes(' - '));
    const topOnPortal = !!topFile && slotOf(topFile) !== -1;
    await summonSwapForce(fig.file, fig.name, fig.img, topOnPortal ? null : topFile, topName, fig.img, slot);
    const b = slotOf(fig.file);
    if (b !== -1 && topOnPortal && !slots.some((s) => s.file && s.top === topFile)) slots[b].top = topFile;
}

/** The 3DS portal's two spots hold one Swap Force figure, so a new figure replaces what is there,
    unless it was dropped on the free spot. A top never replaces anything by itself.
    False when something there could not be saved, so nothing may change. */
async function make3dsRoom(fig, slot) {
    if (serverInfo.portal !== 'skylanders-3ds' || activeSlotCount !== 2) return true;
    const half = swapHalf(fig.file);
    if (half === 'Top' || slotOf(fig.file) !== -1) return true;
    if (!half && slot !== -1 && slotIsFree(slot)) return true;
    const ownTop = (s) => half && swapHalf(s.file) === 'Top' && s.name.replace(' Top', ' Bottom') === fig.name;
    const leaving = [0, 1].filter((i) => slots[i].file && !ownTop(slots[i]));
    for (const i of leaving) {
        if (!await forceManualSync(i)) {
            alert('Could not save ' + slots[i].name + ', so nothing was changed. Try again.');
            return false;
        }
    }
    for (const i of leaving) await clearSlot(i);
    return true;
}

async function pairSwapForce(top, bottom) {
    const bottomSlot = slotOf(bottom.file);
    const topSlot = slotOf(top.file);
    let oldTopSlot = -1;
    if (bottomSlot !== -1) {
        const partner = bgSwapperOn() ? BG_PARTNER[bottomSlot] : undefined;
        if (partner !== undefined && slots[partner].file) oldTopSlot = partner;
        else if (slots[bottomSlot].top) oldTopSlot = slotOf(slots[bottomSlot].top);
    }
    if (topSlot !== -1 && topSlot === oldTopSlot) return showToast('These two are already paired');
    const leaving = [oldTopSlot, topSlot].filter((i) => i !== -1);
    // The new top may take the old one's slot and overwrite its copy there, so save first or don't pair
    for (const i of leaving) {
        if (!await forceManualSync(i)) return alert('Could not save ' + slots[i].name + ', so nothing was changed. Try again.');
    }
    for (const i of leaving) await clearSlot(i);
    await summonSwapForce(bottom.file, bottom.name, bottom.img, top.file, top.name, top.img);
}

const isPair = (top, bottom) => activeSlotCount > 1 && swapHalf(top.file) === 'Top' && swapHalf(bottom.file) === 'Bottom';

const cardFigure = (card) => ({ ...card.item, img: card.querySelector('.circle-img-container img').src, slot: -1 });
const slotFigure = (i) => ({ file: slots[i].file, name: slots[i].name, img: document.getElementById('slot-' + i + '-img').src, slot: i });

function slotAt(el) {
    const slot = el.closest('.slot-wrapper')?.querySelector('.slot');
    return slot ? Number(slot.id.slice(5)) : -1;
}

/** What letting go of fig over el does: { label, el, run }, or null for nothing. */
function dropAction(fig, el) {
    if (!el || el.closest('#loading-overlay, #nfc-overlay')) return null; // something covered the screen mid-drag
    const onPortal = el.closest('#portal-container');
    const slot = slotAt(el);
    if (fig.slot !== -1 && !onPortal) {
        return { label: 'Remove', el: null, run: async () => { if (slots[fig.slot].file === fig.file) await clearSlot(fig.slot); } };
    }

    const card = el.closest('.sky-card');
    const under = card ? cardFigure(card) : (slot !== -1 && slots[slot].file ? slotFigure(slot) : null);
    if (under && isPair(fig, under)) {
        return { label: 'Pair', el: card || document.getElementById('slot-' + slot), run: () => pairSwapForce(fig, under) };
    }
    if (fig.slot !== -1 || !onPortal) return null;
    return {
        label: 'Place',
        el: slot !== -1 && slotIsFree(slot) ? document.getElementById('slot-' + slot) : onPortal,
        run: () => placeFigure(fig, slot)
    };
}

/* Drag and drop. In the scrolling collection a touch has to hold still for a moment to
   pick a figure up; on the portal, or with a mouse, it lifts as soon as it moves. */
const DRAG_HOLD_MS = 200;
const DRAG_SLOP = 8;
let drag = null;

function liftFigure() {
    clearTimeout(drag.timer);
    drag.ghost = document.createElement('div');
    drag.ghost.className = 'drag-ghost';
    drag.ghost.innerHTML = '<img alt=""><span></span>';
    drag.ghost.querySelector('img').src = drag.fig.img;
    document.body.appendChild(drag.ghost);
    drag.source.classList.add('drag-source');
    moveFigure();
}

function moveFigure() {
    drag.ghost.style.transform = `translate(${drag.x}px, ${drag.y}px)`;
    const action = dropAction(drag.fig, document.elementFromPoint(drag.x, drag.y));
    drag.ghost.querySelector('span').textContent = action ? action.label : '';
    if (drag.over !== (action && action.el)) {
        drag.over?.classList.remove('drop-target');
        drag.over = action && action.el;
        drag.over?.classList.add('drop-target');
    }
}

function endDrag() {
    if (!drag) return;
    clearTimeout(drag.timer);
    drag.ghost?.remove();
    drag.over?.classList.remove('drop-target');
    drag.source.classList.remove('drag-source');
    drag = null;
}

document.addEventListener('pointerdown', (e) => {
    if (drag) return endDrag(); // a second finger calls the drag off
    if (!e.isPrimary || e.button !== 0 || e.target.closest('button')) return;
    const card = e.target.closest('.sky-card');
    const slot = slotAt(e.target);
    if (!card && (slot === -1 || !slots[slot].file)) return;
    drag = {
        id: e.pointerId,
        fig: card ? cardFigure(card) : slotFigure(slot),
        source: card || document.getElementById('slot-' + slot),
        x: e.clientX, y: e.clientY, startX: e.clientX, startY: e.clientY,
        needsHold: !!card && e.pointerType !== 'mouse',
        ghost: null, over: null
    };
    if (drag.needsHold) drag.timer = setTimeout(liftFigure, DRAG_HOLD_MS);
});

document.addEventListener('pointermove', (e) => {
    if (!drag || e.pointerId !== drag.id) return;
    drag.x = e.clientX;
    drag.y = e.clientY;
    if (drag.ghost) return moveFigure();
    if (Math.hypot(drag.x - drag.startX, drag.y - drag.startY) < DRAG_SLOP) return;
    if (drag.needsHold) endDrag(); // moved before the hold: it's a scroll
    else liftFigure();
});

document.addEventListener('pointerup', (e) => {
    if (!drag || e.pointerId !== drag.id) return;
    const action = drag.ghost && dropAction(drag.fig, document.elementFromPoint(e.clientX, e.clientY));
    endDrag();
    if (action) changePortal(action.run);
});
document.addEventListener('pointercancel', endDrag);

// Once a figure is lifted, the browser must not turn the same touch into a scroll or a long-press menu
document.addEventListener('touchmove', (e) => { if (drag && drag.ghost) e.preventDefault(); }, { passive: false });
document.addEventListener('contextmenu', (e) => { if (e.target.closest('.sky-card, .slot')) e.preventDefault(); });
document.addEventListener('dragstart', (e) => e.preventDefault());

/* Tap version. A top is armed first, then goes to the bottom or portal spot tapped next. */
let armedTop = null;

function armTop(fig) {
    armedTop = fig;
    document.querySelectorAll('.sky-card').forEach(markArmed);
}

function markArmed(card) {
    const armed = !!armedTop && armedTop.file === card.item.file;
    card.classList.toggle('armed', armed);
    if (swapHalf(card.item.file) === 'Top') card.querySelector('.place-btn').setAttribute('aria-pressed', String(armed));
}

document.addEventListener('keydown', (e) => {
    if ((e.key !== 'Enter' && e.key !== ' ') || !e.target.matches('.slot')) return;
    e.preventDefault();
    e.target.click();
});

document.addEventListener('click', (e) => {
    const card = e.target.closest('.sky-card');
    const onPortal = e.target.closest('#slots-container');
    const button = e.target.closest('button');
    if ((!card && !onPortal) || (button && !button.matches('.place-btn'))) return;

    if (armedTop) {
        const top = armedTop;
        if (card && card.item.file === top.file) return armTop(null);
        const action = allFiles.includes(top.file) && dropAction({ ...top, slot: -1 }, e.target);
        if (!action && !button) return showToast('Tap a bottom half, or a spot on the portal');
        armTop(null);
        if (action) return changePortal(action.run);
    }
    if (!card) return;
    if (!button) return showToast('Hold a figure, then drag it onto the portal');
    const fig = cardFigure(card);
    if (swapHalf(fig.file) === 'Top' && activeSlotCount > 1) {
        armTop(fig);
        return showToast('Now tap a bottom half, or a spot on the portal');
    }
    changePortal(() => placeFigure(fig, -1));
});

/* Reset Overlay Logic */
let resetTimeout = null;
let resetInterval = null;
let currentResetTarget = null;
let currentHoldAction = 'reset';

function showResetOverlay(itemFile, itemName, action = 'reset') {
    currentResetTarget = itemFile;
    currentHoldAction = action;
    
    if (action === 'delete') {
        document.getElementById('reset-title').textContent = "Delete " + itemName + "?";
        document.getElementById('reset-hold-btn').querySelector('span').textContent = "Hold to delete";
    } else {
        document.getElementById('reset-title').textContent = "Reset " + itemName + " to level 1?";
        document.getElementById('reset-hold-btn').querySelector('span').textContent = "Hold to reset";
    }
    
    document.getElementById('reset-progress').style.width = '0%';
    document.getElementById('reset-overlay').classList.remove('overlay-hidden');
}

function hideResetOverlay() {
    document.getElementById('reset-overlay').classList.add('overlay-hidden');
    currentResetTarget = null;
    clearResetTimers();
    document.getElementById('reset-progress').style.width = '0%';
}

function clearResetTimers() {
    if (resetTimeout) clearTimeout(resetTimeout);
    if (resetInterval) clearInterval(resetInterval);
    resetTimeout = null;
    resetInterval = null;
}

async function executeSafeReset(itemFile) {
    try {
        for (let i = 0; i < activeSlotCount; i++) {
            if (slots[i] && slots[i].file === itemFile) {
                await clearSlot(i);
            }
        }
        await StorageManager.resetFile(itemFile);
        showToast('Reset to level 1');
        renderGrid();
    } catch (err) {
        alert('Could not reset this figure. Its original data is missing.');
    }
}

document.addEventListener('DOMContentLoaded', () => {
    const holdBtn = document.getElementById('reset-hold-btn');
    const cancelBtn = document.getElementById('reset-cancel-btn');

    if (holdBtn) {
        holdBtn.addEventListener('mousedown', startResetHold);
        holdBtn.addEventListener('touchstart', startResetHold, {passive: false});
        holdBtn.addEventListener('mouseup', stopResetHold);
        holdBtn.addEventListener('mouseleave', stopResetHold);
        holdBtn.addEventListener('touchend', stopResetHold);
    }
    if (cancelBtn) {
        cancelBtn.addEventListener('click', hideResetOverlay);
    }
});

function startResetHold(e) {
    if (e.type === 'touchstart') e.preventDefault();
    if (!currentResetTarget) return;
    
    clearResetTimers();
    
    let progress = 0;
    const progressEl = document.getElementById('reset-progress');
    progressEl.style.transition = 'none';
    progressEl.style.width = '0%';
    
    const DURATION = 10000; // 10 seconds
    const INTERVAL = 50;
    const step = (INTERVAL / DURATION) * 100;
    
    resetInterval = setInterval(() => {
        progress += step;
        if (progress > 100) progress = 100;
        progressEl.style.width = progress + '%';
    }, INTERVAL);
    
    resetTimeout = setTimeout(async () => {
        clearResetTimers();
        const target = currentResetTarget;
        const action = currentHoldAction;
        hideResetOverlay();
        document.getElementById('loading-overlay').classList.add('show');
        
        if (action === 'delete') {
            document.getElementById('loading-text').textContent = 'Deleting…';
            for (let i = 0; i < activeSlotCount; i++) {
                if (slots[i] && slots[i].file === target) {
                    await clearSlot(i);
                }
            }
            await StorageManager.deleteClone(target);
            allFiles = StorageManager.fileList;
            renderGrid();
            showToast('Copy deleted');
        } else {
            document.getElementById('loading-text').textContent = 'Resetting…';
            await executeSafeReset(target);
        }
        
        document.getElementById('loading-overlay').classList.remove('show');
    }, DURATION);
}

function stopResetHold() {
    if (resetTimeout || resetInterval) {
        clearResetTimers();
        const progressEl = document.getElementById('reset-progress');
        progressEl.style.transition = 'width 0.3s ease-out';
        progressEl.style.width = '0%';
    }
}

/* Battlegrounds Manager */
function swapHalf(file) {
    if (file.includes(' Top.dump') || file.includes(' Top - ')) return 'Top';
    if (file.includes(' Bottom.dump') || file.includes(' Bottom - ')) return 'Bottom';
    return null;
}

const slotIsFree = (i) => !slots[i].file && (!slotOwners[i] || slotOwners[i] === deviceId);

// Swapper Mode: a half goes next to the opposite half already on slot 0 or 1 (0<->3, 1<->4). -1 = no preference.
function bgPartnerSlot(file) {
    const half = swapHalf(file);
    if (!bgSwapperOn() || !half) return -1;
    for (const [a, b] of [[0, 3], [1, 4], [3, 0], [4, 1]]) {
        const other = slots[a].file && swapHalf(slots[a].file);
        if (other && other !== half && slotIsFree(b)) return b;
    }
    return -1;
}

const BG_PARTNER = { 0: 3, 1: 4, 3: 0, 4: 1 };

const BG_CAPTIONS = ['1', '2', 'Chest', 'Half of 1', 'Half of 2'];

function setupBattlegrounds() {
    document.body.classList.add('battlegrounds');
    document.getElementById('breadcrumb-container').classList.add('has-badge');
    document.getElementById('bg-badge').style.display = '';
    document.getElementById('bg-trophy-btn').style.display = '';
    const swapperBtn = document.getElementById('bg-swapper-btn');
    if (Number.isInteger(serverInfo.swapperSlotCount) && serverInfo.swapperSlotCount > 3) swapperBtn.style.display = '';
    swapperBtn.setAttribute('aria-pressed', String(bgSwapperOn()));
    BG_CAPTIONS.forEach((text, i) => {
        const wrapper = document.getElementById('slot-' + i)?.closest('.slot-wrapper');
        if (!wrapper) return;
        const caption = document.createElement('div');
        caption.className = 'slot-caption';
        caption.textContent = text;
        wrapper.insertBefore(caption, wrapper.querySelector('.slot-stats'));
    });
    pollAchievements();
    setInterval(pollAchievements, 15000);
}

async function toggleSwapperMode() {
    const turningOn = !bgSwapperOn();
    if (!turningOn) {
        const halves = [3, 4].filter(i => slots[i].file);
        if (halves.length && !confirm('Turning Swapper Mode off also takes the other halves off the portal. Continue?')) return;
        for (const i of halves) await clearSlot(i);
    }
    bgSwapperMode = turningOn;
    localStorage.setItem('bgSwapperMode', turningOn ? '1' : '0');
    activeSlotCount = turningOn ? serverInfo.swapperSlotCount : serverInfo.slotCount;
    layoutPortal();
    document.getElementById('bg-swapper-btn').setAttribute('aria-pressed', String(turningOn));
    updateAllSlotLockUI();
    updateAmbient();
    showToast('Swapper Mode ' + (turningOn ? 'on' : 'off'));
}

function showToast(text) {
    if ([...document.querySelectorAll('.toast')].some((t) => t.textContent === text)) return;
    const el = document.createElement('div');
    el.className = 'toast';
    el.setAttribute('role', 'status');
    el.textContent = text;
    document.body.appendChild(el);
    setTimeout(() => { el.style.opacity = '0'; }, 3000);
    setTimeout(() => el.remove(), 3400);
}

let achDone = null; // id -> done, from the last poll
let achTimer = null;

async function fetchAchievements() {
    const r = await fetch(API_BASE + '/achievements', { cache: 'no-store' });
    if (!r.ok) throw new Error('HTTP ' + r.status);
    const list = (await r.json()).achievements || [];
    // Toast only for ones that flip during this session, not those already earned at the first poll
    if (achDone) list.forEach(a => { if (a.done && achDone[a.id] === false) showToast('Achievement earned: ' + a.title); });
    achDone = {};
    list.forEach(a => { achDone[a.id] = !!a.done; });
    return list;
}

function pollAchievements() {
    fetchAchievements().catch(() => {});
}

function renderAchievements(list) {
    const body = document.getElementById('ach-body');
    const div = (cls, text) => {
        const el = document.createElement('div');
        el.className = cls;
        if (text != null) el.textContent = text;
        return el;
    };
    const top = body.scrollTop;
    body.innerHTML = '';
    const count = div('ach-count', list.filter(a => a.done).length + ' of ' + list.length + ' earned');
    body.appendChild(count);
    const groups = {};
    list.forEach(a => (groups[a.group || 'Other'] = groups[a.group || 'Other'] || []).push(a));
    Object.keys(groups).forEach(group => {
        body.appendChild(div('ach-group', group));
        groups[group].forEach(a => {
            const pct = Math.max(0, Math.min(100, Number(a.pct) || 0));
            const item = div('ach-item' + (a.done ? ' done' : ''));
            item.appendChild(div('ach-title', a.title));
            item.appendChild(div('ach-desc', a.description));
            const bar = div('ach-bar');
            bar.setAttribute('role', 'progressbar');
            bar.setAttribute('aria-label', a.title);
            bar.setAttribute('aria-valuemin', '0');
            bar.setAttribute('aria-valuemax', '100');
            bar.setAttribute('aria-valuenow', String(Math.round(pct)));
            const fill = div('');
            fill.style.width = pct + '%';
            bar.appendChild(fill);
            item.appendChild(bar);
            if (a.done && a.when) item.appendChild(div('ach-when', 'Earned ' + a.when));
            body.appendChild(item);
        });
    });
    body.scrollTop = top;
}

async function refreshAchievements() {
    try {
        renderAchievements(await fetchAchievements());
    } catch (e) {
        const body = document.getElementById('ach-body');
        body.innerHTML = '';
        const msg = document.createElement('p');
        msg.className = 'ach-error';
        msg.textContent = 'Could not load achievements from the Battlegrounds Manager. Retrying…';
        body.appendChild(msg);
    }
}

function openAchievements() {
    document.getElementById('ach-modal').classList.remove('overlay-hidden');
    refreshAchievements();
    if (!achTimer) achTimer = setInterval(refreshAchievements, 3000);
}

function closeAchievements() {
    document.getElementById('ach-modal').classList.add('overlay-hidden');
    clearInterval(achTimer);
    achTimer = null;
}
