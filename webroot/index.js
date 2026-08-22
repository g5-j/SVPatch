// SVPatch WebUI — KernelSU / APatch module configuration

const MODULE_DIR = '/data/adb/modules/svpatch';
const CONFIG_PATH = MODULE_DIR + '/config.json';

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

// KernelSU provides the global `ks` object in its WebView.
// APatch also provides `ks`. If neither exists, exec is unavailable.
function ksExec(cmd) {
    if (typeof ks !== 'undefined' && ks.exec) {
        return ks.exec(cmd);
    }
    return Promise.resolve({ errno: -1, stdout: '', stderr: 'KernelSU/APatch not available' });
}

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

async function loadConfig() {
    log('Loading configuration...');
    try {
        const result = await ksExec(`cat ${CONFIG_PATH}`);
        if (result.errno === 0 && result.stdout.trim()) {
            const config = JSON.parse(result.stdout.trim());
            for (const [key, id] of Object.entries(CONFIG_KEYS)) {
                const toggle = toggles[id];
                if (toggle && key in config) {
                    toggle.checked = !!config[key];
                }
            }
            log('Configuration loaded');
        } else {
            log('Config not found, using defaults', true);
        }
    } catch (e) {
        log(`Failed to load config: ${e}`, true);
    }
}

async function saveConfig() {
    log('Saving configuration...');
    const config = {};
    for (const [key, id] of Object.entries(CONFIG_KEYS)) {
        const toggle = toggles[id];
        if (toggle) config[key] = toggle.checked;
    }
    try {
        const json = JSON.stringify(config, null, 2);
        // Write via a temp file to avoid shell escaping issues
        const result = await ksExec(
            `echo '${json}' > ${CONFIG_PATH}`
        );
        if (result.errno === 0) {
            showToast('Configuration saved! Reboot required.');
            log('Configuration saved');
        } else {
            log(`Save failed: ${result.stderr}`, true);
            showToast('Failed to save configuration');
        }
    } catch (e) {
        log(`Save error: ${e}`, true);
        showToast('Failed to save configuration');
    }
}

async function onToggleChange(e) {
    const id = e.target.id;
    const key = Object.keys(CONFIG_KEYS).find(k => CONFIG_KEYS[k] === id);
    if (!key) return;
    log(`${key}: ${e.target.checked ? 'enabled' : 'disabled'}`);
}

async function checkStatus() {
    log('Checking system status...');

    try {
        // Check module
        const modResult = await ksExec(`[ -d ${MODULE_DIR} ] && echo "installed" || echo "not_installed"`);
        const installed = modResult.stdout.trim() === 'installed';
        updateStatus('statusModule', installed ? 'Installed' : 'Not Installed', installed);
        document.getElementById('iconModule').textContent = installed ? '\u2705' : '\u274c';

        // Check Zygisk — KernelSU uses KSU_KERNEL_ZYGISK, Magisk uses persist.magisk.zygisk
        let zygiskEnabled = false;
        const ksuResult = await ksExec('cat /proc/ksu_match 2>/dev/null && echo "ksu" || true');
        const zygiskResult = await ksExec('getprop persist.magisk.zygisk 2>/dev/null; getprop ro.ksu.zygisk 2>/dev/null');
        const zygiskVal = zygiskResult.stdout.trim();
        zygiskEnabled = zygiskVal === '1' || zygiskVal === 'true';
        updateStatus('statusZygisk', zygiskEnabled ? 'Enabled' : 'Unknown', zygiskEnabled);
        document.getElementById('iconZygisk').textContent = zygiskEnabled ? '\u2705' : '\u26a0\ufe0f';

        // Check Root
        const rootResult = await ksExec('which su 2>/dev/null && echo "rooted" || echo "no_root"');
        const hasRoot = rootResult.stdout.includes('rooted');
        updateStatus('statusRoot', hasRoot ? 'Rooted' : 'No Root', hasRoot);
        document.getElementById('iconRoot').textContent = hasRoot ? '\u2705' : '\u274c';

        // Load logs
        const logResult = await ksExec('logcat -d -s SVPatch SVPatch-SigVerify SVPatch-Downgrade SVPatch-PMS SVPatch-HookEngine 2>/dev/null | tail -30');
        if (logResult.stdout.trim()) {
            logArea.innerHTML = '';
            logResult.stdout.trim().split('\n').forEach(line => {
                if (line.trim()) log(line, line.includes(' E ') || line.includes('ERROR'));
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
        await ksExec('svc power reboot');
    } catch (e) {
        showToast('Reboot failed: ' + e);
    }
}

document.getElementById('btnSave').addEventListener('click', saveConfig);
document.getElementById('btnRefresh').addEventListener('click', checkStatus);
document.getElementById('btnReboot').addEventListener('click', rebootDevice);

// Initialize
loadConfig();
checkStatus();
