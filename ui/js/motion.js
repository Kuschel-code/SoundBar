// Short, interruptible reveals. Callers update the live content before starting the animation.
const reveals = new WeakMap();

export function motionEnabled() {
  return document.documentElement.dataset.motion !== 'off' && !window.matchMedia('(prefers-reduced-motion: reduce)').matches;
}

export function reveal(element, offset = 4) {
  reveals.get(element)?.cancel();
  if (!motionEnabled() || !element.animate) return;
  const animation = element.animate([
    { opacity: 0.6, translate: `0 ${offset}px` },
    { opacity: 1, translate: 'none' },
  ], { duration: 180, easing: 'cubic-bezier(.22, 1, .36, 1)' });
  reveals.set(element, animation);
}
