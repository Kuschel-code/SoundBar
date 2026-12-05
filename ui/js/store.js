// Mirror of the engine's parameter values. Controls read from here and write through set();
// change events from the engine (other clients, MIDI, scenes) update the mirror and notify watchers.

export class ParamStore {
  constructor(conn) {
    this.conn = conn;
    this.values = new Map();
    this.watchers = new Map();  // key → Set(fn)
    this.any = new Set();
    conn.onEvent((ev) => {
      if (ev.ev === 'changed') this.apply(ev.path, ev.value);
    });
  }

  async load(patterns) {
    const r = await this.conn.request('get', { paths: patterns });
    if (r.values) for (const [k, v] of Object.entries(r.values)) this.apply(k, v);
    return r;
  }

  async subscribe(patterns) {
    return this.conn.request('subscribe', { paths: patterns, maxRateHz: 60 });
  }

  get(key, fallback = undefined) {
    return this.values.has(key) ? this.values.get(key) : fallback;
  }

  apply(key, value) {
    const known = this.values.has(key);
    const same = known && this.values.get(key) === value;
    this.values.set(key, value);
    const set = this.watchers.get(key);
    if (set) for (const fn of set) fn(value, key);
    // "any" watchers see real changes only (not values loaded for the first time or repeated).
    if (known && !same) for (const fn of this.any) fn(value, key);
  }

  // Optimistic: the control shows the new value at once; the engine's reply carries the validated value.
  async set(key, value) {
    this.apply(key, value);
    const r = await this.conn.request('set', { path: key, value });
    if (r.ok) this.apply(r.path, r.value);
    return r;
  }

  watch(key, fn) {
    if (!this.watchers.has(key)) this.watchers.set(key, new Set());
    this.watchers.get(key).add(fn);
    if (this.values.has(key)) fn(this.values.get(key), key);
    return () => this.watchers.get(key)?.delete(fn);
  }

  watchAll(fn) { this.any.add(fn); return () => this.any.delete(fn); }
}
