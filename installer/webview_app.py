"""The installer window drawn in a web view: python -m installer.webview_app

The same front end as installer/gui.py (the form, the run, the result) with the page in installer/web/ drawn by the
system's web engine through pywebview: WebView2 on Windows, WebKitGTK on Linux. Decisions stay in guilogic.py; this
file holds the bridge the page calls (Api) and pushes the run's state to the page. The look follows DESIGN.md.

When pywebview or its engine is missing (the Linux AppImage's Python has no PyGObject, a Windows without the WebView2
runtime) or TOTK_INSTALLER_UI=tk is set, the Tk window of installer/gui.py opens with the same arguments.

    --lang CODE        window language (default: the display language)
    --root DIR         the release folder or repository checkout (default: the one holding this package)
    --rebuild DIR      rebuild the install folder DIR for its mods (totk starts this, build-cache/rebuild.txt)
    --launch DIR       open on the launch screen of the install folder DIR: Play, or Update when a newer setup is out
    --cheats ARGS      run tools/cheats_fetch.py ARGS without a window (the game's Cheats tab)
"""
import argparse
import json
import os
import runpy
import subprocess
import sys
import threading
import time
from pathlib import Path

from . import ini
from . import kingdom_update
from . import layout as layouts
from . import recent
from . import screens
from .events import GAME_EXE
from .guilogic import (PENDING, RUNNING, UI_LANGUAGE_LABELS, UI_LANGUAGES, Catalog, Form, Model,
                       Process, amount, default_game_language, describe_event, fsr_default, parse_line,
                       windows_ui_language)

WEB = Path(__file__).resolve().parent / 'web'
PUSH_S = 0.12          # the page gets the run's state at most this often
UI_ENV = 'TOTK_INSTALLER_UI'
CHEATS_TOOL = 'cheats_fetch.py'


def open_file_types(kind):
    """File filters for pywebview.create_file_dialog: exactly one 'label (*.ext;...)' per entry (webview.util.parse_file_type).

    ui.type_game and ui.type_keys in the catalogs already carry '(NSP, ...)' or '(*.keys)'; appending another
    ' (*.nsp;...)' leaves two parenthesis groups and the parser raises, so OPEN dialogs never open (FOLDER fields work).
    """
    if kind == 'keys':
        return ('Keys (*.keys;*.KEYS)', 'All files (*)')
    return ('Game files (*.nsp;*.xci;*.nsz;*.xcz;*.NSP;*.XCI;*.NSZ;*.XCZ)', 'All files (*)')


def load_webview():
    """The pywebview module when it and a web engine can draw here, else None (the Tk window opens instead)."""
    if os.environ.get(UI_ENV, '').lower() == 'tk':
        return None
    try:
        import webview
    except ImportError:
        return None
    if sys.platform.startswith('linux'):
        try:
            import gi  # noqa: F401
        except ImportError:
            # The AppImage's Python has no PyGObject; the system's works when it was built for the same Python
            # version. Its folders go last on sys.path, so nothing of the system shadows the bundled packages.
            tag = f'python{sys.version_info.major}.{sys.version_info.minor}'
            for folder in (f'/usr/lib64/{tag}/site-packages', f'/usr/lib/{tag}/site-packages',
                           '/usr/lib/python3/dist-packages'):
                if Path(folder, 'gi').is_dir() and folder not in sys.path:
                    sys.path.append(folder)
        try:
            import gi
            gi.require_version('Gtk', '3.0')
            gi.require_version('WebKit2', '4.1')
            from gi.repository import Gtk, WebKit2  # noqa: F401
        except (ImportError, ValueError):
            return None
    return webview


def game_exe(dest):
    return Path(dest) / ('totk.exe' if os.name == 'nt' else 'totk')


