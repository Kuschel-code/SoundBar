// Looks at the devices the PC reports and proposes what to use where (first start, "analyze this PC").
// Pure functions without DOM so they can be tested.

const OUT_RANK = { speakers: 0, headphones: 1, headset: 1, line: 2, spdif: 3, digital: 3, display: 4 };
const IN_RANK = { microphone: 0, headset: 1, line: 2, handset: 3 };

// Prefer the platform's device list and skip virtual endpoints and duplicate Windows APIs.
const hardware = (devices, dir) => devices.filter((d) => d.dir === dir && ['wasapi', 'coreaudio', 'alsa'].includes(d.api) && !d.virtual);

const byRank = (list, rank) => [...list].sort((a, b) => (rank[a.kind] ?? 9) - (rank[b.kind] ?? 9));

export function suggest(devices) {
  const outs = hardware(devices, 'out');
  const ins = hardware(devices, 'in');
  // A1: what Windows uses, unless that is a virtual device (e.g. another mixer) – then the best real output.
  const a1 = outs.find((d) => d.default) || byRank(outs, OUT_RANK)[0] || null;
  // A2: headphones or a headset that is not A1.
  const a2 = outs.find((d) => d !== a1 && (d.kind === 'headphones' || d.kind === 'headset')) || null;
  // Microphone: the Windows default input if it is real, else the best real input.
  const mic = ins.find((d) => d.default) || byRank(ins, IN_RANK)[0] || null;
  return { a1, a2, mic, outputs: outs, inputs: ins };
}

// "Speakers (Realtek) · USB" style description of one device; labels come from the caller (translated).
export function describeDevice(d, kindLabel, busLabel) {
  const parts = [d.name];
  const kind = kindLabel(d.kind);
  const bus = busLabel(d.bus);
  if (kind) parts.push(kind);
  if (bus) parts.push(bus);
  return parts.join(' · ');
}
