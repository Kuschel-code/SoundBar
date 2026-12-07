// Themes from the approved design (docs/design): warm grays, one accent, signal colors only with meaning.

const THEMES = {
  dark: { bg: '#121110', panel: '#181715', raised: '#201E1B', hover: '#25231F', line: '#2E2B27', line2: '#3E3B35', text: '#ECE8E1', text2: '#B3ADA4', text3: '#8E887E', ok: '#5CC08A', warn: '#E0B050', clip: '#E5674F', mute: '#E06A55', 'on-mute': '#14110D', solo: '#E0B050', 'on-solo': '#14110D', 'meter-bg': '#0B0A09', 'on-accent': '#0E1014' },
  light: { bg: '#EFECE6', panel: '#F8F6F2', raised: '#FFFFFF', hover: '#ECE8E1', line: '#DCD7CF', line2: '#C6C0B6', text: '#1C1A17', text2: '#4F4A43', text3: '#6A645B', ok: '#2E8B57', warn: '#B7791F', clip: '#C0392B', mute: '#C2412D', 'on-mute': '#FFFFFF', solo: '#D49A1A', 'on-solo': '#1C1A17', 'meter-bg': '#DDD8D0', 'on-accent': '#FFFFFF' },
  contrast: { bg: '#000000', panel: '#0A0A0A', raised: '#161616', hover: '#242424', line: '#8A8A8A', line2: '#B5B5B5', text: '#FFFFFF', text2: '#F0F0F0', text3: '#D0D0D0', ok: '#3DFF8A', warn: '#FFD23D', clip: '#FF5A4A', mute: '#FF6B57', 'on-mute': '#000000', solo: '#FFD23D', 'on-solo': '#000000', 'meter-bg': '#1C1C1C', 'on-accent': '#000000' },
};

function rgb(hex) {
  const m = /^#?([0-9a-f]{6})$/i.exec(hex || '');
  const n = m ? parseInt(m[1], 16) : 0x7fa7e8;
  return [(n >> 16) & 255, (n >> 8) & 255, n & 255];
}

export function applyTheme(store) {
  const name = store.get('ui.theme', 'dark');
  const base = THEMES[name] || THEMES.dark;
  const accent = store.get('ui.accent', '#7FA7E8') || '#7FA7E8';
  const root = document.documentElement;
  for (const [k, v] of Object.entries(base)) root.style.setProperty('--' + k, v);
  root.style.setProperty('--accent', accent);
  root.style.setProperty('--accent-tint', `rgba(${rgb(accent).join(',')},${name === 'light' ? 0.14 : 0.18})`);
  root.style.setProperty('--scale', String((Number(store.get('ui.scale', 100)) || 100) / 100));
  root.dataset.theme = name;
  root.dataset.motion = store.get('ui.animations', true) === false ? 'off' : 'on';
  root.dataset.density = store.get('ui.density', 'compact');
  root.dataset.design = store.get('ui.console_design', 'strips');
}