class Api:
    """What the page calls through window.pywebview.api. pywebview exposes every public attribute, so the state lives
    in underscore names."""

    def __init__(self, ui_lang, layout, rebuild=None, launch=None):
        self._layout = layout
        self._cat = Catalog(ui_lang)
        self._rebuild = rebuild
        self._launch = launch
        self._window = None
        self._model = Model()
        self._process = None
        self._closing = False
        self._log = []               # events and raw lines of the run, rendered in the window language
        self._lock = threading.Lock()
        self._recorded = {}          # base/update prefilled from the recorded ones, by field
        self._release = None         # the newest release on GitHub once checked (kingdom_update.Release)
        self._cheats = None          # the running cheats_fetch.py search, a Popen

    # ---- page start -----------------------------------------------------------------------------------------------

    def init(self):
        """Everything the page needs to draw its first screen."""
        last = {} if self._rebuild else recent.load()
        self._recorded = {n: last[n] for n in ('base', 'update') if n in last}
        form = {n: last.get(n, '') for n in ('base', 'update', 'keys', 'firmware', 'dest')}
        if self._rebuild:
            form['dest'] = str(self._rebuild)
        elif self._launch:
            form['dest'] = str(self._launch)
        form['lang'] = default_game_language(self._cat.lang)
        form['dlss'] = True
        form['fsr'] = fsr_default(screens.windows_adapter_names())
        screen = 'rebuild' if self._rebuild else 'launch' if self._launch else 'form'
        return {'screen': screen, 'release': self._layout.release, 'form': form, 'platform': sys.platform,
                **self._texts()}

    def _texts(self):
        """The window texts with their {name} placeholders kept: the page fills the ones it knows (app.js t). Only
        {game_exe}, which every message may use, is filled here."""
        cat = self._cat
        ids = set(cat.english) | set(cat.texts)
        raw = {i: (cat.texts.get(i) or cat.english.get(i)).replace('{game_exe}', GAME_EXE)
               for i in ids if i.startswith(('ui.', 'web.', 'step.'))}
        return {'ui_lang': cat.lang, 'ui_languages': [[c, UI_LANGUAGE_LABELS[c]] for c in UI_LANGUAGES],
                'game_languages': [[c, cat('lang.' + c)] for c in ini.LANGUAGES], 'texts': raw}

    def set_language(self, code):
        self._cat.set_language(code)
        out = self._texts()
        with self._lock:
            out['log'] = [self._describe(e) for e in self._log]
            out['run'] = self._snapshot()
        return out

    # ---- form -----------------------------------------------------------------------------------------------------

    def _form(self, data):
        return Form(base=str(data.get('base', '')), update=str(data.get('update', '')), keys=str(data.get('keys', '')),
                    firmware=str(data.get('firmware', '')), lang=str(data.get('lang', '')),
                    dest=str(data.get('dest', '')), dlss=bool(data.get('dlss')), fsr=bool(data.get('fsr')))

    def check(self, data, touched=()):
        """The form's status: update mode, the recorded language and the prefilled paths to keep (gui.py
        match_prefill: base/update stay only while the chosen install recorded the same file)."""
        form = self._form(data)
        state = form.installed_state()
        keep = {}
        for name, value in self._recorded.items():
            if name in touched:
                continue
            ok = True
            if state is not None:
                known = (state.get('inputs') or {}).get(name)
                try:
                    ok = (isinstance(known, dict) and Path(value).name == known.get('name')
                          and Path(value).stat().st_size == known.get('size'))
                except (OSError, ValueError):
                    ok = False
            keep[name] = value if ok else ''
        recorded = ini.canonical_language(state.get('lang')) if state else None
        return {'update_mode': state is not None, 'hint': self._cat('ui.update_mode') if state else '',
                'lang': recorded if recorded in ini.LANGUAGES else None, 'prefill': keep,
                'installed': bool(form.dest.strip()) and game_exe(form.dest.strip()).is_file()}

    def pick(self, kind):
        """A file or folder dialog for a form field; '' when cancelled."""
        import webview
        if kind in ('firmware', 'dest'):
            got = self._window.create_file_dialog(webview.FileDialog.FOLDER, allow_multiple=False)
        else:
            got = self._window.create_file_dialog(webview.FileDialog.OPEN, allow_multiple=False,
                                                  file_types=open_file_types(kind))
        if not got:
            return ''
        return os.path.normpath(got[0] if isinstance(got, (list, tuple)) else got)

    # ---- run ------------------------------------------------------------------------------------------------------

    def start(self, data):
        """Starts the CLI on the form; returns the problems instead when the form is not complete."""
        form = self._form(data)
        problems = form.problems()
        if problems:
            return {'ok': False, 'ids': problems, 'problems': [self._cat(p) for p in problems]}
        if self._process is not None:
            return {'ok': False, 'ids': [], 'problems': []}
        recent.save(form.dest, {name: getattr(form, name) for name in recent.SOURCES})
        layout = self._layout
        # in a repository the Python running this window: the tools' embeddable Python there has no ._pth entry for
        # the repository, so `-m installer` would not find the package
        python = Path(sys.executable) if layout.dev else layout.python
        command = form.command(python, root=layout.root if layout.dev else None)
        with self._lock:
            self._model = Model()
            self._model.dest = form.dest.strip()
            self._log = []
        self._process = Process(command, cwd=layout.root, helper_python=layout.python)
        threading.Thread(target=self._pump, daemon=True).start()
        return {'ok': True}

    def _pump(self):
        """Reads the CLI's lines into the model and pushes the state to the page until the process ends."""
        process = self._process
        pushed = 0.0
        fresh = []
        while True:
            try:
                while True:
                    line = process.lines.get(timeout=PUSH_S)
                    fresh += self._feed(line)
                    if time.monotonic() - pushed > PUSH_S:
                        break
            except Exception:
                pass
            code = process.poll()
            if code is not None:
                break
            if time.monotonic() - pushed >= PUSH_S:
                self._push('kingdom.run', {'run': self._snapshot(), 'log': fresh})
                fresh, pushed = [], time.monotonic()
        with self._lock:
            self._model.finish(code)
        self._process = None
        self._push('kingdom.run', {'run': self._snapshot(), 'log': fresh})
        if self._closing:
            self._window.destroy()
            return
        if self._rebuild and self._model.result == 'ok':
            self.play()
            return
        self._push('kingdom.finish', self._finish())

    def _feed(self, line):
        event = parse_line(line)
        with self._lock:
            if event is None:
                text = line.rstrip()
                if not text.strip():
                    return []
                self._log.append(text)
                return [text]
            self._model.apply(event)
            self._log.append(event)
            text = self._describe(event)
        return [text] if text else []

    def _describe(self, entry):
        return entry if isinstance(entry, str) else describe_event(self._cat, entry)

    def _snapshot(self):
        m, cat = self._model, self._cat
        steps = [{'id': s, 'label': cat('step.' + s), 'state': m.states.get(s, PENDING)} for s in m.steps]
        if m.current and m.phase:
            phase = cat(f'phase.{m.current}.{m.phase}')
            if m.total:
                phase += '  ' + amount(cat, m.done, m.total, m.unit)
        elif m.current:
            phase = cat('step.' + m.current)
        else:
            phase = ''
        mode = m.mode if m.mode in ('install', 'resume', 'update') else 'install'
        done = sum(1 for s in steps if s['state'] not in (PENDING, RUNNING))
        return {'header': cat('ui.running_' + mode), 'steps': steps, 'phase': phase, 'fraction': m.fraction(),
                'overall': done / max(1, len(steps)), 'space': m.need_text(cat),
                'warnings': [cat(i, **p) for i, p in m.warnings], 'running': self._process is not None}

    def _finish(self):
        m, cat = self._model, self._cat
        result = m.result or 'ok'
        if result == 'ok':
            text = cat('ui.done_text', dest=m.dest)
        elif result == 'cancelled':
            text = cat('ui.cancelled_text')
        else:
            err = m.error or ('ui.process_died', {'code': m.exit_code}, None)
            text = cat(err[0], **err[1])
            if m.log_path:
                text += '\n\n' + cat('ui.log_file', path=m.log_path)
        dest = Path(m.dest or '.')
        return {'result': result, 'title': cat('ui.result_' + result), 'text': text, 'dest': m.dest,
                'steps': [{'id': s, 'label': cat('step.' + s), 'state': m.states.get(s, PENDING)} for s in m.steps],
                'can_open': dest.is_dir(), 'can_play': game_exe(dest).is_file(), 'rebuild': bool(self._rebuild)}

    def cancel(self):
        if self._process:
            self._process.cancel()
        return True

    def running(self):
        return self._process is not None

    # ---- after the run --------------------------------------------------------------------------------------------

    def open_folder(self, dest=None):
        dest = dest or self._model.dest
        if dest and Path(dest).is_dir():
            open_path(dest)

    def open_url(self, url):
        if isinstance(url, str) and url.startswith('https://'):
            open_path(url)

    def play(self, dest=None):
        """Starts the game of the install folder and closes the window."""
        dest = Path(dest or self._model.dest or (self._rebuild or self._launch or '.'))
        exe = game_exe(dest)
        if exe.is_file():
            flags = subprocess.DETACHED_PROCESS if os.name == 'nt' else 0
            subprocess.Popen([str(exe)], cwd=str(dest), creationflags=flags, close_fds=True,
                             start_new_session=os.name != 'nt')
        self._window.destroy()

    def close(self):
        self._window.destroy()

    def confirm_close(self):
        """The page's answer to "cancel the build and close?": the window closes once the CLI has stopped."""
        self._closing = True
        self.cancel()

    def _on_closing(self):
        if self._process is None:
            return True
        self._push('kingdom.askClose', {})
        return False

    # ---- updates (kingdom_update.py) ------------------------------------------------------------------------------

    def check_update(self):
        """The newest release on GitHub against this setup; the page shows the update chip and the launch screen's
        Update button from it. Never raises; offline or KINGDOM_NO_UPDATE_CHECK=1 reports up to date."""
        self._release = kingdom_update.latest_release()
        dest = self._launch or self._rebuild
        state = Form(dest=str(dest)).installed_state() if dest else None
        mode = kingdom_update.choose_mode(self._layout.release, self._release, state, dest and game_exe(dest).is_file())
        info = {'mode': mode, 'current': self._layout.release, 'built': (state or {}).get('release'),
                'can_apply': kingdom_update.can_apply(self._layout)}
        if self._release:
            info.update(latest=self._release.tag, url=self._release.page, notes=self._release.notes[:4000])
        return info

    def apply_update(self):
        """Downloads the newer setup and starts it; the page gets kingdom.updateProgress while it downloads."""
        if not self._release:
            return {'ok': False, 'error': self._cat('web.update_none')}

        def progress(done, total):
            self._push('kingdom.updateProgress', {'done': done, 'total': total})

        try:
            started = kingdom_update.apply(self._layout, self._release, progress,
                                           args=['--launch', str(self._launch)] if self._launch else [])
        except kingdom_update.UpdateError as e:
            return {'ok': False, 'error': self._cat(e.id, **e.params)}
        if started:
            self._window.destroy()
        return {'ok': True}

    # ---- community cheats (tools/cheats_fetch.py) -----------------------------------------------------------------

    def cheats_search(self, query='', dest=''):
        """Searches GitHub for Atmosphere cheat files of the build id installed in dest (1.4.3 without one); the
        results come back as a kingdom.cheats event."""
        if self._cheats and self._cheats.poll() is None:
            return False
        tool = self._layout.tools / CHEATS_TOOL
        cmd = [str(self._layout.python if not self._layout.dev else sys.executable), str(tool), 'search', '--json']
        if query:
            cmd += ['--query', str(query)[:80]]
        if dest and Path(str(dest)).is_dir():
            cmd += ['--dest', str(dest)]
        self._cheats = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, stdin=subprocess.DEVNULL,
                                        creationflags=0x08000000 if os.name == 'nt' else 0)
        threading.Thread(target=self._cheats_read, args=(self._cheats,), daemon=True).start()
        return True

    def _cheats_read(self, proc):
        out, _ = proc.communicate()
        try:
            data = json.loads(out.decode('utf-8', errors='replace') or '{}')
        except ValueError:
            data = {'error': 'bad_output'}
        self._push('kingdom.cheats', data)

    def cheats_install(self, item, dest):
        """Installs one search result into the install folder's mods/; dest is the form's install folder."""
        if not dest or not game_exe(dest).is_file():
            return {'ok': False, 'error': self._cat('web.cheats_need_install')}
        tool = self._layout.tools / CHEATS_TOOL
        cmd = [str(self._layout.python if not self._layout.dev else sys.executable), str(tool), 'install', '--json',
               '--dest', str(dest), '--source', json.dumps(item)]
        r = subprocess.run(cmd, capture_output=True, stdin=subprocess.DEVNULL, timeout=120,
                           creationflags=0x08000000 if os.name == 'nt' else 0)
        try:
            return json.loads(r.stdout.decode('utf-8', errors='replace') or '{}')
        except ValueError:
            return {'ok': False, 'error': 'bad_output'}

    # ---- page push ------------------------------------------------------------------------------------------------

    def _push(self, fn, data):
        window = self._window
        if window is None:
            return
        # ASCII only: pywebview passes the script through eval("..."), whose escaping leaves U+2028 and other line
        # separators raw, and cheat names from GitHub hold any character
        try:
            window.evaluate_js(f'{fn}({json.dumps(data)})')
        except Exception:
            pass   # the window closed under the call


