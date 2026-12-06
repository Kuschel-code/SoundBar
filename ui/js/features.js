// Which optional apps are installed (the engine lists them in "status"; the App Manager page keeps the list current).

export const hasApp = (ctx, id) => (ctx.status?.apps || []).includes(id);

export function setInstalledApps(ctx, apps) {
  if (!ctx.status) ctx.status = {};
  ctx.status.apps = apps.filter((a) => (a.state === 'installed' || a.state === 'update') && a.enabled !== false).map((a) => a.id);
}
