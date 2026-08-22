// SVPatch WebUI - KernelSU only (uses kernelsu JS library)

const CONFIG_KEYS = {
    bypass_signature_verification: 'feat_sig_verify',
    allow_downgrade: 'feat_downgrade',
    bypass_digest_check: 'feat_digest',
    use_previous_signatures: 'feat_prev_sig',
    disable_verification_agent: 'feat_verify_agent',
    bypass_permission_signature_check: 'feat_perm_sig'
};

const toggles = {};
const logArea = document.getElementById('logArea');
const toastEl = document.getElementById('toast');

let kernelsu = null;

// Initialize toggles
Object.values(CONFIG_KEYS).forEach(id => {
    const el = document.getElementById(id);
    if (el) {
        toggles[id] = el;
        el.addEventListener('change', onToggleChange);
    }
});

function showToast(msg) {
    toastEl.textContent = msg;
    toastEl.classList.add('show');
    setTimeout(() => toastEl.classList.remove('show'), 3000);
}

function log(msg, isError = false) {
    const line = document.createElement('div');
    line.className = 'log-line' + (isError ? ' error' : '');
    line.textContent = `[${new Date().toLocaleTimeString()}] ${msg}`;
    logArea.insertBefore(line, logArea.firstChild);
    while (logArea.children.length > 50) logArea.removeChild(logArea.lastChild);
}

async function initKernelsu() {
    try {
        // Import kernelsu library (provided by KernelSU WebView)
        const mod = await import('https://mui.kernelsu.org/kernelsu.js');
        kernelsu = mod;
        log('KernelSU API loaded');
    } catch (e) {
        log('Warning: kernelsu library not available', true);
    }
}

async function exec(cmd) {
    if (kernelsu) {
        try {
            return await kernelsu.exec(cmd);
        } catch (e) {
            return { errno: -1, stdout: '', stderr: e.message };
        }
    }
    return { errno: -1, stdout: '', stderr: 'kernelsu not available' };
}

async function loadConfig() {
    log('Loading configuration...');
    if (!kernelsu) return;
    
    for (const [key, id] of Object.entries(CONFIG_KEYS)) {
        const toggle = toggles[id];
        if (!toggle) continue;
        try {
            const result = await exec(`ksud module config get ${key}`);
            if (result.errno === 0 && result.stdout.trim()) {
                toggle.checked = result.stdout.trim() === 'true' || result.stdout.trim() === '1';
            }
        } catch (e) {
            log(`Failed to load ${key}: ${e}`, true);
        }
    }
}

async function saveConfig() {
    log('Saving configuration...');
    if (!kernelsu) return;
    
    let success = true;
    for (const [key, id] of Object.entries(CONFIG_KEYS)) {
        const toggle = toggles[id];
        if (!toggle) continue;
        try {
            const result = await exec(`ksud module config set ${key} ${toggle.checked ? 'true' : 'false'}`);
            if (result.errno !== 0) {
                log(`Failed to save ${key}: ${result.stderr}`, true);
                success = false;
            }
        } catch (e) {
            log(`Error saving ${key}: ${e}`, true);
            success = false;
        }
    }
    if (success) {
        showToast('Configuration saved! Reboot required.');
        log('Configuration saved successfully');
    } else {
        showToast('Some settings failed to save');
    }
}

async function onToggleChange(e) {
    const id = e.target.id;
    const key = Object.keys(CONFIG_KEYS).find(k => CONFIG_KEYS[k] === id);
    if (!key || !kernelsu) return;
    try {
        await exec(`ksud module config set ${key} ${e.target.checked ? 'true' : 'false'}`);
        log(`${key}: ${e.target.checked ? 'enabled' : 'disabled'}`);
    } catch (err) {
        log(`Failed to update ${key}: ${err}`, true);
        e.target.checked = !e.target.checked;
    }
}

async function checkStatus() {
    log('Checking system status...');
    if (!kernelsu) return;
    
    try {
        // Check module
        const modResult = await exec('ls /data/adb/modules/svpatch 2>/dev/null || ls /data/adb/ksu/modules/svpatch 2>/dev/null && echo "installed" || echo "not_installed"');
        const installed = modResult.stdout.includes('installed');
        updateStatus('statusModule', installed ? 'Installed' : 'Not Installed', installed);
        document.getElementById('iconModule').textContent = installed ? '✅' : '❌';

        // Check Zygisk
        const zygiskResult = await exec('getprop persist.magisk.zygisk 2>/dev/null || echo "unknown"');
        const zygiskEnabled = zygiskResult.stdout.trim() === '1';
        updateStatus('statusZygisk', zygiskEnabled ? 'Enabled' : 'Disabled', zygiskEnabled);
        document.getElementById('iconZygisk').textContent = zygiskEnabled ? '✅' : '⚠️';

        // Check Root
        const rootResult = await exec('which su 2>/dev/null && echo "rooted" || echo "no_root"');
        const hasRoot = rootResult.stdout.includes('rooted');
        updateStatus('statusRoot', hasRoot ? 'Rooted' : 'No Root', hasRoot);
        document.getElementById('iconRoot').textContent = hasRoot ? '✅' : '❌';

        // Load logs
        const logResult = await exec('logcat -d -s SVPatch SVPatch-SigVerify SVPatch-Downgrade SVPatch-PMS 2>/dev/null | tail -30');
        if (logResult.stdout.trim()) {
            logArea.innerHTML = '';
            logResult.stdout.trim().split('\n').forEach(line => {
                if (line.trim()) log(line, line.includes('E/') || line.includes('ERROR'));
            });
        }
    } catch (e) {
        log(`Status check failed: ${e}`, true);
    }
}

function updateStatus(id, text, ok) {
    const el = document.getElementById(id);
    if (el) {
        el.textContent = text;
        el.className = 'status-value ' + (ok ? 'ok' : 'error');
    }
}

async function rebootDevice() {
    if (!confirm('Reboot device now?')) return;
    try {
        await exec('reboot');
    } catch (e) {
        showToast('Reboot failed: ' + e);
    }
}

function showToast(msg) {
    toastEl.textContent = msg;
    toastEl.classList.add('show');
    setTimeout(() => toastEl.classList.remove('show'), 3000);
}

document.getElementById('btnSave').addEventListener('click', saveConfig);
document.getElementById('btnRefresh').addEventListener('click', checkStatus);
document.getElementById('btnReboot').addEventListener('click', rebootDevice);

// Initialize
initKernelsu().then(() => {
    checkStatus();
    loadConfig();
    setInterval(checkStatus, 10000);
});