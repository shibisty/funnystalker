import { VERSION } from './lib/util.js';
window.helperVersion = VERSION;
document.addEventListener('load', () => { document.getElementById('ext').textContent = 'ext ok ' + VERSION; });
