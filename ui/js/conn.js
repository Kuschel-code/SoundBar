// WebSocket connection to the engine (control protocol, architecture.md 7.2).
// Requests carry an id; replies resolve the matching promise; events ("ev") go to listeners.

export class Connection {
  constructor(url) {
    this.url = url;
    this.ws = null;
    this.nextId = 1;
    this.pending = new Map();
    this.listeners = new Set();
    this.stateListeners = new Set();
    this.state = 'connecting';
    this.retry = 0;
    this.closed = false;
  }

  connect() {
    this.setState('connecting');
    const ws = new WebSocket(this.url);
    this.ws = ws;
    ws.onopen = () => {
      this.retry = 0;
      this.setState('open');
    };
    ws.onmessage = (e) => {
      let msg;
      try { msg = JSON.parse(e.data); } catch { return; }
      if (msg.ev) {
        for (const l of this.listeners) l(msg);
        return;
      }
      const p = this.pending.get(msg.id);
      if (p) {
        this.pending.delete(msg.id);
        p.resolve(msg);
      }
    };
    ws.onclose = () => {
      for (const p of this.pending.values()) p.resolve({ ok: false, error: 'disconnected' });
      this.pending.clear();
      if (this.closed) return;
      this.setState('closed');
      const delay = Math.min(5000, 250 * 2 ** this.retry++);
      setTimeout(() => this.connect(), delay);
    };
  }

  close() {
    this.closed = true;
    if (this.ws) this.ws.close();
  }

  setState(s) {
    this.state = s;
    for (const l of this.stateListeners) l(s);
  }

  onEvent(fn) { this.listeners.add(fn); return () => this.listeners.delete(fn); }
  onState(fn) { this.stateListeners.add(fn); fn(this.state); return () => this.stateListeners.delete(fn); }

  request(op, params = {}) {
    if (!this.ws || this.ws.readyState !== WebSocket.OPEN) return Promise.resolve({ ok: false, error: 'not connected' });
    const id = this.nextId++;
    return new Promise((resolve) => {
      this.pending.set(id, { resolve });
      this.ws.send(JSON.stringify({ id, op, ...params }));
    });
  }
}