def open_path(target):
    """Opens a folder or an https URL with the desktop's handler. In the container of kingdom-setup.sh no file manager
    or browser runs: the script opens what lands in KINGDOM_OPEN_FIFO on the host."""
    fifo = os.environ.get('KINGDOM_OPEN_FIFO')
    if os.name == 'nt':
        os.startfile(target)
    elif fifo and Path(fifo).exists():
        with open(fifo, 'w', encoding='utf-8') as f:
            f.write(f'{target}\n')
    else:
        subprocess.Popen(['xdg-open', target], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                         start_new_session=True)


def run_cheats_tool(argv):
    """[--root DIR] --cheats ARGS: tools/cheats_fetch.py ARGS, without a window. The game's Cheats tab starts it through
    build-cache/rebuild.txt with --rebuild DEST swapped for --cheats ... (runtime/cheats.c cheats_find_start), so it
    runs wherever the rebuild does: the release's Python, the build kit's, or the AppImage file."""
    k = argv.index('--cheats')
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', type=Path)
    args, _ = ap.parse_known_args(argv[:k])
    tool = runpy.run_path(str(layouts.find(args.root).tools / CHEATS_TOOL), run_name='cheats_fetch')
    return tool['main'](argv[k + 1:])


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if '--cheats' in argv:
        return run_cheats_tool(argv)
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--lang', choices=UI_LANGUAGES)
    ap.add_argument('--root', type=Path)
    ap.add_argument('--rebuild', type=Path)
    ap.add_argument('--launch', type=Path)
    ap.add_argument('--debug', action='store_true', help='open the web inspector')
    args, rest = ap.parse_known_args(argv)
    webview = load_webview()
    if webview is None or rest:
        # the Tk window: it has no launch screen (it opens on the form of that folder) and takes --selftest/--shots
        from . import gui
        tk_args = list(rest)
        for name in ('lang', 'root', 'rebuild'):
            if getattr(args, name):
                tk_args += [f'--{name}', str(getattr(args, name))]
        return gui.main(tk_args)
    layout = layouts.find(args.root)
    # resolved now: the game starts the build kit's rebuild with the install folder as '.' and the working folder
    rebuild = args.rebuild.resolve() if args.rebuild else None
    launch = args.launch.resolve() if args.launch else None
    api = Api(args.lang or windows_ui_language(), layout, rebuild=rebuild, launch=launch)
    window = webview.create_window(api._cat('ui.title'), url=str(WEB / 'index.html'), js_api=api, width=1040,
                                   height=760, min_size=(860, 620), background_color='#0a1210', text_select=False)
    api._window = window
    window.events.closing += api._on_closing
    icon = layout.runtime / 'totk.png'   # the Linux release converts totk.ico; a checkout has none
    webview.start(debug=args.debug, private_mode=True, icon=str(icon) if icon.is_file() else None)
    return 0


if __name__ == '__main__':
    sys.exit(main())
