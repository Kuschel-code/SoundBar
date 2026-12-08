#!/usr/bin/env gjs
// Native Linux window using the system GTK3 and WebKitGTK 4.1.
imports.gi.versions.Gtk = '3.0';
imports.gi.versions.WebKit2 = '4.1';
const { Gtk, WebKit2, GLib } = imports.gi;
const { toString } = imports.byteArray;
const { exit } = imports.system;

if (ARGV[0] === '--check') exit(WebKit2.get_major_version() === 2 ? 0 : 1);
if (ARGV.length !== 1 || !Gtk.init_check(null)[0]) exit(2);
const state = ARGV[0];
const read = (file) => JSON.parse(toString(GLib.file_get_contents(`${state}/${file}`)[1]));
const { port, token } = read('control.json');
if (!Number.isInteger(port) || port < 1 || port > 65535 || !/^[a-f0-9]{64}$/.test(token)) exit(2);
const origin = `http://127.0.0.1:${port}/`;
const context = WebKit2.WebContext.new_ephemeral();
const view = WebKit2.WebView.new_with_context(context);
const window = new Gtk.Window({ title: 'SoundBar' });
let geometry = {};
try { geometry = read('window.json'); } catch { /* No window size has been saved yet. */ }
const monitor = window.get_screen().get_primary_monitor();
const screen = window.get_screen().get_monitor_workarea(Math.max(0, monitor));
const dimension = (value, fallback, max) => Math.max(460, Math.min(Number.isInteger(value) ? value : fallback, max));
window.set_default_size(dimension(geometry.width, 1220, screen.width), dimension(geometry.height, 780, screen.height));
window.set_size_request(560, 420);
if (geometry.maximized) window.maximize();
window.add(view);
window.connect('destroy', () => Gtk.main_quit());
window.connect('delete-event', () => {
    const [width, height] = window.get_size();
    try { GLib.file_set_contents(`${state}/window.json`, JSON.stringify({ width, height, maximized: window.is_maximized })); }
    catch (e) { printerr(String(e)); }
    return false;
});
view.connect('decide-policy', (_view, decision, type) => {
    if (type !== WebKit2.PolicyDecisionType.NAVIGATION_ACTION && type !== WebKit2.PolicyDecisionType.NEW_WINDOW_ACTION) return false;
    const navigation = decision.get_navigation_action();
    const uri = navigation.get_request().get_uri();
    if (type === WebKit2.PolicyDecisionType.NAVIGATION_ACTION && uri.startsWith(origin)) return false;
    decision.ignore();
    if (navigation.get_navigation_type() === WebKit2.NavigationType.LINK_CLICKED && uri.startsWith('https://')) {
        try { Gtk.show_uri_on_window(window, uri, Gtk.get_current_event_time()); } catch (e) { printerr(String(e)); }
    }
    return true;
});
const manager = view.get_user_content_manager();
manager.connect('script-message-received::soundbar', (_manager, msg) => {
    if (!view.get_uri()?.startsWith(origin)) return;
    const command = msg.get_js_value().to_string();
    const folder = command === 'pick-folder';
    if (!folder && command !== 'pick-file') return;
    const chooser = new Gtk.FileChooserNative({ transient_for: window, modal: true,
        action: folder ? Gtk.FileChooserAction.SELECT_FOLDER : Gtk.FileChooserAction.OPEN });
    chooser.connect('response', (_chooser, result) => {
        const path = result === Gtk.ResponseType.ACCEPT ? chooser.get_filename() || '' : '';
        const script = `window.sbNativeResult?.(${JSON.stringify(folder ? 'folder' : 'file')},${JSON.stringify(path)})`;
        view.run_javascript(script, null, null);
        chooser.destroy();
    });
    chooser.show();
});
manager.register_script_message_handler('soundbar');
view.load_uri(`${origin}?desktop=1&welcome=1&token=${token}`);
window.show_all();
Gtk.main();
